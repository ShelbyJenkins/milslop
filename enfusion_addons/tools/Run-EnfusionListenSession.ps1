[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$World,
    [Parameter(Mandatory)][int]$Port,
    [Parameter(Mandatory)][string]$ReadyPattern,
    [string]$Matchup,
    [switch]$HostOnly,
    [switch]$LateJoin,
    [switch]$NoSound,
    [switch]$ShowClient = $true,
    [string]$FinishPattern,
    [int]$FinishSeconds,
    [switch]$LowestGraphics,
    [ValidateSet('respawn', 'area')][string]$MotorPoolValidation,
    [switch]$S105SeatValidation,
    [switch]$EnclosedSeatValidation,
    [switch]$WindowMeleeValidation
)
$ErrorActionPreference = 'Stop'
if ($FinishPattern -and !$HostOnly) { throw 'FinishPattern requires HostOnly.' }
if ($LateJoin -and $HostOnly) { throw 'LateJoin requires the host and initial observer.' }
if (@($MotorPoolValidation, $S105SeatValidation, $EnclosedSeatValidation, $WindowMeleeValidation).Where({ $_ }).Count -gt 1) { throw 'Select one multiplayer validation.' }
$validation = if ($MotorPoolValidation) { "MotorPool $MotorPoolValidation" } elseif ($S105SeatValidation) { 'S105 shooting seats' } elseif ($EnclosedSeatValidation) { 'Enclosed shooting seats' } elseif ($WindowMeleeValidation) { 'Passenger window melee' }
if ($validation -and ($HostOnly -or $LateJoin)) { throw "$validation requires the listen host and one observer." }
. (Join-Path $PSScriptRoot 'Enfusion-Projects.ps1')

function Read-ValidationVerdict([string]$Profile, [string]$Peer) {
    $peerLog = Get-ChildItem -LiteralPath $Profile -Recurse -Filter console.log | Select-Object -First 1
    if (!$peerLog) { return $false }
    if ($S105SeatValidation -or $EnclosedSeatValidation -or $WindowMeleeValidation) {
        $output = Get-Content -LiteralPath $peerLog.FullName -Raw
        $suite = if ($WindowMeleeValidation) { 'MS_WINDOW_MELEE' } elseif ($EnclosedSeatValidation) { 'MS_ENCLOSED_SEATS' } else { 'MS_S105_SHOOTING_TEST' }
        if ($output -match ('(?:{0} FAIL|Virtual Machine Exception|Can.t compile "[^"]+" script module|RplConnection::ValidationError|RplCreationError|Kicked from game\.)[^\r\n]*' -f $suite)) {
            throw "$Peer failed: $($Matches[0]). Log: $($peerLog.FullName)"
        }
        $server = [int]($Peer -eq 'host')
        if ($WindowMeleeValidation -and $output -match "$suite COMPLETE server=$server\b") {
            foreach ($vehicle in 'S105_LightBlue', 'MS_UAZ469_Covered', 'MS_M998_Covered', 'MS_M998_CoveredLong', 'MS_M1025_Hardtop') {
                foreach ($seat in 'Passenger_r01', 'Passenger_l02', 'Passenger_r02') {
                    if ($output -notmatch "$suite PASS vehicle=$vehicle seat=$seat\b") { throw "$Peer missing $vehicle $seat. Log: $($peerLog.FullName)" }
                }
            }
            foreach ($pair in 'Passenger_r01 window_rf', 'Passenger_l02 window_lr', 'Passenger_r02 window_rr') {
                $seat, $pane = $pair.Split(' ')
                foreach ($part in $pane, "${pane}2") {
                    if ($output -notmatch "$suite PASS vehicle=S105_LightBlue seat=$seat pane=$part\b") { throw "$Peer missing S105 $part. Log: $($peerLog.FullName)" }
                }
            }
        }
        return [bool]($output -match "$suite COMPLETE server=$server\b")
    }
    $complete = $false
    foreach ($line in Get-Content -LiteralPath $peerLog.FullName) {
        if ($line -match "MP_VALIDATION suite=$MotorPoolValidation peer=(?:host|client) event=(?:case|complete)\b.*\bresult=FAIL\b") {
            throw "MotorPool $MotorPoolValidation $Peer failed: $line. Log: $($peerLog.FullName)"
        }
        if ($line -match "MP_VALIDATION suite=$MotorPoolValidation peer=$Peer event=complete result=PASS\b") { $complete = $true }
    }
    return $complete
}

