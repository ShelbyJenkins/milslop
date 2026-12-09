param(
    [Parameter(Mandatory=$true)][string]$SessionDirectory,
    [ValidateRange(120,1800)][int]$DurationSeconds = 1200,
    [switch]$InvalidAuthoring,
    [switch]$ShowClient = $true,
    [switch]$PlayOnly,
    [switch]$AutoArena,
    [switch]$RotationLateJoin
)
$ErrorActionPreference = 'Stop'
if ($RotationLateJoin) {
    if ($InvalidAuthoring) { throw 'RotationLateJoin cannot be combined with InvalidAuthoring.' }
    $AutoArena = $true
    $PlayOnly = $true
}
function Get-MSArenaPlacementCount([string]$arenaName) {
    # The saved receipt is the authoring expectation; hosted counts must agree with it.
    $addonRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\addon'))
    $layer = Join-Path $addonRoot ('Worlds\MS_Everon_Layers\' + $arenaName + '.layer')
    $references = [regex]::Matches((Get-Content -LiteralPath $layer -Raw -Encoding UTF8), 'm_rSnapshot\s+"\{[0-9A-F]{16}\}([^"\r\n]+)"')
    if ($references.Count -ne 1) { throw "Expected one saved snapshot reference in $layer; found $($references.Count)." }
    $receipt = [IO.Path]::GetFullPath((Join-Path $addonRoot $references[0].Groups[1].Value))
    if (-not $receipt.StartsWith($addonRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw "Snapshot path leaves the Everon add-on: $receipt" }
    if (-not (Test-Path -LiteralPath $receipt)) { throw "No saved snapshot receipt for $arenaName at $receipt. Prepare the Everon snapshot cache before creating this test session." }
    $text = Get-Content -LiteralPath $receipt -Raw -Encoding UTF8
    if ($text -notmatch '(?s)m_aPrefabs \{\r?\n(.*?)\r?\n \}') { throw "The receipt for $arenaName lists no generated prefabs: $receipt" }
    $count = ([regex]::Matches($Matches[1], '"\{[0-9A-F]{16}\}[^"]+"')).Count
    if ($count -lt 1) { throw "The receipt for $arenaName lists no generated prefabs: $receipt" }
    return $count
}
if ($RotationLateJoin) {
    $skauCount = Get-MSArenaPlacementCount 'SkauPoint'
    $vanillaCount = Get-MSArenaPlacementCount 'Vanilla'
    $ownershipRootCount = 3 # MatchRoot, Arena, Actors; Warmup is gone before combat.
}
$manifest = Get-Content -LiteralPath (Join-Path $SessionDirectory 'manifest.json') -Raw | ConvertFrom-Json
if (Get-Process -Name ArmaReforgerServerDiag,ArmaReforgerServer,ArmaReforgerSteamDiag,ArmaReforgerSteam -ErrorAction SilentlyContinue) { throw 'An existing server or client is running. Finish that session first.' }
if (Get-NetUDPEndpoint -LocalPort 2001 -ErrorAction SilentlyContinue) { throw 'Port 2001 belongs to another session.' }
$serverExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe'
$clientExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe'
$control = Join-Path $SessionDirectory 'server/profile/MSContentValidation'
New-Item -ItemType Directory -Path $control -Force | Out-Null
$serverConsole = Join-Path $SessionDirectory 'server/logs/console.log'
$clientConsole = Join-Path $SessionDirectory 'client/logs/console.log'
$arguments = ' -noPause -msValidateMatchOwnership -msValidateArenaContent'
if ($InvalidAuthoring) { $arguments += ' -noSound -msArenaContentInvalidAuthoring' }
else { $arguments += ' -msArenaContentAcceptance' }
if ($PlayOnly) { $arguments += ' -msArenaContentPlayOnly' }
if ($AutoArena) { $arguments += ' -msValidateAutoArena' }
if ($RotationLateJoin) { $arguments += ' -msArenaContentRotation' }
$started = New-Object System.Collections.Generic.List[object]
$serverLog = ''
$clientLog = ''
$ready = $false
$stopped = $false
try {
    $server = Start-Process -FilePath $serverExe -ArgumentList ($manifest.serverArguments + $arguments) -WorkingDirectory (Split-Path -Parent $serverExe) -WindowStyle Hidden -PassThru
    $started.Add([pscustomobject]@{ Id=$server.Id; Name=$server.ProcessName; Start=$server.StartTime })
    Write-Output "Dedicated server PID $($server.Id)"
    $deadline = (Get-Date).AddSeconds($DurationSeconds)
    $joined = $false
    $released = $false
    $reported = 0
    $finishAt = $null
    $rotationStep = 0
    $advanceAt = $null
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if ($server.HasExited) { throw "Server exited. See $serverConsole" }
        if (-not (Test-Path -LiteralPath $serverConsole)) { continue }
        $serverLog = Get-Content -LiteralPath $serverConsole -Raw -Encoding UTF8
        if ($InvalidAuthoring -and $serverLog -match 'MS_HOST event=configuration_failed reason=arena_content_invalid_prefab:MS_IncompleteDisabledPlacement:') {
            if ($serverLog -match 'MS_MATCH_ROOT event=created') { throw 'Invalid authoring created a match.' }
            Write-Output 'The production compiler rejected the enabled placement with a missing prefab and named its source; no match was created.'
            $stopped = $true
            break
        }
        if ($serverLog -match 'MS_HOST event=configuration_failed') { throw "Server error. See $serverConsole" }
        $joinEvent = 'MS_CONTENT_ACCEPTANCE event=held generation=1 built=[1-8]'
        if ($PlayOnly) { $joinEvent = 'MS_HOST event=started' }
        if ($RotationLateJoin) {
            if ($rotationStep -eq 0 -and $serverLog -match 'MS_ROTATION event=server_live generation=1 arena=skaupoint ') {
                Set-Content -LiteralPath (Join-Path $control 'damage.txt') -Value 'Exercise changed state before the late join.' -Encoding UTF8
                Set-Content -LiteralPath (Join-Path $control 'move.txt') -Value 'Move the unoccupied vehicle before the late join.' -Encoding UTF8
                $rotationStep = 1
                Write-Output 'Skau Point is live with no client connected; changing the wreck and vehicle before the late join.'
            }
            $joinEvent = 'MS_SKAU_VALIDATION event=ruin generation=1 replicated=1 '
        }
        if (-not $InvalidAuthoring -and -not $joined -and $serverLog -match $joinEvent) {
            $style = 'Hidden'
            if ($ShowClient) { $style = 'Normal' }
            $client = Start-Process -FilePath $clientExe -ArgumentList ($manifest.clientArguments + $arguments) -WorkingDirectory (Split-Path -Parent $clientExe) -WindowStyle $style -PassThru
            $started.Add([pscustomobject]@{ Id=$client.Id; Name=$client.ProcessName; Start=$client.StartTime })
            $joined = $true
            Write-Output "Single client PID $($client.Id)"
        }
        if ($joined -and $client.HasExited) {
            Set-Content -LiteralPath (Join-Path $control 'stop.txt') -Value 'Client closed; finish native teardown.' -Encoding UTF8
        }
        if (Test-Path -LiteralPath $clientConsole) {
            $clientLog = Get-Content -LiteralPath $clientConsole -Raw -Encoding UTF8
        }
        if (-not $PlayOnly -and -not $released -and $clientLog -match 'MS_CONTENT_VALIDATION event=client_live generation=1 present=([1-8])\b') {
            $seen = [int]$Matches[1]
            $held = [regex]::Match($serverLog, 'MS_CONTENT_ACCEPTANCE event=held generation=1 built=(\d+)')
            if ($held.Success -and $seen -eq [int]$held.Groups[1].Value) {
                Set-Content -LiteralPath (Join-Path $control 'release.txt') -Value 'The late-joining client observed every partial root.' -Encoding UTF8
                $released = $true
                Write-Output "Late-joining client observed all $seen partial roots; releasing the ordinary builder."
            }
        }
        $events = @([regex]::Matches($serverLog, '(?m)^.*(?:MS_CONTENT_ACCEPTANCE|MS_CONTENT_VALIDATION event=(?:cancel|disposed)|MS_MATCH_ROOT event=verify|MS_HOST event=phase|MS_ROTATION).*$'))
        for ($index=$reported; $index -lt $events.Count; $index++) { Write-Output $events[$index].Value }
        $reported = $events.Count
        if ($RotationLateJoin -and $rotationStep -ge 1 -and $rotationStep -le 3) {
            $arena = 'skaupoint'
            $placementCount = $skauCount
            if ($rotationStep -eq 1) { $placementCount = $skauCount - 1 }
            $passThroughWalls = 2
            if ($rotationStep -eq 2) { $arena = 'vanilla'; $placementCount = $vanillaCount }
            $clientReady = 'MS_ROTATION event=client_ready generation=' + $rotationStep + ' arena=' + $arena + ' placements=' + $placementCount + ' roots=' + $ownershipRootCount + ' passThroughWalls=' + $passThroughWalls + ' outerMeshes=[1-9]'
            $humanReady = 'MS_CONTENT_ACCEPTANCE event=ready generation=' + $rotationStep + ' '
            $changedStateSeen = $rotationStep -ne 1 -or $clientLog -match 'MS_SKAU_VALIDATION event=client_ruin seen=1'
            if (-not $advanceAt -and $clientLog -match $clientReady -and $serverLog -match $humanReady -and $changedStateSeen) {
                $dwellSeconds = 10
                if ($rotationStep -eq 3) {
                    $dwellSeconds = 20
                }
                # Explicit -ShowClient retains the longer manual observation interval.
                if ($ShowClient -and $PSBoundParameters.ContainsKey('ShowClient')) { $dwellSeconds = 60 }
                $advanceAt = (Get-Date).AddSeconds($dwellSeconds)
                Write-Output "Client observed generation $rotationStep at $arena, $placementCount props, all $ownershipRootCount ownership roots and $passThroughWalls pass-through walls. Advancing in $dwellSeconds seconds."
            }
            if ($advanceAt -and (Get-Date) -ge $advanceAt) {
                $controlName = 'rebuild.txt'
                if ($rotationStep -eq 3) { $controlName = 'stop.txt' }
                Set-Content -LiteralPath (Join-Path $control $controlName) -Value 'Proceed after observing the native rotation state.' -Encoding UTF8
                $rotationStep++
                $advanceAt = $null
            }
        }
        if (-not $ready -and $PlayOnly -and $serverLog -match 'MS_CONTENT_ACCEPTANCE event=ready generation=1 ') {
            $ready = $true
            Write-Output 'The client has arrived beside the props. This play-only session skips the separately observed edge cases.'
        }
        if (-not $ready -and -not $PlayOnly -and $serverLog -match 'MS_CONTENT_ACCEPTANCE event=ready generation=4 ') {
            foreach ($generation in 1..3) {
                if ($serverLog -notmatch ('MS_MATCH_ROOT event=verify matchSequence=' + $generation + ' succeeded=1 recorded=\d+ remaining=0 globalFlush=0')) { throw "Generation $generation did not dispose on the authority." }
                if ($clientLog -notmatch ('MS_CONTENT_VALIDATION event=client_cleanup generation=' + $generation + ' present=0 previouslySeen=[1-9]\d*')) { throw "Client did not observe generation $generation cleanup." }
            }
            if ($serverLog -notmatch 'MS_HOST event=phase phase=TEARDOWN sequence=2 generation=2 [^\r\n]*failure=ARENA_ACTIVATION_FAILED reason=arena prefab needs an independent replicated root:') { throw 'The invalid runtime root was not rejected through arena activation.' }
            if ($serverLog -notmatch 'MS_HOST event=phase phase=TEARDOWN sequence=3 generation=3 [^\r\n]*failure=START_TIMEOUT') { throw 'The host start deadline did not handle the stalled combat build.' }
            if ($serverLog -match 'AL_MATCH event=starting sequence=[23] ') { throw 'Combat deployment began during a failed or timed-out arena build.' }
            $ready = $true
            Write-Output 'Late join, normal stop, invalid-root cleanup, timeout cleanup and recovery telemetry passed. The client is beside the props for attended play.'
            Write-Output "To rebuild after interaction, create $control/rebuild.txt. To finish with native teardown, create $control/stop.txt."
        }
        if ($serverLog -match 'MS_CONTENT_ACCEPTANCE event=stopped' -and -not $finishAt) { $finishAt = (Get-Date).AddSeconds(4) }
        if ($finishAt -and (Get-Date) -ge $finishAt) { $stopped = $true; break }
    }
    if (-not $stopped) { throw 'The bounded session ended without a completed stop; attended acceptance is incomplete.' }
    if (-not $InvalidAuthoring -and -not $ready) { throw 'The session stopped before recovery reached attended play.' }
    if ($RotationLateJoin) {
        if ($rotationStep -ne 4) { throw 'The rotation stopped before completing Skau Point -> Vanilla -> Skau Point.' }
        foreach ($generation in 1..3) {
            if ($serverLog -notmatch ('MS_MATCH_ROOT event=verify matchSequence=' + $generation + ' succeeded=1 recorded=[1-9]\d* remaining=0 globalFlush=0')) { throw "Generation $generation did not dispose on the authority." }
            if ($clientLog -notmatch ('MS_ROTATION event=client_roots_removed generation=' + $generation + ' present=0 previouslySeen=' + $ownershipRootCount + '\b')) { throw "Client did not observe all $ownershipRootCount generation $generation ownership roots removed." }
            $expected = $skauCount
            if ($generation -eq 1) { $expected = $skauCount - 1 }
            if ($generation -eq 2) { $expected = $vanillaCount }
            if ($clientLog -notmatch ('MS_CONTENT_VALIDATION event=client_cleanup generation=' + $generation + ' present=0 previouslySeen=' + $expected + '\b')) { throw "Client did not observe generation $generation content cleanup." }
        }
        if ($serverLog -notmatch 'MS_SKAU_VALIDATION event=destroyed generation=1 destroyed=1' -or $serverLog -notmatch 'MS_SKAU_VALIDATION event=vehicle_moved generation=1 distance=[5-9]') { throw 'The first generation was not changed before rotation.' }
        if ($clientLog -notmatch 'MS_SKAU_VALIDATION event=client_ruins_removed previouslySeen=1') { throw 'The client did not observe the old ruin removed.' }
        if ($clientLog -notmatch ('MS_ARENA_CAPTURE arena=SkauPoint placements=' + $skauCount + '\b')) { throw 'The late client did not capture the saved Skau Point placements.' }
        foreach ($live in @(@{ Generation = 1; Arena = 'skaupoint'; Count = $skauCount }, @{ Generation = 2; Arena = 'vanilla'; Count = $vanillaCount }, @{ Generation = 3; Arena = 'skaupoint'; Count = $skauCount })) {
            if ($serverLog -notmatch ('MS_ROTATION event=server_live generation=' + $live.Generation + ' arena=' + $live.Arena + ' placements=' + $live.Count + ' roots=' + $ownershipRootCount + '\b')) { throw "The authority did not build every receipt placement and ownership root for generation $($live.Generation) at $($live.Arena)." }
        }
        $initial = @([regex]::Matches($serverLog, 'MS_SKAU_VALIDATION event=placement generation=1 index=(\d+) class=(\S+) path=(.*?) position=(<[^>]+>) health=([^\r\n]+)'))
        $rebuilt = @([regex]::Matches($serverLog, 'MS_SKAU_VALIDATION event=placement generation=3 index=(\d+) class=(\S+) path=(.*?) position=(<[^>]+>) health=([^\r\n]+)'))
        if ($initial.Count -ne $skauCount -or $rebuilt.Count -ne $skauCount) { throw "The initial and rebuilt layouts must both contain the $skauCount receipt placements." }
        for ($index = 0; $index -lt $skauCount; $index++) {
            foreach ($group in 1..5) {
                if ($initial[$index].Groups[$group].Value -ne $rebuilt[$index].Groups[$group].Value) { throw "Placement $index did not restore its original class, transform or health." }
            }
        }
        Write-Output 'Native late join and Skau Point -> Vanilla -> Skau Point passed: changed state arrived, authored state returned, and every generation cleaned up on both peers.'
    }
} finally {
    for ($index=$started.Count-1; $index -ge 0; $index--) {
        $entry=$started[$index]
        $process=Get-Process -Id $entry.Id -ErrorAction SilentlyContinue
        if ($process -and $process.ProcessName -eq $entry.Name -and $process.StartTime -eq $entry.Start) {
            Stop-Process -Id $entry.Id
            Write-Output "Stopped owned process $($entry.Id)"
        }
    }
}
