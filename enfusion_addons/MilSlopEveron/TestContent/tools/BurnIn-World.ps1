function Get-AuthoredBlock([string]$Text, [int]$Start) {
    $depth = 0
    $quoted = $false
    for ($cursor = $Start; $cursor -lt $Text.Length; $cursor++) {
        $character = $Text[$cursor]
        if ($character -eq '"' -and $Text[$cursor - 1] -ne '\') { $quoted = -not $quoted }
        if ($quoted) { continue }
        if ($character -eq '{') { $depth++ }
        elseif ($character -eq '}') {
            $depth--
            if ($depth -eq 0) { return $Text.Substring($Start, $cursor - $Start + 1) }
        }
    }
    throw "Unbalanced authored block at offset $Start."
}

# Workbench stores instances of the same prefab as anonymous children of a $grp header.
function Get-InstanceBlocks([string]$Text, [string]$ClassPattern) {
    foreach ($match in [regex]::Matches($Text, '(?m)^[ \t]*(?<group>\$grp[ \t]+)?(?<class>' + $ClassPattern + ')\b')) {
        $block = Get-AuthoredBlock $Text $match.Index
        if (!$match.Groups['group'].Success) {
            [pscustomobject]@{ Start = $match.Index; Class = $match.Groups['class'].Value; Text = $block }
            continue
        }
        $depth = 0
        $quoted = $false
        for ($cursor = 0; $cursor -lt $block.Length; $cursor++) {
            $character = $block[$cursor]
            if ($character -eq '"' -and $block[$cursor - 1] -ne '\') { $quoted = -not $quoted }
            if ($quoted) { continue }
            if ($character -eq '{') {
                if ($depth -eq 1) {
                    $instance = Get-AuthoredBlock $block $cursor
                    [pscustomobject]@{ Start = $match.Index + $cursor; Class = $match.Groups['class'].Value; Text = $instance }
                    $cursor += $instance.Length - 1
                } else { $depth++ }
            } elseif ($character -eq '}') { $depth-- }
        }
    }
}

function Set-BlockFields([string]$Block, $Fields) {
    foreach ($field in $Fields.Keys) {
        $Block = [regex]::Replace($Block, '(?m)^[ \t]*' + $field + '[ \t]+[^\r\n]*\r?\n', '')
    }
    $quoted = $false
    for ($open = 0; $open -lt $Block.Length; $open++) {
        if ($Block[$open] -eq '"' -and $Block[$open - 1] -ne '\') { $quoted = -not $quoted }
        elseif (!$quoted -and $Block[$open] -eq '{') { break }
    }
    $newline = "`n"
    if ($Block.Contains("`r`n")) { $newline = "`r`n" }
    $at = $open + 1
    $id = [regex]::Match($Block.Substring($at), '^\r?\n[ \t]*ID[ \t]+"[^"]*"')
    if ($id.Success) { $at += $id.Length }
    $indent = [regex]::Match($Block.Substring($at), '^\r?\n([ \t]*)').Groups[1].Value
    $lines = ($Fields.Keys | ForEach-Object { $newline + $indent + $_ + ' ' + $Fields[$_] }) -join ''
    return $Block.Insert($at, $lines)
}

# Reads a field authored on the block itself, not on a nested object or child entity.
function Get-BlockField([string]$Block, [string]$Field) {
    $depth = 0
    foreach ($line in $Block -split '\r?\n') {
        if ($depth -eq 1 -and $line -match ('^[ \t]*' + $Field + '[ \t]+(\S+)')) { return $Matches[1] }
        $bare = $line -replace '"(?:\\.|[^"\\])*"'
        $depth += $bare.Split('{').Count - $bare.Split('}').Count
    }
}

# A shuffled rotation deals each matchup its weight in turns per cycle and carries
# the leftover fraction. Returns the most matches dealt by the cycles that give
# every matchup Rotations turns, plus ExtraCycles.
function Get-RotationMatches([double[]]$Weights, [int]$Rotations, [int]$ExtraCycles = 0) {
    $cycles = 0
    foreach ($weight in $Weights) { $cycles = [Math]::Max($cycles, [Math]::Ceiling($Rotations / $weight)) }
    $total = 0
    foreach ($weight in $Weights) { $total += [Math]::Ceiling(($cycles + $ExtraCycles) * $weight) }
    return [int]$total
}

function Set-MatchupPopulation([string]$Matchup, [int]$Bots) {
    $capacity = $Bots + 1
    $teams = @(Get-InstanceBlocks $Matchup 'MS_MatchupTeamEntity')
    if (!$teams.Count) { throw "An enabled matchup authors no teams in its layer: $(($Matchup -split "`n")[0].Trim())" }
    # Match MS_TeamPopulationPolicy.DeriveHardLimits, including its default team ratio.
    $ratios = @($teams | ForEach-Object {
        $ratio = [regex]::Match($_.Text, 'm_fPlayerRatio\s+([\d.]+)')
        if ($ratio.Success) { [double]$ratio.Groups[1].Value } else { 0.5 }
    })
    $ratioSum = ($ratios | Measure-Object -Sum).Sum
    $seats = @($ratios | ForEach-Object { [int][Math]::Floor($capacity * $_ / $ratioSum) })
    $remainders = @(for ($index = 0; $index -lt $teams.Count; $index++) { $capacity * $ratios[$index] / $ratioSum - $seats[$index] })
    for ($left = $capacity - ($seats | Measure-Object -Sum).Sum; $left -gt 0; $left--) {
        $best = 0
        for ($index = 1; $index -lt $teams.Count; $index++) { if ($remainders[$index] -gt $remainders[$best]) { $best = $index } }
        $seats[$best]++
        $remainders[$best] = -1
    }
    for ($index = $teams.Count - 1; $index -ge 0; $index--) {
        $team = $teams[$index]
        $fields = [ordered]@{ m_iReplacementBotCount = $seats[$index]; m_iBotBackfillLimit = 0 }
        $Matchup = $Matchup.Remove($team.Start, $team.Text.Length).Insert($team.Start, (Set-BlockFields $team.Text $fields))
    }
    return $Matchup
}

function Set-QuickMatchupTiming([string]$Matchup, [string]$Class, $Settings) {
    $timelines = @(foreach ($schedule in (Get-InstanceBlocks $Matchup 'MS_MatchWeatherTransition')) {
        $periods = @(Get-InstanceBlocks $schedule.Text 'MS_MatchWeatherPeriod')
        foreach ($period in $periods) { $period.Start += $schedule.Start }
        ,$periods
    })
    $timelines += ,@(Get-InstanceBlocks $Matchup 'MS_MatchSeaPeriod')
    $duration = [int]$Settings.m_iTimeLimitSeconds
    foreach ($timeline in $timelines) { $duration = [Math]::Max($duration, $timeline.Count) }
    $edits = foreach ($timeline in $timelines) {
        $nextStart = 0
        for ($periodIndex = $timeline.Count - 1; $periodIndex -ge 0; $periodIndex--) {
            $period = $timeline[$periodIndex]
            $start = [int][Math]::Floor($duration * $periodIndex / $timeline.Count)
            $periodFields = [ordered]@{ m_iStartSeconds = $start; m_iTransitionSeconds = [int]$Settings.m_iTransitionSeconds }
            if ($period.Class -eq 'MS_MatchSeaPeriod') {
                $periodFields.m_iEndSeconds = $nextStart
                $nextStart = $start
            }
            [pscustomobject]@{ Start = $period.Start; Length = $period.Text.Length; Text = (Set-BlockFields $period.Text $periodFields) }
        }
    }
    foreach ($edit in ($edits | Sort-Object Start -Descending)) {
        $Matchup = $Matchup.Remove($edit.Start, $edit.Length).Insert($edit.Start, $edit.Text)
    }
    $fields = [ordered]@{ m_iWarmupSeconds = $Settings.m_iWarmupSeconds; m_iTimeLimitSeconds = $duration }
    if ($Class -eq 'MS_RaceMatchupEntity') { $fields.m_iFinishWaitSeconds = $Settings.m_iFinishWaitSeconds }
    if ($Class -eq 'MS_SurvivorMatchupEntity') { $fields.m_bFinishWithWall = $Settings.m_bFinishWithWall }
    return Set-BlockFields $Matchup $fields
}

function Get-MissingDatabaseResources([string]$Database, $Files) {
    $binary = [Text.Encoding]::GetEncoding(28591)
    $cache = $binary.GetString([IO.File]::ReadAllBytes($Database))
    foreach ($file in $Files) {
        if ($file.Extension -ne '.meta') { continue }
        $guid = [regex]::Match([IO.File]::ReadAllText($file.FullName), 'Name "\{([0-9A-Fa-f]{16})\}').Groups[1].Value
        if (!$guid) { continue }
        $bytes = [BitConverter]::GetBytes([Convert]::ToUInt64($guid, 16))
        if (!$cache.Contains($binary.GetString($bytes))) { $file }
    }
}