function Get-S105SeatResults([string]$Profile, [string]$Peer) {
    $log = Get-ChildItem -LiteralPath $Profile -Recurse -Filter console.log | Select-Object -First 1
    $output = Get-Content -LiteralPath $log.FullName -Raw
    $passengers = @('Passenger_r01', 'Passenger_l02', 'Passenger_r02')
    $cases = foreach ($from in $passengers) {
        "door_action seat=$from"
        foreach ($to in $passengers + 'PilotCompartment') {
            if ($from -ne $to) { "free_look from=$from to=$to" }
        }
    }
    foreach ($case in $cases) {
        $result = 'MISSING'
        if ($output -match "MS_S105_SHOOTING_TEST CASE_FAIL $case\b([^\r\n]*)") { $result = 'FAIL' + $Matches[1] }
        elseif ($output -match "MS_S105_SHOOTING_TEST PASS $case\b") { $result = 'PASS' }
        [pscustomobject]@{ Peer = $Peer; Case = $case; Result = $result }
    }
}

function Test-EnclosedSeatResults([string]$Profile, [string]$Peer) {
    $log = Get-ChildItem -LiteralPath $Profile -Recurse -Filter console.log | Select-Object -First 1
    $server = [int]($Peer -eq 'host')
    $report = @(Select-String -LiteralPath $log.FullName -Pattern 'MS_ENCLOSED_SEATS (PASS|CASE_FAIL|COMPLETE)\b')
    $actual = @(foreach ($entry in $report) {
        if ($entry.Line -match 'MS_ENCLOSED_SEATS PASS (vehicle=\S+ check=\S+ from=\S* to=\S*)') { $Matches[1] }
    })
    $expected = foreach ($name in 'MS_M151A2_Transport', 'MS_UAZ469_Covered', 'MS_M998_Covered', 'MS_M998_CoveredLong', 'MS_M1025_Hardtop', 'MS_M998_uncovered') {
        "vehicle=$name check=layout from= to="
        $sources = @('Passenger_r01', 'Passenger_l02', 'Passenger_r02')
        if ($name -eq 'MS_UAZ469_Covered') { $sources += 'Passenger_m02' }
        $targets = $sources
        if ($name -ne 'MS_M998_uncovered') { $targets += 'PilotCompartment' }
        $window = if ($name -eq 'MS_M151A2_Transport') { 'open_canvas' } else { 'window' }
        foreach ($from in $sources) {
            if ($name -ne 'MS_M998_uncovered' -and $from -ne 'Passenger_m02') {
                foreach ($check in $window, 'boarding', 'door_key', 'single_x', 'reentry') {
                    "vehicle=$name check=$check from=$from to="
                }
            }
            foreach ($to in $targets) {
                if ($from -ne $to) { "vehicle=$name check=free_look from=$from to=$to" }
            }
        }
    }
    $difference = @(Compare-Object -ReferenceObject $expected -DifferenceObject $actual)
    foreach ($case in $difference) { Write-Host "$Peer $($case.SideIndicator) $($case.InputObject)" }
    $failures = $report -match 'MS_ENCLOSED_SEATS CASE_FAIL\b'
    $complete = $report -match "MS_ENCLOSED_SEATS COMPLETE server=$server\b"
    ($failures + $complete) | ForEach-Object { Write-Host $_.Line }
    return !$difference -and !$failures -and [bool]($complete -match '\bfailures=0 vehicles=6 seats=19 checks=139\b')
}

