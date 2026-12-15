<#
.SYNOPSIS
Runs the RainbowVeil Everon performance benchmark (RV-PERF-001) and judges each
scenario against a local baseline.

.DESCRIPTION
Runbook: milslop/enfusion_addons/MilSlopEveron/TestContent/docs/RV_EVERON_BENCHMARK.md.

.PARAMETER Scenario
One or more of closed-stationary, straight-stationary and straight-moving.
Default: all three, interleaved round-robin across repeats.

.PARAMETER Repeats
Runs per scenario. A scenario verdict needs every repeat valid.

.PARAMETER LedgerDir
Where runs.jsonl, LEDGER.md and baseline.json live. Refused inside the
repository.

.PARAMETER PromoteBaseline
Write this invocation's medians to baseline.json when every scenario ran all
repeats valid, none was NOISY, the tree was clean and no other Reforger or
Workbench process ran.
#>
[CmdletBinding()]
param(
    [string]$Executable = 'D:\SteamLibrary\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe',
    [ValidateSet('closed-stationary', 'straight-stationary', 'straight-moving')]
    [string[]]$Scenario = @('closed-stationary', 'straight-stationary', 'straight-moving'),
    [ValidateRange(1, 99)][int]$Repeats = 3,
    [string]$LedgerDir = '',
    [switch]$PromoteBaseline
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$repository = Get-EnfusionWorkspaceRoot
$utf8 = New-Object Text.UTF8Encoding($false)
$invariant = [Globalization.CultureInfo]::InvariantCulture

$ledgerSchema = 1
$runDeadlineMinutes = 8
$noisySpread = 0.06
# A gated metric regresses when the median is worse than the baseline by both
# its relative and its absolute margin; an improvement mirrors both margins.
# motionSimMs is the moving sample's simulation time minus the held sample's in
# the same process, so only its absolute margin applies.
$gatedMargins = @(
    @{ metric = 'meanMs'; relative = 0.05; absolute = 0.3; scenario = '' }
    @{ metric = 'simMs'; relative = 0.08; absolute = 0.25; scenario = '' }
    @{ metric = 'renderMs'; relative = 0.08; absolute = 0.3; scenario = '' }
    @{ metric = 'p95Ms'; relative = 0.10; absolute = 1.0; scenario = '' }
    @{ metric = 'motionSimMs'; relative = 0; absolute = 0.3; scenario = 'straight-moving' }
    @{ metric = 'meanStepMs'; relative = 0.25; absolute = 0.5; scenario = 'straight-moving' }
)
# Tail metrics are too sparse in a 30 s window to gate on; they only warn.
$warningMargins = @(
    @{ metric = 'p99Ms'; relative = 0.10; absolute = 1.0; scenario = '' }
    @{ metric = 'maxMs'; relative = 0.20; absolute = 5.0; scenario = '' }
    @{ metric = 'over33'; relative = 0.50; absolute = 3; scenario = '' }
)
$scenarioArena = @{ 'closed-stationary' = 'pils'; 'straight-stationary' = 'islanded-in-a-stream-of-stars'; 'straight-moving' = 'islanded-in-a-stream-of-stars' }
$scenarioMatchup = @{ 'pils' = 'pils-ttdm'; 'islanded-in-a-stream-of-stars' = 'islanded-in-a-stream-of-stars-survivor' }
$scenarioPrimarySample = @{ 'closed-stationary' = 'stationary'; 'straight-stationary' = 'stationary'; 'straight-moving' = 'moving' }
$scenarioFirstSample = @{ 'closed-stationary' = 'stationary'; 'straight-stationary' = 'stationary'; 'straight-moving' = 'held' }

$sourceWorld = Join-Path $repository 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon.ent'
$sourceLayers = Join-Path $repository 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon_Layers'
$pathPrefab = Join-Path $repository 'milslop/enfusion_addons/RainbowVeil/addon/Prefabs/Authoring/RV_StraightWallPath.et'
# The block must carry the prefab's own component ID, or it replaces the
# prefab's link instead of patching it.
$pathLinkId = '{C27298EF147C4B31}'
$confPath = Join-Path $repository 'milslop/enfusion_addons/RainbowVeil/tools/RVStraightWallBenchmark.conf'
$world = '$profile:MSWallBenchmark/MS_EveronWallBenchmark.ent'

function Invoke-GitText([string[]]$gitArguments) {
    # Windows PowerShell 5.1 turns redirected native stderr into terminating
    # errors under ErrorActionPreference Stop; relax it for the git probes.
    $previousPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = @(& git -C $repository @gitArguments 2>$null)
        return @{ ok = ($LASTEXITCODE -eq 0); lines = $output }
    } catch {
        return @{ ok = $false; lines = @() }
    } finally {
        $ErrorActionPreference = $previousPreference
    }
}

