<#
.SYNOPSIS
Runs RV_VehicleCorrections: a dedicated server, and this PC's game joined through a relay that adds latency.

.DESCRIPTION
The server runs on this PC, or on ServerHost through the burn-in's helper, which shares the burn-in's add-on
cache and server lock there. The relay delays every packet by the delay the world's test component announces.
The run passes when the client reports every case passed and neither peer logged a script error. Logs stay in
%LOCALAPPDATA%\Mil Slop\rv-vehicle-corrections.
#>
[CmdletBinding()]
param(
    [string]$ServerHost,
    [string]$GameDirectory,
    [string]$ServerDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
if (!$GameDirectory) { $GameDirectory = (Get-ReforgerInstallation game).install_dir }

# The engine keeps console.log open for writing.
function Read-Log([string]$Path) {
    if (!$Path -or !(Test-Path -LiteralPath $Path)) { return '' }
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    try { return (New-Object IO.StreamReader($stream)).ReadToEnd() } finally { $stream.Dispose() }
}

function Get-FreeUdpPort([int]$From) {
    for ($port = $From; $port -lt $From + 100; $port++) {
        if (!(Get-NetUDPEndpoint -LocalPort $port -ErrorAction SilentlyContinue)) { return $port }
    }
    throw "No free UDP port from $From."
}

$repository = Get-EnfusionWorkspaceRoot
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../TestContent/RainbowVeilTestContent.gproj'))
$workshop = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$roots = @(Get-RepositoryAddonSearchRoots $repository)
$graph = Get-EnfusionProjectGraph $project ($roots + @($workshop))
$guids = $graph.LoadedGuids -join ','
$clientExe = [IO.Path]::GetFullPath((Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'))
$runId = Get-Date -Format 'yyyyMMdd-HHmmss'
$session = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) "Mil Slop/rv-vehicle-corrections/$runId"
New-Item -ItemType Directory -Force -Path $session | Out-Null
$serverArgs = @('-addons', $guids, '-server', '$RainbowVeilTestContent:Worlds/Testing/RV_VehicleCorrections/RV_VehicleCorrections.ent',
    '-noBackend', '-maxFPS', '120', '-logLevel', 'debug', '-noThrow', '-disableCrashReporter', '-noSound')
$serverLog = Join-Path $session 'server-logs/console.log'
$clientLog = Join-Path $session 'client-logs/console.log'
$where = 'this PC'
if ($ServerHost) { $where = $ServerHost }
$server = $null
$relay = $null
$client = $null
$delay = $null
$result = 'fail'
$reason = ''

try {
    if ($ServerHost) {
        $burnIn = Join-Path $PSScriptRoot '../../MilSlopEveron/TestContent/tools'
        . (Join-Path $burnIn 'BurnIn-World.ps1')
        . (Join-Path $burnIn 'BurnIn-Addons.ps1')
        $ssh = Join-Path $env:SystemRoot 'System32\OpenSSH\ssh.exe'
        $scp = Join-Path $env:SystemRoot 'System32\OpenSSH\scp.exe'
        $sshOptions = @('-o', 'BatchMode=yes', '-o', 'ConnectTimeout=15')
        $utf8 = New-Object Text.UTF8Encoding($false)
        $stage = Join-Path $session "upload/$runId"
        New-Item -ItemType Directory -Force -Path $stage | Out-Null
        # A checkout with CRLF endings must not reach bash.
        [IO.File]::WriteAllText((Join-Path $stage 'burnin-server.sh'),
            ([IO.File]::ReadAllText((Join-Path $burnIn 'burnin-server.sh')) -replace "`r`n", "`n"), $utf8)
        Invoke-Server 'mkdir -p reforger/burnin/runs' | Out-Null
        Send-Directory $stage 'reforger/burnin/runs/'
        $remoteScript = "reforger/burnin/runs/$runId/burnin-server.sh"
        $check = Read-Values (Invoke-BurnIn 'check')
        if ($check.busy -eq '1') { throw "A burn-in server is already running on $ServerHost." }
        $pcManifest = Join-Path $GameDirectory '../../appmanifest_1874900.acf'
        $pcBuild = ''
        if (Test-Path -LiteralPath $pcManifest) { $pcBuild = [regex]::Match([IO.File]::ReadAllText($pcManifest), '"buildid"\s+"(\d+)"').Groups[1].Value }
        if ($check.build -ne $pcBuild) {
            if ($check.servers -ne '0') { throw "$ServerHost's server build $($check.build) differs from this PC's '$pcBuild', and a server is running from it." }
            Write-Output "Updating the dedicated server on $ServerHost (build $($check.build); this PC has '$pcBuild')."
            & $ssh @sshOptions $ServerHost "bash $remoteScript update"
            if ($LASTEXITCODE -ne 0) { throw "Updating the server on $ServerHost failed." }
            $check = Read-Values (Invoke-BurnIn 'check')
        }
        # The next burn-in copies back whatever this prunes from the shared cache.
        Sync-BurnInAddons (Get-BurnInAddons $graph ($repository.TrimEnd('\') + '\') $workshop) (Join-Path $session 'addons') | Out-Host
        $address = $check.address
        $port = $check.port
        if (!$address -or !$port) { throw "$ServerHost reported no address or free port." }
        $remoteArgs = @('-gproj', "@CACHE@/$(Split-Path -Leaf (Split-Path -Parent $project))/$(Split-Path -Leaf $project)",
            '-addonsDir', '@SERVER@/addons,@CACHE@', '-addr', "${address}:$port", '-profile', '@RUN@/server') + $serverArgs
        [IO.File]::WriteAllText((Join-Path $stage 'server-args.txt'), ($remoteArgs -join "`n") + "`n", $utf8)
        Send-Directory $stage 'reforger/burnin/runs/'
        Invoke-BurnIn "start $runId 900" | Out-Null
    } else {
        $address = '127.0.0.1'
        $port = Get-FreeUdpPort 2101
        if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
        $serverExe = [IO.Path]::GetFullPath((Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'))
        $localArgs = @('-gproj', (Quote-Argument $project), '-addonsDir', (Quote-Argument "$ServerDirectory/addons,$($roots -join ','),$workshop"),
            '-addr', "${address}:$port", '-profile', (Quote-Argument (Join-Path $session 'server')),
            '-logsDir', (Quote-Argument (Join-Path $session 'server-logs'))) + $serverArgs
        $server = Start-Process -FilePath $serverExe -ArgumentList $localArgs -WorkingDirectory $ServerDirectory -PassThru -NoNewWindow
        $null = $server.Handle
    }
    Write-Output "Server starting on $where at ${address}:$port. Logs: $session"

    $lines = 0
    $listening = $false
    $deadline = (Get-Date).AddMinutes(4)
    while (!$listening -or $null -eq $delay) {
        if ((Get-Date) -gt $deadline) { throw 'The server did not report ready within 4 minutes.' }
        Start-Sleep -Seconds 2
        if ($ServerHost) {
            $status = Invoke-BurnIn "status $runId $lines"
            $values = Read-Values $status
            if ($values.lines) { $lines = [int]$values.lines }
            if ($values.listening) { $listening = $true }
            if ($values.alive -ne '1') { throw "The server on $ServerHost exited with code '$($values.exit)'." }
            $text = $status -join "`n"
        } else {
            if ($server.HasExited) { throw "The server exited with code $($server.ExitCode)." }
            $text = Read-Log $serverLog
            if ($text -match 'Starting RPL server, listening') { $listening = $true }
        }
        if ($text -match 'RV_VEHICLE_CORRECTIONS event=ready relay_delay_ms=(\d+)') { $delay = [int]$Matches[1] }
    }

    $relayPort = Get-FreeUdpPort 2301
    $relay = Start-Process -FilePath 'python' -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $session 'relay.txt') `
        -ArgumentList @('-I', (Quote-Argument (Join-Path $PSScriptRoot 'latency_relay.py')), $relayPort, $address, $port, $delay)
    $null = $relay.Handle
    Start-Sleep -Seconds 1
    if ($relay.HasExited) { throw "The relay exited with code $($relay.ExitCode)." }
    $clientArgs = @('-gproj', (Quote-Argument $project), '-addons', $guids,
        '-addonsDir', (Quote-Argument "$GameDirectory/addons,$($roots -join ','),$workshop"),
        '-client', "127.0.0.1:$relayPort", '-profile', (Quote-Argument (Join-Path $session 'client')),
        '-logsDir', (Quote-Argument (Join-Path $session 'client-logs')),
        '-noBackend', '-maxFPS', '60', '-logLevel', 'debug', '-noThrow', '-disableCrashReporter', '-forceUpdate', '-noSplash', '-noSound')
    $client = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -PassThru
    $null = $client.Handle
    Write-Output "Client joining through a $delay ms relay in each direction."

    $deadline = (Get-Date).AddMinutes(5)
    while ($true) {
        Start-Sleep -Seconds 2
        $clientText = Read-Log $clientLog
        if ($clientText -match 'RV_VEHICLE_CORRECTIONS event=complete result=(\w+)') { $result = $Matches[1]; $reason = 'client_verdict'; break }
        if ($clientText -match "Kick cause code: group=\d+ '(\w+)', reason=\d+ '(\w+)'") { $reason = "client_kicked_$($Matches[1])_$($Matches[2])"; break }
        if ($client.HasExited) { $reason = "client_exited_$($client.ExitCode)"; break }
        if ($ServerHost) {
            $status = Invoke-BurnIn "status $runId $lines"
            $values = Read-Values $status
            if ($values.lines) { $lines = [int]$values.lines }
            if ($values.alive -ne '1') { $reason = "server_exited_$($values.exit)"; break }
            $text = $status -join "`n"
        } else {
            if ($server.HasExited) { $reason = "server_exited_$($server.ExitCode)"; break }
            $text = Read-Log $serverLog
        }
        if ($text -match 'RV_VEHICLE_CORRECTIONS event=complete result=fail reason=(\w+)') { $reason = $Matches[1]; break }
        if ((Get-Date) -gt $deadline) { $reason = 'timeout'; break }
    }
} catch {
    $reason = $_.Exception.Message
} finally {
    Stop-OwnedProcess $client $session
    Stop-OwnedProcess $relay 'latency_relay.py'
    if ($client -and !$client.WaitForExit(15000)) { Write-Warning 'The client did not exit; its log may be incomplete.' }
    if ($ServerHost) {
        try { Invoke-BurnIn "stop $runId" | Out-Null } catch { Write-Warning "Stopping the server on $ServerHost failed: $($_.Exception.Message)" }
        try {
            Push-Location -LiteralPath $session
            try { Invoke-Limited $scp ($sshOptions + @('-r', '-q', "${ServerHost}:reforger/burnin/runs/$runId", 'server')) | Out-Null }
            finally { Pop-Location }
            if ($LASTEXITCODE -ne 0) { throw "scp exited with code $LASTEXITCODE" }
            Invoke-BurnIn "clean $runId" | Out-Null
        } catch { Write-Warning "Server files stay on $ServerHost in reforger/burnin/runs/$runId ($($_.Exception.Message))." }
        $serverLog = Get-ChildItem -LiteralPath (Join-Path $session 'server') -Recurse -Filter console.log -ErrorAction SilentlyContinue |
            Select-Object -First 1 -ExpandProperty FullName
    } else {
        Stop-OwnedProcess $server $session
        if ($server -and !$server.WaitForExit(15000)) { Write-Warning 'The server did not exit; its log may be incomplete.' }
    }
}

$summary = New-Object System.Collections.Generic.List[string]
foreach ($peer in @(@('server', $serverLog), @('client', $clientLog))) {
    $text = Read-Log $peer[1]
    $errors = @([regex]::Matches($text, 'SCRIPT\s+\((E|F)\)|ENGINE\s+\(F\)|Virtual Machine Exception')).Count
    foreach ($line in ($text -split '\r?\n')) {
        if ($line -match 'RV_VEHICLE_CORRECTIONS event=(?!ready)') { $summary.Add("[$($peer[0])] $($line.Trim())") }
    }
    $summary.Add("[$($peer[0])] script errors: $errors")
    if ($errors -and $result -eq 'pass') { $result = 'fail'; $reason = "$($peer[0])_script_errors" }
}
$summary.Add("RV_VEHICLE_CORRECTIONS run=$runId server=$where delay_ms=$delay result=$result reason=$reason logs=$session")
[IO.File]::WriteAllLines((Join-Path $session 'summary.txt'), $summary)
$summary | Write-Output
if ($result -eq 'pass') { exit 0 }
exit 1