$workspace = Get-EnfusionWorkspaceRoot
$roots = @(Get-RepositoryAddonSearchRoots $workspace)
$project = (Resolve-Path -LiteralPath $Project).Path
if (!(Test-Path -LiteralPath (Join-Path (Split-Path $project) 'resourceDatabase.rdb'))) { throw 'Missing resourceDatabase.rdb. Open and close the owning project in Workbench to regenerate it.' }
$gameDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger'
$workshop = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$sourceWorld = $World
if (![IO.Path]::IsPathRooted($sourceWorld)) {
    $relativeWorld = $World -replace '^\$[^:]+:', ''
    $worldProject = Find-WorldProject $relativeWorld $workspace
    $sourceWorld = Join-Path (Split-Path $worldProject) $relativeWorld
}
$graph = Get-EnfusionProjectGraph $project ($roots + @($workshop)) @(Get-WorldAddonGuids $sourceWorld)
if (Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue) { throw "Listen server port $Port is already in use." }
$session = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetFileNameWithoutExtension($World) + '-' + [Guid]::NewGuid().ToString('N'))
$hostProfile = Join-Path $session 'host'
$clientProfile = Join-Path $session 'client'
New-Item -ItemType Directory -Force -Path $hostProfile, $clientProfile | Out-Null
if ($Matchup) {
    $copyDirectory = Join-Path $session 'scenario'
    New-Item -ItemType Directory -Path $copyDirectory | Out-Null
    Copy-Item -LiteralPath $sourceWorld -Destination $copyDirectory
    $sourceLayers = [IO.Path]::ChangeExtension($sourceWorld, $null).TrimEnd('.') + '_Layers'
    Copy-Item -LiteralPath $sourceLayers -Destination $copyDirectory -Recurse
    $pattern = '(?s)(m_sMatchupId\s+"' + [regex]::Escape($Matchup) + '"(?:[^{}"]|"[^"]*")*?\bm_eActivation\s+)(?:ENABLED|DISABLED|0|1)\b'
    $selected = 0
    foreach ($layer in Get-ChildItem -LiteralPath $copyDirectory -Recurse -Filter '*.layer') {
        $text = [IO.File]::ReadAllText($layer.FullName) -replace '\bm_eActivation\s+(?:ENABLED|1)\b', 'm_eActivation DISABLED'
        $selected += [regex]::Matches($text, $pattern).Count
        $text = [regex]::Replace($text, $pattern, '${1}ENABLED')
        [IO.File]::WriteAllText($layer.FullName, $text, (New-Object Text.UTF8Encoding($false)))
    }
    if ($selected -ne 1) { throw "Expected one authored matchup '$Matchup'; found $selected." }
    $World = Join-Path $copyDirectory (Split-Path $sourceWorld -Leaf)
}
$common = @('-gproj', (Quote-Argument $project), '-addons', ($graph.LoadedGuids -join ','),
    '-addonsDir', (Quote-Argument ((@("$gameDirectory/addons") + $roots + @($workshop)) -join ',')),
    '-logLevel', 'debug', '-noThrow', '-disableCrashReporter', '-noPause', '-maxFPS', '60', '-forceUpdate', '-logsDir', 'session')
