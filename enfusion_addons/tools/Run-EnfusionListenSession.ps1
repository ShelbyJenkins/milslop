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
    [ValidateSet('respawn', 'area')][string]$MotorPoolValidation
)
$ErrorActionPreference = 'Stop'
if ($FinishPattern -and !$HostOnly) { throw 'FinishPattern requires HostOnly.' }
if ($LateJoin -and $HostOnly) { throw 'LateJoin requires the host and initial observer.' }
if ($MotorPoolValidation -and ($HostOnly -or $LateJoin)) { throw 'MotorPool validation requires the listen host and one observer.' }
. (Join-Path $PSScriptRoot 'Enfusion-Projects.ps1')

function Read-MotorPoolVerdict([string]$Profile, [string]$Peer) {
    $peerLog = Get-ChildItem -LiteralPath $Profile -Recurse -Filter console.log | Select-Object -First 1
    if (!$peerLog) { return $false }
    $complete = $false
    foreach ($line in Get-Content -LiteralPath $peerLog.FullName) {
        if ($line -match "MP_VALIDATION suite=$MotorPoolValidation peer=(?:host|client) event=(?:case|complete)\b.*\bresult=FAIL\b") {
            throw "MotorPool $MotorPoolValidation $Peer failed: $line. Log: $($peerLog.FullName)"
        }
        if ($line -match "MP_VALIDATION suite=$MotorPoolValidation peer=$Peer event=complete result=PASS\b") { $complete = $true }
    }
    return $complete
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
if ($LowestGraphics) {
    # The game reads graphics settings from the profile's per-account save folder, so reuse the folder names of the real profile.
    $accounts = @(Get-ChildItem -LiteralPath (Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/profile/.save') -Directory -Filter 'app*_user*' -ErrorAction SilentlyContinue)
    if (!$accounts) { throw 'LowestGraphics needs a game profile: start Arma Reforger once.' }
    foreach ($peerProfile in @($hostProfile, $clientProfile)) {
        foreach ($account in $accounts) {
            $settings = Join-Path $peerProfile "profile/.save/$($account.Name)/settings"
            New-Item -ItemType Directory -Force -Path $settings | Out-Null
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'LowestGraphics.conf') -Destination (Join-Path $settings 'ReforgerEngineSettings.conf')
        }
    }
    # A 320x180 window at 20% render scale crashed the game at startup.
    $common += @('-window', '-screenWidth', '640', '-screenHeight', '360')
}
if ($LateJoin -or $MotorPoolValidation) { $common += '-noBackend' }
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
        if ($MotorPoolValidation) { $null = Read-MotorPoolVerdict $hostProfile 'host' }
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
        if ($MotorPoolValidation) {
            Write-Output "Waiting for MotorPool $MotorPoolValidation results from both peers. Host PID $($hostProcess.Id); client PID $($clientProcess.Id)."
            $deadline = (Get-Date).AddSeconds(600)
            do {
                Start-Sleep -Milliseconds 500
                $hostDone = Read-MotorPoolVerdict $hostProfile 'host'
                $clientDone = Read-MotorPoolVerdict $clientProfile 'client'
                if ($hostDone -and $clientDone) { break }
                $hostProcess.Refresh()
                $clientProcess.Refresh()
                if ($hostProcess.HasExited -or $clientProcess.HasExited) { throw "A peer exited before both validation reports arrived; see $session." }
                if ((Get-Date) -gt $deadline) { throw "MotorPool $MotorPoolValidation timed out: host complete=$hostDone, client complete=$clientDone. Logs: $session" }
            } while ($true)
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
        if (!$MotorPoolValidation) { $clientProcess.WaitForExit() }
        foreach ($peerProfile in @($hostProfile, $clientProfile, $lateProfile) | Where-Object { $_ }) {
            $peerLogs = Get-ChildItem -LiteralPath $peerProfile -Recurse -Filter console.log
            if (!$peerLogs) { throw "Peer produced no console log: $peerProfile" }
        }
        if ($MotorPoolValidation) { Write-Output "MotorPool $MotorPoolValidation passed on the host and observer. Logs: $session" }
    }
}
finally {
    Stop-OwnedProcess $lateProcess $session
    Stop-OwnedProcess $clientProcess $session
    Stop-OwnedProcess $hostProcess $session
}
