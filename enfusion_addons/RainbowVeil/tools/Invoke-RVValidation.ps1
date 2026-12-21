<#
.SYNOPSIS
Runs RainbowVeil's unattended pass/fail test worlds and prints one verdict line
per run.

.DESCRIPTION
Every world launches under RainbowVeilTestContent.gproj with a
fresh profile directory under the system temporary folder. A world runs on the
executable its fixture needs: the game client when the fixture needs a player
controller, rendering or particles, the dedicated server when it needs only
the authority. RV_CurtainSmokeIntegrationValidation keeps a headless server
running while a connected client checks the graphical scope. Other worlds run
sequentially. Each run stops only its own processes.

The runner reads console.log in 2 s slices and ends a run as soon as its
verdict lines, a failure line, or the process exit decide it. A run passes
only when every verdict line listed for it in the world table is present. A
run without its verdict lines is no_output, never pass: a silent load failure
looks like a clean exit.

Only the fixture's failure markers affect its verdict. Other engine, script
and resource diagnostics remain in console.log for review.

Each run prints one line on standard output:
RV_VALIDATION world=<name> exe=<exe> result=pass|fail|no_output reason=<r> log=<path>
The script exits 1 when any run did not pass. Profiles and logs stay in the
temporary folder; they are run outcomes and are never committed.

Starting Workbench kills every running ArmaReforgerServerDiag.exe by process
name, including this runner's server. That run ends as no_output with a
process_exited_code reason. Do not start Workbench while server worlds run.

The dedicated server listens on UDP 2001 unless a -config file moves it;
-bindPort is ignored on the command line. Server runs also pass -addr
127.0.0.1:22017, as the physics runner this script replaces did. Another
session's server may hold either port, so a server run refuses to start while
UDP 2001 or 22017 is in use and names the owning PID. It never stops that
process.

.PARAMETER World
World names to run, as an array or one comma-separated string. Without it the
seven regular worlds run in table order. Name RV_CurtainSmokeIntegrationValidation
to run the dedicated server and connected client integration fixture.

.PARAMETER Seat
driver or passenger. Seats the possessed rifleman in the free S105 in
RV_StraightWallPhysicsExperiment.

.PARAMETER WreckLifecycle
Adds the wreck rebuild and deletion lifecycle to
RV_StraightWallPhysicsExperiment.

.PARAMETER Quick
Uses the short warm-up and sample windows in
RV_StraightWallTerrainValidation.

.PARAMETER ClientExecutable
Diagnostic game client. Its sibling addons directory supplies the retail data.

.PARAMETER ServerExecutable
Diagnostic dedicated server. Its sibling addons directory supplies the retail
data.

.PARAMETER WorkshopAddonsDir
Workshop download directory. RainbowVeil depends on the TornadoAndEarthquake
workshop mod.
#>
[CmdletBinding()]
param(
    [string[]]$World = @(),
    [ValidateSet('driver', 'passenger')][string]$Seat,
    [switch]$WreckLifecycle,
    [switch]$Quick,
    [string]$ClientExecutable,
    [string]$ServerExecutable,
    [string]$WorkshopAddonsDir = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\ArmaReforger\addons')
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$gameProject = Join-Path (Split-Path -Parent $PSScriptRoot) 'TestContent\RainbowVeilTestContent.gproj'
$graphicsSettings = Join-Path $PSScriptRoot 'RVStraightWallBenchmark.conf'
$serverPorts = @(2001, 22017)

$physicsArguments = @()
if ($Seat) { $physicsArguments += @('-rvPhysicsSeat', $Seat) }
if ($WreckLifecycle) { $physicsArguments += '-rvPhysicsWreckLifecycle' }
$terrainArguments = @()
if ($Quick) { $terrainArguments += '-rvTravelQuick' }

# VerdictLines: regexes that must all match for a pass.
# FailureLines: the fixture's own failure markers.
# ReportLines: lines echoed under the verdict for the reader.
$worldRuns = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'validation_worlds.json') -Raw | ConvertFrom-Json

function Quote-Argument([string]$Value) {
    $Value = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $Value = [regex]::Replace($Value, '(\\+)$', '$1$1')
    return '"' + $Value + '"'
}