if ($NoSound) { $common += '-noSound' }
if ($LowestGraphics -or $EnclosedSeatValidation -or $WindowMeleeValidation) {
    # The game reads graphics settings from the profile's per-account save folder, so reuse the folder names of the real profile.
    $accounts = @(Get-ChildItem -LiteralPath (Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/profile/.save') -Directory -Filter 'app*_user*' -ErrorAction SilentlyContinue)
    if ($LowestGraphics -and !$accounts) { throw 'LowestGraphics needs a game profile: start Arma Reforger once.' }
    foreach ($peerProfile in @($hostProfile, $clientProfile)) {
        foreach ($account in $accounts) {
            $settings = Join-Path $peerProfile "profile/.save/$($account.Name)/settings"
            New-Item -ItemType Directory -Force -Path $settings | Out-Null
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'LowestGraphics.conf') -Destination (Join-Path $settings 'ReforgerEngineSettings.conf')
        }
    }
}
if ($LowestGraphics) {
    # A 320x180 window at 20% render scale crashed the game at startup.
    $common += @('-window', '-screenWidth', '640', '-screenHeight', '360')
}
if ($LateJoin -or $validation) { $common += '-noBackend' }
if ($S105SeatValidation) { $common += '-msS105SeatValidation' }
if ($WindowMeleeValidation) { $common += '-msWindowMeleeValidation' }
$hostProcess = $null
$clientProcess = $null
$lateProcess = $null
$lateProfile = $null
$clientWindowStyle = if ($ShowClient) { 'Normal' } else { 'Hidden' }
try {
    Write-Output "Starting $World. Host only: $HostOnly. Logs: $session"
    $hostArgs = $common + @('-server', (Quote-Argument $World), '-addr', "127.0.0.1:$Port", '-profile', (Quote-Argument $hostProfile))
    $hostProcess = Start-Process -FilePath (Join-Path $gameDirectory 'ArmaReforgerSteamDiag.exe') -ArgumentList $hostArgs -WorkingDirectory $gameDirectory -WindowStyle $clientWindowStyle -PassThru
    $deadline = (Get-Date).AddSeconds(90)
    do {
        Start-Sleep -Milliseconds 500
        $hostProcess.Refresh()
        if ($hostProcess.HasExited) { throw "Listen host exited; see $hostProfile." }
        if ((Get-Date) -gt $deadline) { throw "Listen host did not become ready; see $hostProfile." }
        $log = Get-ChildItem -LiteralPath $hostProfile -Recurse -Filter console.log | Select-Object -First 1
        if ($validation) { $null = Read-ValidationVerdict $hostProfile 'host' }
        $ready = $log -and (Select-String -LiteralPath $log.FullName -Pattern $ReadyPattern -Quiet)
    } while (!$ready)
    if ($HostOnly) {
        Write-Output "Single game instance running. Host PID $($hostProcess.Id)."
        if ($FinishPattern) {
            $finishDeadline = (Get-Date).AddSeconds($FinishSeconds)
            do {
                Start-Sleep -Milliseconds 500
                $hostProcess.Refresh()
                if ($hostProcess.HasExited) { throw "Host exited before test completion; see $hostProfile." }
                if ($FinishSeconds -gt 0 -and (Get-Date) -gt $finishDeadline) { throw "Test did not finish within $FinishSeconds s; see $hostProfile." }
                $output = Get-Content -LiteralPath $log.FullName -Raw
            } while ($output -notmatch $FinishPattern)
            Write-Output "Test finished. Results: $hostProfile"
        }
        else { $hostProcess.WaitForExit() }
    }
    else {
        $clientArgs = $common + @('-client', "127.0.0.1:$Port", '-profile', (Quote-Argument $clientProfile), '-userName', 'Observer')
        $clientProcess = Start-Process -FilePath (Join-Path $gameDirectory 'ArmaReforgerSteamDiag.exe') -ArgumentList $clientArgs -WorkingDirectory $gameDirectory -WindowStyle $clientWindowStyle -PassThru
        if ($validation) {
            Write-Output "Waiting for $validation results from both peers. Host PID $($hostProcess.Id); client PID $($clientProcess.Id)."
            $timeout = if ($EnclosedSeatValidation) { 1800 } elseif ($S105SeatValidation) { 900 } else { 600 }
            $deadline = (Get-Date).AddSeconds($timeout)
            do {
                Start-Sleep -Milliseconds 500
                $hostDone = Read-ValidationVerdict $hostProfile 'host'
                $clientDone = Read-ValidationVerdict $clientProfile 'client'
                if ($hostDone -and $clientDone) { break }
                $hostProcess.Refresh()
                $clientProcess.Refresh()
                if ($hostProcess.HasExited -or $clientProcess.HasExited) { throw "A peer exited before both validation reports arrived; see $session." }
                if ((Get-Date) -gt $deadline) { throw "$validation timed out: host complete=$hostDone, client complete=$clientDone. Logs: $session" }
            } while ($true)
            if ($S105SeatValidation) {
                $results = @(Get-S105SeatResults $hostProfile 'host') + @(Get-S105SeatResults $clientProfile 'client')
                foreach ($case in $results) { Write-Output "$($case.Peer) $($case.Case) $($case.Result)" }
                $failed = @($results | Where-Object { $_.Result -ne 'PASS' } | ForEach-Object { "$($_.Peer) $($_.Case) $($_.Result)" })
                if ($failed) { throw ("S105 seat validation failed: " + ($failed -join '; ') + ". Logs: $session") }
            }
            if ($EnclosedSeatValidation) {
                $hostPassed = Test-EnclosedSeatResults $hostProfile 'host'
                $clientPassed = Test-EnclosedSeatResults $clientProfile 'client'
                if (!$hostPassed -or !$clientPassed) { throw "$validation failed. Logs: $session" }
            }
        }
        else {
            Write-Output "Session running. Close the observer client to stop both peers. Host PID $($hostProcess.Id); client PID $($clientProcess.Id)."
        }
        if ($LateJoin) {
            $null = Read-Host 'Complete the initial pilot and ownership checks. Press Enter here when the fixture is ready for the late observer'
            if ($hostProcess.HasExited -or $clientProcess.HasExited) { throw 'An initial peer exited before the late-join stage.' }
            $lateProfile = Join-Path $session 'late-client'
            New-Item -ItemType Directory -Path $lateProfile | Out-Null
            $lateArgs = $common + @('-client', "127.0.0.1:$Port", '-profile', (Quote-Argument $lateProfile), '-userName', 'LateObserver')
            $lateProcess = Start-Process -FilePath (Join-Path $gameDirectory 'ArmaReforgerSteamDiag.exe') -ArgumentList $lateArgs -WorkingDirectory $gameDirectory -WindowStyle $clientWindowStyle -PassThru
            Write-Output "Late observer PID $($lateProcess.Id). Review all three peers; closing the initial observer stops the session. This attended run does not produce an automatic pass."
        }
        if (!$validation) { $clientProcess.WaitForExit() }
        foreach ($peerProfile in @($hostProfile, $clientProfile, $lateProfile) | Where-Object { $_ }) {
            $peerLogs = Get-ChildItem -LiteralPath $peerProfile -Recurse -Filter console.log
            if (!$peerLogs) { throw "Peer produced no console log: $peerProfile" }
        }
        if ($validation) { Write-Output "$validation passed on the host and observer. Logs: $session" }
    }
}
finally {
    Stop-OwnedProcess $lateProcess $session
    Stop-OwnedProcess $clientProcess $session
    Stop-OwnedProcess $hostProcess $session
}