function Get-TreeIdentity() {
    $revision = Invoke-GitText @('rev-parse', 'HEAD')
    if (-not $revision.ok -or $revision.lines.Count -eq 0) { return @{ revision = 'unknown'; dirty = $true } }
    $status = Invoke-GitText @('status', '--porcelain')
    $dirty = $true
    if ($status.ok) { $dirty = @($status.lines | Where-Object { $_ }).Count -gt 0 }
    return @{ revision = ([string]$revision.lines[0]).Trim(); dirty = $dirty }
}

function Get-ReforgerProcesses([int]$exceptProcessId) {
    return @(Get-Process -Name 'ArmaReforger*' -ErrorAction SilentlyContinue |
        Where-Object { $_.Id -ne $exceptProcessId } | ForEach-Object { '{0}:{1}' -f $_.ProcessName, $_.Id })
}

function Get-TextHash([string]$text) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($sha.ComputeHash($utf8.GetBytes($text)))).Replace('-', '') }
    finally { $sha.Dispose() }
}

function Format-Number($value, [int]$decimals) {
    if ($null -eq $value) { return 'n/a' }
    return ([double]$value).ToString('F' + $decimals, $invariant)
}

function Get-Median([double[]]$values) {
    $sorted = @($values | Sort-Object)
    $count = $sorted.Count
    if ($count -eq 0) { return $null }
    $middle = [int][Math]::Floor($count / 2)
    if ($count % 2 -eq 1) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

# The straight-stationary copy parks the IslandedInAStreamOfStars movement path by
# disabling its modifier link. Enfusion writes an instance's components block
# first in its body, so an existing block would sit right after the header.
function Disable-StraightWallPath([string]$layer) {
    $pattern = '(?m)^(?<indent>[ \t]*)RV_StraightWallPathEntity(?: [A-Za-z0-9_]+)? : "\{41A4C7B53BF14401\}Prefabs/Authoring/RV_StraightWallPath\.et" \{(?<eol>\r?\n)'
    $found = [regex]::Matches($layer, $pattern)
    if ($found.Count -ne 1) { throw "Expected one straight-wall path in the islanded-in-a-stream-of-stars layer, found $($found.Count)." }
    $header = $found[0]
    $indent = $header.Groups['indent'].Value + ' '
    $eol = $header.Groups['eol'].Value
    $bodyStart = $header.Index + $header.Length
    if ($layer.Substring($bodyStart).StartsWith($indent + 'components {')) {
        throw 'The islanded-in-a-stream-of-stars path already has a components block; merge the benchmark edit into it.'
    }
    $block = $indent + 'components {' + $eol +
        $indent + ' RV_VeilModifierLinkComponent "' + $pathLinkId + '" {' + $eol +
        $indent + '  m_bEnabled 0' + $eol +
        $indent + ' }' + $eol +
        $indent + '}' + $eol
    $layer = $layer.Insert($bodyStart, $block)
    $applied = [regex]::Matches($layer, [regex]::Escape('RV_VeilModifierLinkComponent "' + $pathLinkId + '"'))
    if ($applied.Count -ne 1) { throw "The path link edit applied $($applied.Count) times." }
    return $layer
}

# Copies the world into the run profile and enables only the selected arena's matchup.
function New-ScenarioWorld([string]$scenarioId, [string]$arena, [string]$runDirectory) {
    $worldDirectory = Join-Path $runDirectory 'profile\MSWallBenchmark'
    $layerDirectory = Join-Path $worldDirectory 'MS_EveronWallBenchmark_Layers'
    New-Item -ItemType Directory -Path $layerDirectory -Force | Out-Null
    $scenarioLayer = $null
    foreach ($source in Get-ChildItem -LiteralPath $sourceLayers -Filter '*.layer') {
        $layer = [IO.File]::ReadAllText($source.FullName) -replace '\bm_eActivation\s+(?:ENABLED|1)\b', 'm_eActivation DISABLED'
        if ($layer.Contains('m_sZoneId "' + $arena + '"')) {
            if ($null -ne $scenarioLayer) { throw "More than one layer authors the $arena zone." }
            $pattern = '(?s)(m_sMatchupId\s+"' + [regex]::Escape($scenarioMatchup[$arena]) + '"(?:[^{}"]|"[^"]*")*?\bm_eActivation\s+)(?:DISABLED|0)\b'
            if ([regex]::Matches($layer, $pattern).Count -ne 1) { throw "Expected the benchmark matchup $($scenarioMatchup[$arena]) in the $arena layer." }
            $layer = [regex]::Replace($layer, $pattern, '${1}ENABLED')
            if ($scenarioId -eq 'straight-stationary') { $layer = Disable-StraightWallPath $layer }
            $scenarioLayer = $layer
        }
        [IO.File]::WriteAllText((Join-Path $layerDirectory $source.Name), $layer, $utf8)
    }
    if ($null -eq $scenarioLayer) { throw "No layer authors the $arena zone." }
    Copy-Item -LiteralPath $sourceWorld -Destination (Join-Path $worldDirectory 'MS_EveronWallBenchmark.ent')
    $guid = [Guid]::NewGuid().ToString('N').Substring(0, 16).ToUpperInvariant()
    $metaName = '{' + $guid + '}MSWallBenchmark/MS_EveronWallBenchmark.ent'
    $meta = [IO.File]::ReadAllText($sourceWorld + '.meta').Replace('{D0647E5E33249F29}Worlds/MS_Everon.ent', $metaName)
    if (-not $meta.Contains($metaName)) { throw 'The world meta no longer names {D0647E5E33249F29}Worlds/MS_Everon.ent.' }
    [IO.File]::WriteAllText((Join-Path $worldDirectory 'MS_EveronWallBenchmark.ent.meta'), $meta, $utf8)
    return $scenarioLayer
}

# Reads only what the game appended since the last poll, so the harness does
# not re-read a growing log on the machine it is measuring.
function Read-NewLogLines($reader) {
    $lines = New-Object 'System.Collections.Generic.List[string]'
    if (-not $reader.Path) {
        $found = Get-ChildItem -LiteralPath $reader.Root -Recurse -Filter 'console.log' -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $found) { return , $lines }
        $reader.Path = $found.FullName
    }
    $stream = $null
    try {
        $stream = [IO.FileStream]::new($reader.Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
        $available = $stream.Length - $reader.Offset
        if ($available -le 0) { return , $lines }
        $null = $stream.Seek($reader.Offset, [IO.SeekOrigin]::Begin)
        $buffer = New-Object byte[] ([int]$available)
        $read = $stream.Read($buffer, 0, $buffer.Length)
        $chars = New-Object char[] ($read + 4)
        $decoded = $reader.Decoder.GetChars($buffer, 0, $read, $chars, 0)
        $reader.Offset += $read
        $parts = ($reader.Pending + [string]::new($chars, 0, $decoded)).Split("`n")
        for ($index = 0; $index -lt $parts.Length - 1; $index++) { $lines.Add($parts[$index].TrimEnd("`r")) }
        $reader.Pending = $parts[$parts.Length - 1]
    } catch {
        # The game may hold the log exclusively for a moment; the next poll retries.
    } finally {
        if ($stream) { $stream.Dispose() }
    }
    return , $lines
}

function Get-LineMarker([string]$line) {
    if ($line.Contains('MS_WALL_BENCH event=complete result=pass')) { return 'pass' }
    if ($line.Contains('MS_WALL_BENCH event=failed')) { return 'fail' }
    if ($line.Contains('MS_HOST event=configuration_failed')) { return 'fail' }
    return $null
}

function ConvertFrom-BenchmarkLines($lines) {
    $parsed = @{ engineVersion = ''; camera = ''; failure = ''; population = @{}; samples = @{} }
    foreach ($line in $lines) {
        if (-not $parsed.engineVersion -and $line -match 'Creating game instance\([^)]*\), version ([0-9.]+)') {
            $parsed.engineVersion = $Matches[1]
        }
        $index = $line.IndexOf('MS_WALL_BENCH event=')
        if ($index -lt 0) { continue }
        $fields = @{}
        foreach ($pair in [regex]::Matches($line.Substring($index), "(\w+)=([^\s']*)")) {
            $fields[$pair.Groups[1].Value] = $pair.Groups[2].Value
        }
        $kind = $fields['event']
        if ($kind -eq 'camera') {
            $parsed.camera = 'x={0} y={1} z={2} yaw={3} pitch={4} roll={5} fov={6}' -f $fields['x'], $fields['y'], $fields['z'],
                $fields['yaw'], $fields['pitch'], $fields['roll'], $fields['fov']
        } elseif ($kind -eq 'failed') {
            if (-not $parsed.failure) { $parsed.failure = $fields['reason'] }
        } elseif ($kind -eq 'population') {
            $parsed.population[$fields['sample'] + '_' + $fields['point']] = $fields
        } elseif ($fields.ContainsKey('sample')) {
            $sample = $fields['sample']
            if (-not $parsed.samples.ContainsKey($sample)) { $parsed.samples[$sample] = @{} }
            foreach ($key in $fields.Keys) {
                if ($key -notin @('event', 'scenario', 'sample')) { $parsed.samples[$sample][$key] = $fields[$key] }
            }
        }
    }
    return $parsed
}

# Returns $null when the result lines a verdict needs are missing.
function Get-RunMetrics([string]$scenarioId, $parsed) {
    $primary = $parsed.samples[$scenarioPrimarySample[$scenarioId]]
    if (-not $primary) { return $null }
    foreach ($required in @('frames', 'meanMs', 'p95Ms', 'simMs', 'renderMs', 'over33_3')) {
        if (-not $primary.ContainsKey($required)) { return $null }
    }
    $metrics = [ordered]@{
        frames = [int]$primary['frames']
        meanMs = [double]$primary['meanMs']
        p50Ms = [double]$primary['p50Ms']
        p95Ms = [double]$primary['p95Ms']
        p99Ms = [double]$primary['p99Ms']
        maxMs = [double]$primary['maxMs']
        over16 = [int]$primary['over16_7']
        over33 = [int]$primary['over33_3']
        over50 = [int]$primary['over50']
        simMs = [double]$primary['simMs']
        renderMs = [double]$primary['renderMs']
    }
    if ($scenarioId -eq 'straight-moving') {
        $held = $parsed.samples['held']
        if (-not $held -or -not $held.ContainsKey('simMs') -or -not $primary.ContainsKey('meanStepMs')) { return $null }
        $metrics.heldMeanMs = [double]$held['meanMs']
        $metrics.heldSimMs = [double]$held['simMs']
        $metrics.heldRenderMs = [double]$held['renderMs']
        $metrics.motionSimMs = $metrics.simMs - $metrics.heldSimMs
        $metrics.meanStepMs = [double]$primary['meanStepMs']
        $metrics.maxStepMs = [double]$primary['maxStepMs']
        $metrics.steps = [int]$primary['steps']
        $metrics.travelM = [double]$primary['travelM']
    }
    return $metrics
}

function Invoke-ScenarioRun([string]$scenarioId, [int]$repeat, $tree) {
    $arena = $scenarioArena[$scenarioId]
    $runDirectory = Join-Path $env:TEMP ('ms-everon-bench-{0}-{1}-{2}' -f $invocationId, $scenarioId, $repeat)
    New-Item -ItemType Directory -Path $runDirectory | Out-Null
    $scenarioLayer = New-ScenarioWorld $scenarioId $arena $runDirectory
    Copy-Item -LiteralPath $confPath -Destination (Join-Path $runDirectory 'graphics.conf')
    $roots = @(Get-RepositoryAddonSearchRoots $repository) + @(
        (Join-Path (Split-Path -Parent $Executable) 'addons'), (Join-Path (Get-EnfusionDocumentsDirectory) 'My Games\ArmaReforger\addons'))
    $arguments = '-gproj "' + $repository + '\milslop\enfusion_addons\MilSlopEveron\TestContent\MilSlopTestContent.gproj" -addonsDir "' + ($roots -join ',') + '" -profile "' + $runDirectory +
        '" -noBackend -noThrow -disableCrashReporter -maxFPS 240 -msWallBenchmark -msWallBenchmarkArena ' + $arena + ' -msWallBenchmarkScenario ' + $scenarioId +
        ' -alSpawnBenchmark -alSpawnBenchmarkLocalIdentity -world "' + $world + '" -cfg "' + $runDirectory + '\graphics.conf" -forceUpdate -noFocus'

    $background = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($entry in (Get-ReforgerProcesses 0)) { $null = $background.Add($entry) }
    . (Join-Path $PSScriptRoot '../../../MilSlopCore/tools/MS-TestEngine.ps1')
    $process = $null
    $reader = @{ Root = $runDirectory; Path = $null; Offset = [long]0; Decoder = $utf8.GetDecoder(); Pending = '' }
    $lines = New-Object 'System.Collections.Generic.List[string]'
    $marker = $null
    $markerLine = ''
    $reason = 'timeout'
    try {
        $process = Start-MSTestEngine $Executable $runDirectory $arguments Normal
        Write-Host ('RV_EVERON_BENCH_RUN scenario={0} repeat={1}/{2} event=launched pid={3} profile={4}' -f $scenarioId, $repeat, $Repeats, $process.Id, $runDirectory)
        $deadline = (Get-Date).AddMinutes($runDeadlineMinutes)
        while ($true) {
            Start-Sleep -Seconds 2
            $process.Refresh()
            $exited = $process.HasExited
            foreach ($line in (Read-NewLogLines $reader)) {
                $lines.Add($line)
                if ($marker) { continue }
                $marker = Get-LineMarker $line
                if ($marker) { $markerLine = $line }
            }
            if ($marker) { break }
            if ($exited) { $reason = 'process_exited'; break }
            if ((Get-Date) -gt $deadline) { break }
            foreach ($entry in (Get-ReforgerProcesses $process.Id)) { $null = $background.Add($entry) }
        }
        # The last sample's screenshot is written asynchronously after the result.
        if ($marker -eq 'pass') { Start-Sleep -Seconds 2 }
    } finally {
        if ($process) {
            Stop-OwnedProcess $process $runDirectory
            $null = $process.WaitForExit(15000)
            $process.Dispose()
        }
        Remove-MSTestEngines
    }

    $parsed = ConvertFrom-BenchmarkLines $lines
    $metrics = Get-RunMetrics $scenarioId $parsed
    $status = 'no_output'
    $gates = 'none'
    if ($marker -eq 'pass') {
        $status = 'pass'
        $gates = 'pass'
        $reason = ''
        if (-not $metrics -or -not $parsed.camera -or -not $parsed.engineVersion) {
            $status = 'fail'
            $reason = 'missing_result_lines'
        }
    } elseif ($marker -eq 'fail') {
        $status = 'fail'
        if ($parsed.failure) {
            $gates = 'fail'
            $reason = $parsed.failure
        } elseif ($markerLine.Contains('MS_HOST event=configuration_failed')) {
            $reason = 'configuration_failed'
        } else {
            $reason = 'fixture_failed'
        }
    }

    $desiredBots = $null
    $population = $parsed.population[$scenarioFirstSample[$scenarioId] + '_start']
    if ($population) { $desiredBots = [int]$population['desiredBots'] }
    $definition = ($scenarioLayer -replace "`r`n", "`n") + "`ncamera " + $parsed.camera
    $record = [ordered]@{
        schema = $ledgerSchema
        timestampUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ', $invariant)
        invocation = $invocationId
        scenario = $scenarioId
        repeat = $repeat
        status = $status
        reason = $reason
        gates = $gates
        revision = $tree.revision
        dirty = $tree.dirty
        key = [ordered]@{
            machine = $env:COMPUTERNAME
            gpu = $gpu
            engineVersion = $parsed.engineVersion
            exeVersion = $exeVersion
            confHash = $confHash
            definitionHash = Get-TextHash $definition
            desiredBots = $desiredBots
        }
        camera = $parsed.camera
        backgroundProcesses = @($background)
        metrics = $metrics
        population = $parsed.population
        samples = $parsed.samples
        profile = $runDirectory
    }
    $result = [ordered]@{}
    foreach ($name in $record.Keys) { $result[$name] = $record[$name] }
    $result.marker = $markerLine
    $result.arguments = $arguments
    $result.sourceLayers = @(Get-ChildItem -LiteralPath $sourceLayers -Filter '*.layer' | ForEach-Object {
        [ordered]@{ name = $_.Name; sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
    })
    [IO.File]::WriteAllText((Join-Path $runDirectory 'result.json'), (ConvertTo-Json -InputObject $result -Depth 8), $utf8)
    New-Item -ItemType Directory -Force -Path $LedgerDir | Out-Null
    [IO.File]::AppendAllText($ledgerRuns, (ConvertTo-Json -InputObject $record -Depth 8 -Compress) + [Environment]::NewLine, $utf8)

    $meanMs = $null
    if ($metrics) { $meanMs = $metrics.meanMs }
    Write-Host ('RV_EVERON_BENCH_RUN scenario={0} repeat={1}/{2} status={3} reason={4} meanMs={5} background={6} profile={7}' -f
        $scenarioId, $repeat, $Repeats, $status, $reason, (Format-Number $meanMs 3), $background.Count, $runDirectory)
    if ($status -ne 'pass' -and $markerLine) { Write-Host ('  ' + $markerLine.Trim()) }
    return $record
}

function Read-LedgerRecords() {
    $records = @()
    if (-not (Test-Path -LiteralPath $ledgerRuns)) { return $records }
    $lineNumber = 0
    foreach ($line in [IO.File]::ReadAllLines($ledgerRuns)) {
        $lineNumber++
        if (-not $line.Trim()) { continue }
        try { $records += , (ConvertFrom-Json -InputObject $line) }
        catch { Write-Warning ('runs.jsonl line {0} is not valid JSON and was skipped.' -f $lineNumber) }
    }
    return $records
}

function Update-LedgerTable() {
    $rows = New-Object 'System.Collections.Generic.List[string]'
    $rows.Add('# RainbowVeil Everon benchmark ledger')
    $rows.Add('')
    $rows.Add('Generated by milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSEveronWallBenchmark.ps1; do not edit. runs.jsonl')
    $rows.Add('holds every run and baseline.json the promoted medians. This table shows the')
    $rows.Add('latest 30 runs, newest first.')
    $rows.Add('')
    $rows.Add('| Date (UTC) | Scenario | Status | Reason | Mean ms | P95 ms | Sim ms | Render ms | Step ms | Revision | Dirty | Background |')
    $rows.Add('| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | --- | --- | ---: |')
    $recent = @(@(Read-LedgerRecords) | Select-Object -Last 30)
    [array]::Reverse($recent)
    foreach ($run in $recent) {
        $metrics = $run.metrics
        $mean = ''; $p95 = ''; $sim = ''; $render = ''; $step = ''
        if ($metrics) {
            $mean = Format-Number $metrics.meanMs 3
            $p95 = Format-Number $metrics.p95Ms 3
            $sim = Format-Number $metrics.simMs 3
            $render = Format-Number $metrics.renderMs 3
            if ($null -ne $metrics.meanStepMs) { $step = Format-Number $metrics.meanStepMs 3 }
        }
        $revision = [string]$run.revision
        if ($revision.Length -gt 8) { $revision = $revision.Substring(0, 8) }
        $dirty = ''
        if ($run.dirty) { $dirty = 'yes' }
        $rows.Add(('| {0} | {1} | {2} | {3} | {4} | {5} | {6} | {7} | {8} | {9} | {10} | {11} |' -f $run.timestampUtc, $run.scenario, $run.status,
            $run.reason, $mean, $p95, $sim, $render, $step, $revision, $dirty, @($run.backgroundProcesses).Count))
    }
    [IO.File]::WriteAllText((Join-Path $LedgerDir 'LEDGER.md'), ($rows -join [Environment]::NewLine) + [Environment]::NewLine, $utf8)
}

function Compare-Margins($summary, $entry, $margins) {
    $labels = @{ worse = @(); better = @() }
    foreach ($margin in $margins) {
        if ($margin.scenario -and $margin.scenario -ne $summary.scenario) { continue }
        $current = $summary.medians[$margin.metric]
        $base = $entry.metrics.($margin.metric)
        if ($null -eq $current -or $null -eq $base) { continue }
        $delta = [double]$current - [double]$base
        $relativeFloor = $margin.relative * [Math]::Abs([double]$base)
        $percent = 'n/a'
        if ([double]$base -ne 0) { $percent = ($delta / [Math]::Abs([double]$base) * 100).ToString('+0.0;-0.0', $invariant) + '%' }
        $label = '{0}({1}/{2})' -f $margin.metric, $delta.ToString('+0.000;-0.000', $invariant), $percent
        if ($delta -ge $margin.absolute -and $delta -ge $relativeFloor) { $labels.worse += $label }
        elseif (-$delta -ge $margin.absolute -and -$delta -ge $relativeFloor) { $labels.better += $label }
    }
    return $labels
}

# --- Setup --------------------------------------------------------------------
if (-not $LedgerDir) { $LedgerDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'MilSlop\rv-everon-benchmark' }
$LedgerDir = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($LedgerDir)).TrimEnd('\')
$protectedRoots = @($repository.TrimEnd('\'))
$commonGitDirectory = Invoke-GitText @('rev-parse', '--path-format=absolute', '--git-common-dir')
if ($commonGitDirectory.ok -and $commonGitDirectory.lines.Count -gt 0) {
    $protectedRoots += [IO.Path]::GetFullPath((Split-Path -Parent ([string]$commonGitDirectory.lines[0]).Trim())).TrimEnd('\')
}
foreach ($root in $protectedRoots) {
    if ($LedgerDir -eq $root -or $LedgerDir.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw 'LedgerDir must be outside the repository; benchmark results and baselines are never committed.'
    }
}
$ledgerRuns = Join-Path $LedgerDir 'runs.jsonl'
$baselinePath = Join-Path $LedgerDir 'baseline.json'
if (-not (Test-Path -LiteralPath $Executable)) { throw "Executable not found: $Executable" }
if (-not [IO.File]::ReadAllText($pathPrefab).Contains('RV_VeilModifierLinkComponent "' + $pathLinkId + '"')) {
    throw "RV_StraightWallPath.et no longer owns link component $pathLinkId; update the straight-stationary edit."
}
& (Join-Path $repository 'milslop/enfusion_addons/MilSlopCore/tools/Prepare-ArenaSnapshotCache.ps1') -WorldPath $sourceWorld -IfMissing
$Scenario = @($Scenario | Select-Object -Unique)
$invocationId = Get-Date -Format 'yyyyMMdd-HHmmss'
$exeVersion = (Get-Item -LiteralPath $Executable).VersionInfo.FileVersion
$confHash = (Get-FileHash -LiteralPath $confPath -Algorithm SHA256).Hash
$gpu = 'unknown'
try {
    $gpu = @(Get-CimInstance -ClassName Win32_VideoController | Sort-Object Name |
        ForEach-Object { '{0} {1}' -f $_.Name, $_.DriverVersion }) -join '; '
} catch {
    Write-Warning 'Win32_VideoController is unavailable; the GPU is recorded as unknown.'
}

# --- Runs, interleaved round-robin -----------------------------------------------
$startTree = Get-TreeIdentity
$records = @()
for ($repeat = 1; $repeat -le $Repeats; $repeat++) {
    foreach ($scenarioId in $Scenario) {
        $records += , (Invoke-ScenarioRun $scenarioId $repeat (Get-TreeIdentity))
        Update-LedgerTable
    }
}
$endTree = Get-TreeIdentity
$treeClean = -not $startTree.dirty -and -not $endTree.dirty -and $startTree.revision -eq $endTree.revision -and
    @($records | Where-Object { $_.dirty -or $_.revision -ne $startTree.revision }).Count -eq 0
$backgroundSeen = @($records | ForEach-Object { $_.backgroundProcesses } | Where-Object { $_ } | Select-Object -Unique)

# --- Verdicts ---------------------------------------------------------------------
$baseline = $null
if (Test-Path -LiteralPath $baselinePath) {
    try { $baseline = ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($baselinePath)) }
    catch { Write-Warning 'baseline.json is not valid JSON; every scenario reports NO_BASELINE.' }
}
$summaries = @()
foreach ($scenarioId in $Scenario) {
    $runs = @($records | Where-Object { $_.scenario -eq $scenarioId })
    $valid = @($runs | Where-Object { $_.status -eq 'pass' })
    $failed = @($runs | Where-Object { $_.status -eq 'fail' })
    $summary = [ordered]@{ scenario = $scenarioId; verdict = ''; reason = ''; runs = $valid.Count; medians = [ordered]@{}; spread = $null; key = $null
        regressed = @(); improved = @(); warnings = @() }
    if ($valid.Count -gt 0) {
        foreach ($name in @($valid[0].metrics.Keys)) {
            $summary.medians[$name] = Get-Median @($valid | ForEach-Object { [double]$_.metrics[$name] })
        }
        $means = @($valid | ForEach-Object { [double]$_.metrics.meanMs } | Sort-Object)
        if ($summary.medians.meanMs -gt 0) { $summary.spread = ($means[$means.Count - 1] - $means[0]) / $summary.medians.meanMs }
        $summary.key = $valid[0].key
    }
    $distinctKeys = @($valid | ForEach-Object { ConvertTo-Json -InputObject $_.key -Compress } | Select-Object -Unique)
    if ($failed.Count -gt 0) {
        $summary.verdict = 'INVALID'
        $summary.reason = $failed[0].reason
    } elseif ($valid.Count -lt $Repeats) {
        $summary.verdict = 'INCONCLUSIVE'
        $summary.reason = @($runs | Where-Object { $_.status -ne 'pass' })[0].reason
    } elseif ($distinctKeys.Count -gt 1) {
        $summary.verdict = 'INCONCLUSIVE'
        $summary.reason = 'key_changed_between_runs'
    } elseif ($summary.spread -gt $noisySpread) {
        $summary.verdict = 'NOISY'
        $summary.reason = 'spread_over_' + ($noisySpread * 100) + '%'
    } else {
        $entry = $null
        if ($baseline -and $baseline.scenarios) {
            $property = $baseline.scenarios.PSObject.Properties[$scenarioId]
            if ($property) { $entry = $property.Value }
        }
        $mismatched = @()
        if ($entry) {
            foreach ($field in $summary.key.Keys) {
                if ([string]$entry.key.$field -ne [string]$summary.key[$field]) { $mismatched += $field }
            }
        }
        if (-not $entry) {
            $summary.verdict = 'NO_BASELINE'
            $summary.reason = 'no_baseline'
        } elseif ($mismatched.Count -gt 0) {
            $summary.verdict = 'NO_BASELINE'
            $summary.reason = 'key_mismatch:' + ($mismatched -join ',')
        } else {
            $gated = Compare-Margins $summary $entry $gatedMargins
            $summary.regressed = $gated.worse
            $summary.improved = $gated.better
            $summary.warnings = (Compare-Margins $summary $entry $warningMargins).worse
            $summary.reason = 'baseline_' + [string]$entry.revision
            if ($summary.regressed.Count -gt 0) { $summary.verdict = 'REGRESSION' }
            elseif ($summary.improved.Count -gt 0) { $summary.verdict = 'IMPROVEMENT' }
            else { $summary.verdict = 'OK' }
        }
    }
    $summaries += , $summary
}

$exitCode = 0
foreach ($summary in $summaries) {
    $medians = $summary.medians
    $line = 'RV_EVERON_BENCH scenario={0} verdict={1} runs={2} meanMs={3} p95Ms={4} simMs={5} renderMs={6} p99Ms={7} maxMs={8} over33={9}' -f
        $summary.scenario, $summary.verdict, $summary.runs, (Format-Number $medians.meanMs 3), (Format-Number $medians.p95Ms 3),
        (Format-Number $medians.simMs 3), (Format-Number $medians.renderMs 3), (Format-Number $medians.p99Ms 3),
        (Format-Number $medians.maxMs 3), (Format-Number $medians.over33 0)
    if ($summary.scenario -eq 'straight-moving') {
        $line += ' motionSimMs={0} meanStepMs={1}' -f (Format-Number $medians.motionSimMs 3), (Format-Number $medians.meanStepMs 3)
    }
    $spread = 'n/a'
    if ($null -ne $summary.spread) { $spread = ($summary.spread * 100).ToString('0.0', $invariant) + '%' }
    $regressed = 'none'; $improved = 'none'; $warned = 'none'
    if ($summary.regressed.Count -gt 0) { $regressed = $summary.regressed -join ',' }
    if ($summary.improved.Count -gt 0) { $improved = $summary.improved -join ',' }
    if ($summary.warnings.Count -gt 0) { $warned = $summary.warnings -join ',' }
    $line += ' spread={0} reason={1} regressed={2} improved={3} warn={4}' -f $spread, $summary.reason, $regressed, $improved, $warned
    Write-Output $line
    if ($summary.verdict -in @('INVALID', 'INCONCLUSIVE', 'REGRESSION')) { $exitCode = 1 }
}
if ($backgroundSeen.Count -gt 0) {
    Write-Warning ('Other Reforger or Workbench processes ran during the benchmark: {0}' -f ($backgroundSeen -join ', '))
}
if (-not $treeClean) { Write-Warning 'The working tree was dirty or changed revision; these runs cannot become a baseline.' }

# --- Baseline promotion ---------------------------------------------------------------
if ($PromoteBaseline) {
    $refusals = @()
    foreach ($summary in $summaries) {
        if ($summary.runs -ne $Repeats -or $summary.verdict -in @('INVALID', 'INCONCLUSIVE')) {
            $refusals += '{0}_has_{1}_of_{2}_valid_runs' -f $summary.scenario, $summary.runs, $Repeats
        } elseif ($summary.verdict -eq 'NOISY') {
            $refusals += $summary.scenario + '_is_noisy'
        }
    }
    if (-not $treeClean) { $refusals += 'working_tree_dirty' }
    if ($backgroundSeen.Count -gt 0) { $refusals += 'background_reforger_processes' }
    if ($refusals.Count -gt 0) {
        Write-Output ('RV_EVERON_BENCH promote=refused reason={0}' -f ($refusals -join ','))
        $exitCode = 1
    } else {
        $scenarios = [ordered]@{}
        if ($baseline -and $baseline.scenarios) {
            foreach ($property in $baseline.scenarios.PSObject.Properties) { $scenarios[$property.Name] = $property.Value }
        }
        foreach ($summary in $summaries) {
            $scenarios[$summary.scenario] = [ordered]@{
                promotedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ', $invariant)
                invocation = $invocationId
                revision = $startTree.revision
                runs = $summary.runs
                key = $summary.key
                metrics = $summary.medians
            }
        }
        $document = [ordered]@{ schema = $ledgerSchema; scenarios = $scenarios }
        [IO.File]::WriteAllText($baselinePath, (ConvertTo-Json -InputObject $document -Depth 8), $utf8)
        Write-Output ('RV_EVERON_BENCH promote=done scenarios={0} baseline={1}' -f ($Scenario -join ','), $baselinePath)
    }
}
Write-Output ('RV_EVERON_BENCH ledger={0}' -f $LedgerDir)
exit $exitCode