# The engine keeps console.log open for writing; a plain read throws a sharing
# violation. A log that cannot be read this slice counts as empty.
function Read-SharedText([string]$Path) {
    try {
        $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
        try {
            $reader = New-Object IO.StreamReader($stream)
            return $reader.ReadToEnd()
        } finally {
            $stream.Dispose()
        }
    } catch [IO.IOException] {
        return ''
    }
}

# Returns Result fail with every offending line, pass when every verdict line
# is present, or pending with the verdict lines still missing.
function Get-RunVerdict($Run, [string]$ConsoleText) {
    $lines = $ConsoleText -split '\r?\n'
    $failureReason = ''
    $failureLines = New-Object System.Collections.Generic.List[string]
    foreach ($line in $lines) {
        $lineReason = ''
        if ($Run.FailureLines -and $line -match $Run.FailureLines) {
            $lineReason = 'failure_marker'
        }
        if ($lineReason) {
            if (-not $failureReason) { $failureReason = $lineReason }
            $failureLines.Add($line.Trim())
        }
    }
    if ($failureReason) {
        return @{ Result = 'fail'; Reason = $failureReason; Lines = $failureLines }
    }
    $missing = @($Run.VerdictLines | Where-Object { -not ($lines -match $_) })
    if ($missing.Count -gt 0) {
        return @{ Result = 'pending'; Reason = ''; Missing = $missing }
    }
    return @{ Result = 'pass'; Reason = 'verdict' }
}

