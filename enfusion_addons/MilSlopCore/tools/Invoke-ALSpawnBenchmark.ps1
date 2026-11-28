<#
.SYNOPSIS
Hosts a bounded, attended AL spawn-timing session without Workbench.
.DESCRIPTION
Uses the authored MS_Everon playlist and normal population policy at capacity
30, with accelerated warm-up timing. Explicit LiveSeconds also overrides each
authored matchup timer in temporary server/client world copies. FullPopulation uses capacity 120
and a temporary replacement-only population composition. Writes fresh server/client
profiles and a manifest outside the checkout. LaunchClient opens the diagnostic
game client for the reviewer. This is an exploratory baseline, not a release gate.
Use LocalTestIdentity for direct diagnostic connections without backend audit;
the fallback is provided only by MilSlopTestContent.
#>
[CmdletBinding()]
param(
    [string]$ServerExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe',
    [string]$ClientExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe',
    [string]$GameAddonsDir = 'D:\SteamLibrary\steamapps\common\Arma Reforger\addons',
    [string]$WorkshopAddonsDir = '',
    [ValidateRange(60, 3600)][int]$DurationSeconds = 600,
    [ValidateRange(0, 300)][int]$WarmupSeconds = 45,
    [ValidateRange(30, 7200)][int]$LiveSeconds = 60,
    [ValidateRange(1, 240)][int]$MaxFps = 60,
    [ValidateRange(3, 128)][int]$Capacity = 30,
    [switch]$FullPopulation,
    [string]$OutputDirectory = '',
    [ValidatePattern('^[A-Za-z0-9_]+$')][string[]]$ExcludeDraftArena = @(),
    [switch]$LocalTestIdentity,
    [switch]$ExerciseRespawn,
    [switch]$LaunchClient,
    [switch]$PrepareOnly
)

$ErrorActionPreference = 'Stop'
if ($FullPopulation -and -not $PSBoundParameters.ContainsKey('Capacity')) { $Capacity = 120 }
$overrideMatchupTimeLimits = $PSBoundParameters.ContainsKey('LiveSeconds')