$knownWorlds = @($worldRuns | ForEach-Object { $_.Name } | Select-Object -Unique)
$requestedWorlds = @()
foreach ($entry in $World) {
    $requestedWorlds += @($entry -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}
foreach ($name in $requestedWorlds) {
    if ($knownWorlds -notcontains $name) {
        throw ("Unknown world '{0}'. Known worlds: {1}." -f $name, ($knownWorlds -join ', '))
    }
}
$selectedRuns = @($worldRuns | Where-Object {
    if ($requestedWorlds.Count) { $requestedWorlds -contains $_.Name } else { -not $_.ConnectedClient }
})

$localAddons = @((Get-ChildItem -Path (Join-Path $PSScriptRoot '../../*/addon/*.gproj')).Directory.Parent.FullName)
if (-not (Test-Path -LiteralPath $WorkshopAddonsDir -PathType Container)) {
    throw "Workshop addons directory not found: $WorkshopAddonsDir"
}
$WorkshopAddonsDir = (Resolve-Path -LiteralPath $WorkshopAddonsDir).Path
$clientAddonRoots = @()
if (@($selectedRuns | Where-Object { -not $_.OnServer -or $_.ConnectedClient }).Count -gt 0) {
    if (!$ClientExecutable) { $ClientExecutable = (Get-ReforgerInstallation game).path }
    $ClientExecutable = (Resolve-Path -LiteralPath $ClientExecutable).Path
    $clientRetailAddons = (Resolve-Path -LiteralPath (Join-Path (Split-Path -Parent $ClientExecutable) 'addons')).Path
    $clientAddonRoots = $localAddons + @($clientRetailAddons, $WorkshopAddonsDir)
}
$serverAddonRoots = @()
if (@($selectedRuns | Where-Object { $_.OnServer }).Count -gt 0) {
    if (!$ServerExecutable) { $ServerExecutable = (Get-ReforgerInstallation server).path }
    $ServerExecutable = (Resolve-Path -LiteralPath $ServerExecutable).Path
    $serverRetailAddons = (Resolve-Path -LiteralPath (Join-Path (Split-Path -Parent $ServerExecutable) 'addons')).Path
    $serverAddonRoots = $localAddons + @($serverRetailAddons, $WorkshopAddonsDir)
}

$sessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('rv-validation-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
if (Test-Path -LiteralPath $sessionDirectory) { throw "Profile directory already exists: $sessionDirectory" }
New-Item -ItemType Directory -Path $sessionDirectory | Out-Null
Write-Host "RainbowVeil validation profiles: $sessionDirectory"

$allPassed = $true
foreach ($run in $selectedRuns) {
    $side = 'client'
    $executable = $ClientExecutable
    $addonRoots = $clientAddonRoots
    if ($run.OnServer) {
        $side = 'server'
        $executable = $ServerExecutable
        $addonRoots = $serverAddonRoots
    }
    $executableName = [IO.Path]::GetFileName($executable)

    if ($run.OnServer) {
        $portInUse = ''
        foreach ($port in $serverPorts) {
            $endpoint = Get-NetUDPEndpoint -LocalPort $port -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($endpoint) {
                $portInUse = 'udp_{0}_in_use_pid_{1}' -f $port, $endpoint.OwningProcess
                break
            }
        }
        if ($portInUse) {
            Write-Output ('RV_VALIDATION world={0} exe={1} result=fail reason={2} log=none' -f $run.Name, $executableName, $portInUse)
            $allPassed = $false
            continue
        }
    }

    $profileDirectory = Join-Path $sessionDirectory ($run.Name + '-' + $side)
    New-Item -ItemType Directory -Path $profileDirectory | Out-Null
    $worldResource = '$RainbowVeilTestContent:Worlds/Testing/' + $run.Name + '/' + $run.Name + '.ent'
    $arguments = @('-gproj', (Quote-Argument $gameProject),
        '-addonsDir', (Quote-Argument ($addonRoots -join ',')), '-profile', (Quote-Argument $profileDirectory),
        '-noBackend', '-noThrow', '-logLevel', 'debug', '-disableCrashReporter', '-maxFPS', '120')
    if ($run.OnServer) {
        $serverAddress = if ($run.ConnectedClient) { '127.0.0.1:2001' } else { '127.0.0.1:22017' }
        $arguments += @('-server', (Quote-Argument $worldResource), '-addr', $serverAddress)
    } else {
        $clientSettings = Join-Path $profileDirectory 'graphics.conf'
        Copy-Item -LiteralPath $graphicsSettings -Destination $clientSettings
        $arguments += @('-world', (Quote-Argument $worldResource), '-cfg', (Quote-Argument $clientSettings), '-forceUpdate', '-noFocus', '-noSound')
    }
    if ($run.Name -eq 'RV_StraightWallPhysicsExperiment') { $arguments += $physicsArguments }
    if ($run.Name -eq 'RV_StraightWallTerrainValidation') { $arguments += $terrainArguments }

    $windowStyle = if ($run.OnServer) { 'Hidden' } else { 'Normal' }
    $process = Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory (Split-Path -Parent $executable) -WindowStyle $windowStyle -PassThru
    # Holding the handle keeps ExitCode readable after the process exits.
    $null = $process.Handle
    Write-Host ('{0} on {1}: PID {2}' -f $run.Name, $executableName, $process.Id)

    $peers = New-Object System.Collections.Generic.List[object]
    $peers.Add(@{ Name = $side; Process = $process; Profile = $profileDirectory; Run = $run; Log = ''; Text = ''; Verdict = $null })
    $expectedPeers = if ($run.ConnectedClient) { 2 } else { 1 }
    $deadline = [DateTime]::UtcNow.AddSeconds($run.DeadlineSeconds)
    try {
        while ($true) {
            foreach ($peer in $peers) {
                if (-not $peer.Log) {
                    $found = Get-ChildItem -LiteralPath $peer.Profile -Filter 'console.log' -Recurse -ErrorAction SilentlyContinue |
                        Sort-Object LastWriteTime -Descending | Select-Object -First 1
                    if ($found) { $peer.Log = $found.FullName }
                }
                if ($peer.Log) { $peer.Text = Read-SharedText $peer.Log }
                $peer.Verdict = Get-RunVerdict $peer.Run $peer.Text
                if ($peer.Process.HasExited -and ($run.ConnectedClient -or $peer.Verdict.Result -eq 'pending')) {
                    $peer.Verdict = @{ Result = 'no_output'; Reason = 'process_exited_code_' + $peer.Process.ExitCode }
                }
            }
            if (@($peers | Where-Object { $_.Verdict.Result -in @('fail', 'no_output') }).Count) { break }
            if ($peers.Count -eq $expectedPeers -and @($peers | Where-Object { $_.Verdict.Result -ne 'pass' }).Count -eq 0) { break }
            if ($run.ConnectedClient -and $peers.Count -eq 1 -and $peers[0].Verdict.Result -eq 'pass') {
                $observerProfile = Join-Path $sessionDirectory ($run.Name + '-client')
                New-Item -ItemType Directory -Path $observerProfile | Out-Null
                $clientSettings = Join-Path $observerProfile 'graphics.conf'
                Copy-Item -LiteralPath $graphicsSettings -Destination $clientSettings
                $observerArguments = @('-gproj', (Quote-Argument $gameProject),
                    '-addonsDir', (Quote-Argument ($clientAddonRoots -join ',')),
                    '-profile', (Quote-Argument $observerProfile), '-client', '127.0.0.1:2001',
                    '-cfg', (Quote-Argument $clientSettings), '-noBackend', '-noThrow',
                    '-logLevel', 'debug', '-disableCrashReporter', '-maxFPS', '120', '-forceUpdate', '-noFocus', '-noSound')
                $observer = Start-Process -FilePath $ClientExecutable -ArgumentList $observerArguments -WorkingDirectory (Split-Path -Parent $ClientExecutable) -WindowStyle Normal -PassThru
                $peers.Add(@{ Name = 'client'; Process = $observer; Profile = $observerProfile; Run = $run.ConnectedClient; Log = ''; Text = ''; Verdict = @{ Result = 'pending'; Reason = 'waiting_for_client' } })
                $null = $observer.Handle
                Write-Host ('{0} connected client: PID {1}' -f $run.Name, $observer.Id)
            }
            if ([DateTime]::UtcNow -ge $deadline) {
                foreach ($peer in $peers) {
                    if ($peer.Verdict.Result -eq 'pending') {
                        $peer.Verdict.Result = 'no_output'
                        $peer.Verdict.Reason = 'timeout'
                    }
                }
                break
            }
            Start-Sleep -Seconds 2
        }
    } finally {
        foreach ($peer in $peers) {
            if (-not $peer.Process.HasExited) {
                try { $peer.Process.Kill() } catch { if (-not $peer.Process.HasExited) { throw } }
                for ($wait = 0; $wait -lt 5; $wait++) {
                    if ($peer.Process.WaitForExit(2000)) { break }
                }
            }
            $peer.Process.Dispose()
        }
    }

    foreach ($peer in $peers) {
        if ($peer.Verdict.Result -eq 'fail') {
            $peer.Verdict.Lines | Select-Object -First 20 | ForEach-Object { Write-Host ('  [' + $peer.Name + '] ' + $_) }
        }
        if ($peer.Verdict.Result -eq 'no_output') {
            $peer.Verdict.Missing | ForEach-Object { Write-Host ('  [' + $peer.Name + '] missing ' + $_) }
        }
        $peer.Text -split '\r?\n' | Where-Object { $_ -match $peer.Run.ReportLines } | ForEach-Object { Write-Host ('  [' + $peer.Name + '] ' + $_.Trim()) }
        if ($run.ConnectedClient) {
            Write-Output ('RV_VALIDATION_PEER world={0} peer={1} result={2} reason={3} log={4}' -f $run.Name, $peer.Name, $peer.Verdict.Result, $peer.Verdict.Reason, $peer.Profile)
        }
    }
    $failedPeers = @($peers | Where-Object { $_.Verdict.Result -ne 'pass' })
    $result = 'pass'; $reason = 'verdict'
    if (-not $run.ConnectedClient) {
        $result = $peers[0].Verdict.Result
        $reason = $peers[0].Verdict.Reason
    }
    if ($failedPeers.Count -or $peers.Count -ne $expectedPeers) {
        if ($run.ConnectedClient) { $result = 'fail' }
        $reason = ($failedPeers | ForEach-Object { $_.Name + ':' + $_.Verdict.Reason }) -join ','
        if ($peers.Count -ne $expectedPeers) { $reason += ',client_not_started' }
        $allPassed = $false
    }
    Write-Output ('RV_VALIDATION world={0} exe={1} result={2} reason={3} log={4}' -f $run.Name, $executableName, $result, $reason, $profileDirectory)
}

if ($allPassed) { exit 0 }
exit 1