function Get-AuthoredBlock([string]$Layer, [int]$Start) {
    $depth = 0
    $quoted = $false
    $opened = $false
    for ($cursor = $Start; $cursor -lt $Layer.Length; $cursor++) {
        $character = $Layer[$cursor]
        if ($character -eq '"' -and ($cursor -eq 0 -or $Layer[$cursor - 1] -ne '\')) { $quoted = -not $quoted }
        if ($quoted) { continue }
        if ($character -eq '{') { $depth++; $opened = $true }
        elseif ($character -eq '}') {
            $depth--
            if ($opened -and $depth -eq 0) {
                return $Layer.Substring($Start, $cursor - $Start + 1)
            }
        }
    }
    throw "Unbalanced authored block at offset $Start."
}

function Remove-DraftArenaBlock([string]$Layer, [string]$Name) {
    $matches = [regex]::Matches($Layer, '(?m)^[ \t]*MS_ArenaEntity(?:Closed|Straight)?\s+' + [regex]::Escape($Name) + '\s*(?=[:{])')
    if ($matches.Count -ne 1) { throw "Expected exactly one draft arena named $Name." }
    $start = $matches[0].Index
    $block = Get-AuthoredBlock $Layer $start
    if ($block -match 'm_eActivation\s+(?:ENABLED|1)\b') { throw "Refusing to exclude enabled arena $Name." }
    return $Layer.Remove($start, $block.Length)
}

function Get-EntityInstanceBlocks([string]$Layer, [string]$ClassName) {
    $pattern = '(?m)^[ \t]*(?<group>\$grp[ \t]+)?' + [regex]::Escape($ClassName) + '\b'
    foreach ($match in [regex]::Matches($Layer, $pattern)) {
        $block = Get-AuthoredBlock $Layer $match.Index
        if (-not $match.Groups['group'].Success) {
            [pscustomobject]@{ Start = $match.Index; Text = $block }
            continue
        }
        # Workbench groups several prefab instances under one shared header.
        # Each anonymous child is a separate property container.
        $depth = 0
        $quoted = $false
        for ($cursor = 0; $cursor -lt $block.Length; $cursor++) {
            $character = $block[$cursor]
            if ($character -eq '"' -and ($cursor -eq 0 -or $block[$cursor - 1] -ne '\')) { $quoted = -not $quoted }
            if ($quoted) { continue }
            if ($character -eq '{') {
                if ($depth -eq 1) {
                    $instance = Get-AuthoredBlock $block $cursor
                    [pscustomobject]@{ Start = $match.Index + $cursor; Text = $instance }
                    $cursor += $instance.Length - 1
                } else { $depth++ }
            } elseif ($character -eq '}') { $depth-- }
        }
    }
}

function Set-MatchupTimeLimit([string]$Layer, [int]$Seconds) {
    $instances = @(Get-EntityInstanceBlocks $Layer 'AL_MatchupEntity')
    for ($index = $instances.Count - 1; $index -ge 0; $index--) {
        $instance = $instances[$index]
        $updated = [regex]::Replace($instance.Text, '(?m)^[ \t]*m_iTimeLimitSeconds[ \t]+[^\r\n]+\r?\n', '')
        $closingLine = $updated.LastIndexOf([char]10, $updated.LastIndexOf('}')) + 1
        $indent = $updated.Substring($closingLine, $updated.LastIndexOf('}') - $closingLine) + ' '
        $updated = $updated.Insert($closingLine, $indent + 'm_iTimeLimitSeconds ' + $Seconds + [char]10)
        $Layer = $Layer.Remove($instance.Start, $instance.Text.Length).Insert($instance.Start, $updated)
    }
    return $Layer
}

function Set-FullPopulation([string]$Layer, [int]$Seats) {
    $instances = @(Get-EntityInstanceBlocks $Layer 'MS_MatchupTeamEntity')
    # The production compiler clamps replacement slots to each ratio-derived
    # hard limit. Zero backfill limit permits the full hard limit.
    for ($index = $instances.Count - 1; $index -ge 0; $index--) {
        $instance = $instances[$index]
        $updated = $instance.Text
        $settings = [ordered]@{ m_iReplacementBotCount = $Seats; m_iBotBackfillLimit = 0 }
        foreach ($field in $settings.Keys) {
            $pattern = '(?m)^[ \t]*' + $field + '[ \t]+[^\r\n]+\r?\n'
            $updated = [regex]::Replace($updated, $pattern, '')
        }
        $closingLine = $updated.LastIndexOf([char]10, $updated.LastIndexOf('}')) + 1
        $indent = $updated.Substring($closingLine, $updated.LastIndexOf('}') - $closingLine) + ' '
        $lines = ($settings.Keys | ForEach-Object { $indent + $_ + ' ' + $settings[$_] + [char]10 }) -join ''
        $updated = $updated.Insert($closingLine, $lines)
        $Layer = $Layer.Remove($instance.Start, $instance.Text.Length).Insert($instance.Start, $updated)
    }
    return $Layer
}

. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$repoRoot = Get-EnfusionWorkspaceRoot
if (-not $WorkshopAddonsDir) {
    $candidates = @(
        (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\ArmaReforger\addons')
        (Join-Path $env:USERPROFILE 'OneDrive\Documents\My Games\ArmaReforger\addons')
    )
    $WorkshopAddonsDir = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Container } | Select-Object -First 1
}
foreach ($file in @($ServerExe, $ClientExe)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing executable: $file" }
}
$addonRoots = @($GameAddonsDir) + @(Get-RepositoryAddonSearchRoots $repoRoot) + @($WorkshopAddonsDir)
foreach ($directory in $addonRoots) {
    if (-not $directory -or -not (Test-Path -LiteralPath $directory -PathType Container)) {
        throw "Missing addon directory: $directory. Supply WorkshopAddonsDir when needed."
    }
}
if (-not $OutputDirectory) {
    $OutputDirectory = Join-Path $env:TEMP ('al-spawn-benchmark-' + [Guid]::NewGuid().ToString('N'))
}
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if ($OutputDirectory -eq $repoRoot -or $OutputDirectory.StartsWith($repoRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Keep profiles and measurements outside the checkout.'
}
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Choose a new OutputDirectory.' }
if (-not $PrepareOnly -and (Get-Process -Name ArmaReforgerServerDiag, ArmaReforgerServer -ErrorAction SilentlyContinue)) {
    throw 'An existing server is running. Finish that run before starting this benchmark.'
}
if (-not $PrepareOnly -and $LaunchClient -and (Get-Process -Name ArmaReforgerSteamDiag, ArmaReforgerSteam -ErrorAction SilentlyContinue)) {
    throw 'An existing game client is running. Finish that session before launching the benchmark client.'
}
$serverProfile = Join-Path $OutputDirectory 'server'
$clientProfile = Join-Path $OutputDirectory 'client'
$serverLogs = Join-Path $serverProfile 'logs'
$clientLogs = Join-Path $clientProfile 'logs'
$configurationDirectory = Join-Path $serverProfile 'profile\AggressiveLoitering'
New-Item -ItemType Directory -Path $configurationDirectory, $serverLogs, $clientLogs -Force | Out-Null
$configuration = Get-Content -LiteralPath (Join-Path $repoRoot 'EnfusionMods/tools/MilSlop/aggressive-loitering-perf-rotation-120.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$configuration.configId = 'al-spawn-timing-local'
if ($FullPopulation) { $configuration.configId = 'al-spawn-timing-full-' + $Capacity }
$configuration.match.timeLimitSeconds = $LiveSeconds
$utf8 = New-Object System.Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $configurationDirectory 'spawn-benchmark.json'),
    ($configuration | ConvertTo-Json -Depth 8), $utf8)
$project = Join-Path $repoRoot 'milslop\enfusion_addons\MilSlopEveron\MilSlopEveron.gproj'
$addonGuid = '2B1C8E0B26D77770'
if ($LocalTestIdentity) {
    $project = Join-Path $repoRoot 'milslop\enfusion_addons\MilSlopEveron\TestContent\MilSlopTestContent.gproj'
    $addonGuid = '64F1C87A11DAC001'
}
$addons = $addonRoots -join ','
$world = '$MilSlopEveron:Worlds/MS_Everon.ent'
$requiredPlaylistEntries = @()
# Warm-up is authored on the world root, so every benchmark uses a temporary copy.
$sourceWorld = Join-Path $repoRoot 'milslop\enfusion_addons\MilSlopEveron\Worlds\MS_Everon.ent'
& (Join-Path $PSScriptRoot 'Prepare-ArenaSnapshotCache.ps1') -WorldPath $sourceWorld -IfMissing
$sourceLayers = $sourceWorld.Replace('.ent', '_Layers')
$layers = [ordered]@{}
foreach ($sourceLayer in (Get-ChildItem -LiteralPath $sourceLayers -Filter '*.layer' -File -Recurse)) {
    $relativePath = $sourceLayer.FullName.Substring($sourceLayers.Length + 1)
    $layers[$relativePath] = Get-Content -LiteralPath $sourceLayer.FullName -Raw -Encoding UTF8
}
if (-not $layers.Contains('default.layer')) { throw 'The authored world has no default layer.' }
$worldRoots = @(Get-EntityInstanceBlocks $layers['default.layer'] 'MS_ScenarioWorldRootEntity')
if ($worldRoots.Count -ne 1) { throw 'Expected one Mil Slop world root in the benchmark world.' }
$worldRoot = $worldRoots[0]
$updatedRoot = [regex]::Replace($worldRoot.Text, '(?m)^[ \t]*m_iWarmupSeconds[^\r\n]*\r?\n', '')
$rootOpen = $updatedRoot.IndexOf('{') + 1
$updatedRoot = $updatedRoot.Insert($rootOpen, [char]10 + ' m_iWarmupSeconds ' + $WarmupSeconds)
$layers['default.layer'] = $layers['default.layer'].Remove($worldRoot.Start, $worldRoot.Text.Length).Insert($worldRoot.Start, $updatedRoot)

if ($ExerciseRespawn) {
    $runtimePrefab = Get-Content -LiteralPath (Join-Path $repoRoot 'milslop\enfusion_addons\MilSlopEveron\Prefabs\Runtime\MS_EveronRuntime.et') -Raw -Encoding UTF8
    $gameModeId = [regex]::Match($runtimePrefab, '(?s)SCR_BaseGameMode MS_GameMode[^\r\n]*\{\s*ID "([^"]+)"')
    if (-not $gameModeId.Success) { throw 'Cannot resolve the inherited runtime game-mode ID.' }
    $runtimeInstances = @(Get-EntityInstanceBlocks $layers['default.layer'] 'MS_RuntimeRootEntity')
    if ($runtimeInstances.Count -ne 1) { throw 'Expected one Mil Slop runtime in the benchmark world.' }
    $runtime = $runtimeInstances[0]
    $componentId = [Guid]::NewGuid().ToString('N').Substring(0, 16).ToUpperInvariant()
    $gameModePatch = @"
  SCR_BaseGameMode MS_GameMode {
   ID "$($gameModeId.Groups[1].Value)"
   components {
    MS_DeploymentValidationComponent "{$componentId}" {
     m_bExerciseRespawn 1
     m_bValidateFactionIntegration 0
    }
   }
  }
"@
    $childGroup = [regex]::Match($runtime.Text, '(?m)^ \{\r?\n')
    if (-not $childGroup.Success) { throw 'Expected the runtime child group in the benchmark world.' }
    $updated = $runtime.Text.Insert($childGroup.Index + $childGroup.Length, $gameModePatch + [char]10)
    $layers['default.layer'] = $layers['default.layer'].Remove($runtime.Start, $runtime.Text.Length).Insert($runtime.Start, $updated)
}
foreach ($arenaName in $ExcludeDraftArena) {
    $matchingLayers = @($layers.Keys | Where-Object {
        $layers[$_] -match ('(?m)^[ \t]*MS_ArenaEntity(?:Closed|Straight)?\s+' + [regex]::Escape($arenaName) + '\s*(?=[:{])')
    })
    if ($matchingLayers.Count -ne 1) { throw "Expected exactly one layer containing draft arena $arenaName." }
    $key = $matchingLayers[0]
    $layers[$key] = Remove-DraftArenaBlock $layers[$key] $arenaName
}
if ($overrideMatchupTimeLimits) {
    foreach ($key in @($layers.Keys)) {
        $layers[$key] = Set-MatchupTimeLimit $layers[$key] $LiveSeconds
    }
}
if ($FullPopulation) {
    $teamCount = 0
    foreach ($key in @($layers.Keys)) {
        $layer = $layers[$key]
        $teamCount += @(Get-EntityInstanceBlocks $layer 'MS_MatchupTeamEntity').Count
        $layer = Set-FullPopulation $layer $Capacity
        $arenaBlocks = [regex]::Matches($layer, '(?m)^[ \t]*MS_ArenaEntity(?:Closed|Straight)\b')
        foreach ($arenaMatch in $arenaBlocks) {
            $arenaBlock = Get-AuthoredBlock $layer $arenaMatch.Index
            $zoneId = [regex]::Match($arenaBlock, '\bm_sZoneId\s+"([^"]+)"')
            $entryBlocks = [regex]::Matches($arenaBlock, '(?m)^[ \t]*AL_MatchupEntity\b')
            foreach ($entryMatch in $entryBlocks) {
                $entryBlock = Get-AuthoredBlock $arenaBlock $entryMatch.Index
                if ($entryBlock -notmatch 'm_eActivation\s+(?:ENABLED|1)\b') { continue }
                $entryId = [regex]::Match($entryBlock, '\bm_sMatchupId\s+"([^"]+)"')
                if ($entryId.Success) { $resolvedId = $entryId.Groups[1].Value }
                else {
                    if (-not $zoneId.Success) { throw 'Enabled fixture matchup needs an explicit ID or a zone ID.' }
                    $resolvedId = $zoneId.Groups[1].Value + '-timed-team-deathmatch'
                }
                $requiredPlaylistEntries += $resolvedId
            }
        }
        $layers[$key] = $layer
    }
    if (-not $teamCount) { throw 'No authored matchup teams found for the population override.' }
    if (-not $requiredPlaylistEntries.Count) { throw 'No enabled playlist entries found for full-population coverage.' }
}
# Preserve layer boundaries and prefab hierarchy. Population and matchup
# timer changes exist only in these matching server/client validation copies.
$worldSource = Get-Content -LiteralPath $sourceWorld -Raw -Encoding UTF8
$worldMeta = Get-Content -LiteralPath ($sourceWorld + '.meta') -Raw -Encoding UTF8
$worldGuid = [Guid]::NewGuid().ToString('N').Substring(0, 16).ToUpperInvariant()
$worldMeta = $worldMeta.Replace('{D0647E5E33249F29}Worlds/MS_Everon.ent', ('{' + $worldGuid + '}ALSpawnBenchmark/MS_EveronBenchmark.ent'))
foreach ($profilePath in @($serverProfile, $clientProfile)) {
    $worldDirectory = Join-Path $profilePath 'profile\ALSpawnBenchmark'
    $layerDirectory = Join-Path $worldDirectory 'MS_EveronBenchmark_Layers'
    New-Item -ItemType Directory -Path $layerDirectory -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $worldDirectory 'MS_EveronBenchmark.ent'), $worldSource, $utf8)
    [IO.File]::WriteAllText((Join-Path $worldDirectory 'MS_EveronBenchmark.ent.meta'), $worldMeta, $utf8)
    foreach ($key in $layers.Keys) {
        $targetLayer = Join-Path $layerDirectory $key
        New-Item -ItemType Directory -Path (Split-Path -Parent $targetLayer) -Force | Out-Null
        [IO.File]::WriteAllText($targetLayer, $layers[$key], $utf8)
    }
}
$world = '$profile:ALSpawnBenchmark/MS_EveronBenchmark.ent'
$configAlias = '$profile:AggressiveLoitering/spawn-benchmark.json'
# Mil Slop's warm-up character selection requires a resolved player identity.
# Disabling the backend on a diagnostic connection can leave the UUID null.
$serverArgs = '-gproj "{0}" -server "{1}" -addonsDir "{2}" -profile "{3}" -logsDir "{4}" -logLevel debug -maxFPS {5} -noThrow -disableCrashReport -msMaxPlayersOverride {7} -alRuntimeConfig "{6}" -vdepSpawnPerf -vdepPlayerSpawn -alSpawnBenchmark' -f $project, $world, $addons, $serverProfile, $serverLogs, $MaxFps, $configAlias, $Capacity
$clientArgs = '-client 127.0.0.1 -addons {4} -addonsDir "{0}" -profile "{1}" -logsDir "{2}" -logLevel debug -maxFPS {3} -noThrow -disableCrashReport -alSpawnBenchmark -forceUpdate -noSplash' -f $addons, $clientProfile, $clientLogs, $MaxFps, $addonGuid
if ($LocalTestIdentity) {
    $serverArgs += ' -noBackend -alSpawnBenchmarkLocalIdentity'
    $clientArgs += ' -noBackend -alSpawnBenchmarkLocalIdentity'
}
$clientCommand = 'Start-Process -FilePath ''{0}'' -ArgumentList ''{1}''' -f $ClientExe.Replace("'", "''"), $clientArgs.Replace("'", "''")
[IO.File]::WriteAllText((Join-Path $OutputDirectory 'Join-Client.ps1'), $clientCommand + [Environment]::NewLine, $utf8)
$summaryScript = Join-Path $repoRoot 'milslop\enfusion_addons\MilSlopCore\tools\Summarize-ALSpawnBenchmark.py'
$summaryArguments = @($summaryScript, (Join-Path $serverLogs 'console.log'), '--client-log',
    (Join-Path $clientLogs 'console.log'), '--same-machine', '--output-dir', (Join-Path $OutputDirectory 'report'))
$summaryCommand = 'param([string]$ReviewerNote = '''')' + [Environment]::NewLine +
    '$reviewerArguments = @()' + [Environment]::NewLine +
    'if ($ReviewerNote) { $reviewerArguments = @(''--reviewer-note'', $ReviewerNote) }' + [Environment]::NewLine + '& python ' +
    (($summaryArguments | ForEach-Object { "'" + $_.Replace("'", "''") + "'" }) -join ' ') +
    ' @reviewerArguments' + [Environment]::NewLine + 'exit $LASTEXITCODE' + [Environment]::NewLine
[IO.File]::WriteAllText((Join-Path $OutputDirectory 'Summarize-Run.ps1'), $summaryCommand, $utf8)
$manifest = [ordered]@{
    schema = 1; sameMachine = $true; machine = $env:COMPUTERNAME
    revision = (& git -c "safe.directory=$($repoRoot.Replace('\','/'))" -C $repoRoot rev-parse HEAD)
    sourceChanges = @(& git -c "safe.directory=$($repoRoot.Replace('\','/'))" -C $repoRoot status --short)
    serverVersion = (Get-Item -LiteralPath $ServerExe).VersionInfo.FileVersion
    clientVersion = (Get-Item -LiteralPath $ClientExe).VersionInfo.FileVersion
    serverArguments = $serverArgs; clientArguments = $clientArgs
    durationSeconds = $DurationSeconds; warmupSeconds = $WarmupSeconds; liveSeconds = $LiveSeconds
    overrideMatchupTimeLimits = $overrideMatchupTimeLimits
    capacity = $Capacity; maxFps = $MaxFps; attendanceConfirmed = $false
    fullPopulation = $FullPopulation.IsPresent
    expectedConnectedHumans = $(if ($FullPopulation) { 1 } else { $null })
    requiredPlaylistEntries = $requiredPlaylistEntries
    populationPolicy = $(if ($FullPopulation) { 'replacement-only; vacant human seats filled to derived team hard limits' } else { 'authored' })
    exerciseRespawn = $ExerciseRespawn.IsPresent
    excludedDraftArenas = $ExcludeDraftArena
    localTestIdentity = $LocalTestIdentity.IsPresent
    timingScope = 'Accelerated authored AL rotation; local diagnostic client and server share hardware.'
}
[IO.File]::WriteAllText((Join-Path $OutputDirectory 'manifest.json'), ($manifest | ConvertTo-Json -Depth 8), $utf8)
Write-Host "Session files: $OutputDirectory"
Write-Host "Client join script: $(Join-Path $OutputDirectory 'Join-Client.ps1')"
Write-Host "Report script: $(Join-Path $OutputDirectory 'Summarize-Run.ps1')"
if ($PrepareOnly) {
    Write-Host ('Start-Process -FilePath ''{0}'' -ArgumentList ''{1}'' -WindowStyle Hidden' -f $ServerExe.Replace("'", "''"), $serverArgs.Replace("'", "''"))
    return
}
$serverProcess = $null
$clientProcess = $null
try {
    $serverProcess = Start-Process -FilePath $ServerExe -ArgumentList $serverArgs -WorkingDirectory (Split-Path -Parent $ServerExe) -PassThru -WindowStyle Hidden
    Write-Host "Server PID $($serverProcess.Id). Waiting for the actual host to start."
    $readyDeadline = (Get-Date).AddSeconds(120)
    $console = Join-Path $serverLogs 'console.log'
    $ready = $false
    while ((Get-Date) -lt $readyDeadline) {
        Start-Sleep -Seconds 2
        if (Test-Path -LiteralPath $console) {
            $text = Get-Content -LiteralPath $console -Raw -Encoding UTF8
            if ($text -match 'MS_HOST event=configuration_failed') { throw "Server initialization failed: $console" }
            if ($text -match 'MS_HOST event=started') { $ready = $true; break }
        }
        if ($serverProcess.HasExited) { throw "Server exited during initialization: $console" }
    }
    if (-not $ready) { throw "Host did not become ready: $console" }
    if ($LaunchClient) {
        $clientProcess = Start-Process -FilePath $ClientExe -ArgumentList $clientArgs -WorkingDirectory (Split-Path -Parent $ClientExe) -PassThru
        Write-Host "Diagnostic game client PID $($clientProcess.Id) launched for the reviewer."
    }
    Write-Host "Ready at 127.0.0.1:2001. Observe camera, facing, and input at each handoff. Server log: $console"
    $deadline = (Get-Date).AddSeconds($DurationSeconds)
    $reported = 0
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 5
        if ($serverProcess.HasExited) { throw "Server exited before the requested observation window: $console" }
        if ($clientProcess -and $clientProcess.HasExited) {
            $clientConsole = Join-Path $clientLogs 'console.log'
            $clientText = ''
            if (Test-Path -LiteralPath $clientConsole) { $clientText = Get-Content -LiteralPath $clientConsole -Raw -Encoding UTF8 }
            if ($clientText -notmatch 'MS_SPAWN_BENCH event=client_controlled[^\r\n]*body=(?!none)') {
                throw "Client exited before any controlled body was observed: $clientConsole"
            }
            Write-Host "Client exited with code $($clientProcess.ExitCode); ending observation."
            break
        }
        $text = Get-Content -LiteralPath $console -Raw -Encoding UTF8
        $events = @([regex]::Matches($text, '(?m)^.*(?:MS_SPAWN_BENCH event=(?:materialized|server_possessed)|AL_POPULATION event=live_begin|MS_HOST event=phase).*$'))
        for ($index = $reported; $index -lt $events.Count; $index++) { Write-Host $events[$index].Value }
        $reported = $events.Count
    }
    Write-Host "Observation window ended. Logs and manifest: $OutputDirectory"
} finally {
    foreach ($ownedProcess in @($clientProcess, $serverProcess)) {
        if ($ownedProcess -and -not $ownedProcess.HasExited) {
            $ownedProcess.Kill()
            $null = $ownedProcess.WaitForExit(5000)
        }
    }
}
