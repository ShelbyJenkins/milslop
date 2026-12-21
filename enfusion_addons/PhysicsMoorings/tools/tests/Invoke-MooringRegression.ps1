[CmdletBinding()]
param(
    [hashtable]$Case,
    [string]$SessionDirectory,
    [ValidateRange(120, 7200)][int]$TimeoutSeconds = 420,
    [string]$ServerDirectory,
    [string]$LauncherPath,
    [string]$ClientExecutable,
    [ValidateRange(15, 240)][int]$ClientMaxFps,
    [ValidateRange(0, 65535)][int]$ServerPort,
    [string]$WorkshopDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons'),
    # Runs the dedicated server on this SSH host with the burn-in's server script; the clients stay on this PC.
    [string]$ServerHost
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
$repo = Get-EnfusionWorkspaceRoot
$tools = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../../../enfusion_tools'))
if (!$LauncherPath -and !$ClientExecutable -and (Get-Command cargo -ErrorAction Ignore)) {
    # rustup takes the workspace's pinned toolchain from the working directory, not from the manifest path.
    Push-Location $tools
    try { & cargo build --quiet --locked -p enfusion-logistics --features cli --bin reforger-launcher }
    finally { Pop-Location }
    if ($LASTEXITCODE) { throw 'Building reforger-launcher failed.' }
    $LauncherPath = Join-Path $tools 'target/debug/reforger-launcher.exe'
}
if (!$LauncherPath -and !$ClientExecutable) {
    $ClientExecutable = Join-Path (Split-Path -Parent $ServerDirectory) 'Arma Reforger/ArmaReforgerSteamDiag.exe'
}
if (!$Case) {
    $project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../addon'))
    $Case = @{
        Name = 'PM'
        Project = "$project/PhysicsMoorings.gproj"
        World = '$PhysicsMoorings:ReviewTests/PM_Regression.ent'
        Addons = 'DFEBE2D19F584025,69156B5B321244C9'
        Target = $project
        Source = @("$PSScriptRoot/PM_ReviewProbe.c.fixture", "$PSScriptRoot/Common")
        Fixtures = "$PSScriptRoot/Fixtures/PM"
        LogMarkers = 'PM_REVIEW'
        ServerPass = 'PM_REVIEW complete result=PASS client=0 dedicated=1'
        ClientPass = 'PM_REVIEW complete result=PASS client=1 dedicated=0'
        LateJoin = 'PM_REVIEW late_join_window'
    }
}
$Suite = $Case.Name
$case.Project = [IO.Path]::GetFullPath($case.Project)
$case.Target = [IO.Path]::GetFullPath($case.Target)
$repoPrefix = $repo + [IO.Path]::DirectorySeparatorChar
foreach ($path in @($case.Project, $case.Target)) {
    if (!$path.StartsWith($repoPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Regression project and staging target must be inside the checkout: $path"
    }
}
if ($case.TimeoutSeconds -and !$PSBoundParameters.ContainsKey('TimeoutSeconds')) {
    $TimeoutSeconds = $case.TimeoutSeconds
}
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$repoRoots = @(Get-RepositoryAddonSearchRoots $repo)
foreach ($path in @($case.Project) + @($case.Source | Where-Object { $_ }) + @($serverExe | Where-Object { !$ServerHost }) + @($WorkshopDirectory) + @($LauncherPath, $ClientExecutable | Where-Object { $_ })) {
    if (!(Test-Path -LiteralPath $path)) { throw "Required path missing: $path" }
}
if ($ServerHost) {
    $burnInTools = Join-Path $PSScriptRoot '../../../MilSlopEveron/TestContent/tools'
    . (Join-Path $burnInTools 'BurnIn-World.ps1')
    . (Join-Path $burnInTools 'BurnIn-Addons.ps1')
    $ssh = Join-Path $env:SystemRoot 'System32\OpenSSH\ssh.exe'
    $scp = Join-Path $env:SystemRoot 'System32\OpenSSH\scp.exe'
    $sshOptions = @('-o', 'BatchMode=yes', '-o', 'ConnectTimeout=15')
    $runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0, 6)
    $remoteRun = "reforger/burnin/runs/$runId"
    $remoteScript = "$remoteRun/bin/burnin-server.sh"
    $remoteSent = $false
    $remoteLines = 0
    $remoteStatus = @{}
}
elseif (!$ServerPort) {
    $ServerPort = 2001
    while (@(Get-NetUDPEndpoint -LocalPort $ServerPort -ErrorAction SilentlyContinue).Count) {
        if ($ServerPort -eq 65535) { throw 'No free local test port found.' }
        $ServerPort++
    }
}
elseif (@(Get-NetUDPEndpoint -LocalPort $ServerPort -ErrorAction SilentlyContinue).Count) {
    throw "UDP $ServerPort is occupied. The runner will not stop an existing session."
}
$serverAddress = "127.0.0.1:$serverPort"
if (!$SessionDirectory) {
    $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('mooring-' + $Suite + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}
$SessionDirectory = [IO.Path]::GetFullPath($SessionDirectory)
if ($SessionDirectory.TrimEnd('\') -eq $repo -or $SessionDirectory.StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Keep regression profiles and logs outside the checkout.'
}
if (Test-Path -LiteralPath $SessionDirectory) { throw "Use a new session directory: $SessionDirectory" }
if ($ServerHost -or !$case.Addons) {
    $extraGuids = @(if ($case.ExtraDependency) { $case.ExtraDependency })
    $graph = Get-EnfusionProjectGraph $case.Project $repoRoots $extraGuids
    if (!$case.Addons) { $case.Addons = $graph.LoadedGuids -join ',' }
}
[void](New-Item -ItemType Directory -Path $SessionDirectory)
$injection = Join-Path $case.Target 'Scripts/Game/__MooringRegression'
if (Test-Path -LiteralPath $injection) { throw "Test injection already exists: $injection" }
$serverProfile = Join-Path $SessionDirectory 'server'
$clientProfile = Join-Path $SessionDirectory 'client'
$lateProfile = Join-Path $SessionDirectory 'late-client'
$serverLog = Join-Path $serverProfile 'logs/run/console.log'
$clientLog = Join-Path $clientProfile 'logs/run/console.log'
$lateLog = Join-Path $lateProfile 'logs/run/console.log'
$localRoots = $repoRoots + @($WorkshopDirectory)
function Read-Log([string]$Path) {
    if (!(Test-Path -LiteralPath $Path)) { return '' }
    $stream = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Start-Server([string]$Profile) {
    [void](New-Item -ItemType Directory -Path $Profile)
    $roots = @("$ServerDirectory/addons") + $localRoots
    $engineArgs = @('-addons', $case.Addons, '-addonsDir', (Quote-Argument ($roots -join ',')),
        '-profile', (Quote-Argument $Profile), '-logsDir', 'run', '-noThrow', '-disableCrashReporter',
        '-maxFPS', '120', '-gproj', (Quote-Argument $case.Project), '-server', $case.World,
        '-addr', $serverAddress, '-noBackend', '-noPause', '-noSound')
    return Start-Process -FilePath $serverExe -ArgumentList $engineArgs -WorkingDirectory $repo -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $Profile 'stdout.log') -RedirectStandardError (Join-Path $Profile 'stderr.log')
}
# The server runs from its own run directory, so the burn-in's shared add-on cache stays untouched.
function Start-RemoteServer {
    $upload = Join-Path $SessionDirectory "upload/$runId"
    $utf8 = New-Object Text.UTF8Encoding($false)
    [void](New-Item -ItemType Directory -Path (Join-Path $upload 'bin'), (Join-Path $upload 'server'))
    # A checkout with CRLF endings must not reach bash.
    [IO.File]::WriteAllText((Join-Path $upload 'bin/burnin-server.sh'),
        ([IO.File]::ReadAllText((Join-Path $burnInTools 'burnin-server.sh')) -replace "`r`n", "`n"), $utf8)
    [void](Invoke-Server 'mkdir -p reforger/burnin/runs')
    $script:remoteSent = $true
    Send-Directory $upload 'reforger/burnin/runs/'
    $check = Read-Values (Invoke-BurnIn 'check')
    if ($check.busy -eq '1') { throw "A burn-in server is already running on $ServerHost." }
    $manifest = Join-Path $ServerDirectory '../../appmanifest_1874900.acf'
    $build = ''
    if (Test-Path -LiteralPath $manifest) { $build = [regex]::Match([IO.File]::ReadAllText($manifest), '"buildid"\s+"(\d+)"').Groups[1].Value }
    if ($check.build -ne $build) {
        if ($check.servers -ne '0') { throw "$ServerHost's server build $($check.build) differs from this PC's '$build', and another server is running from that installation." }
        Write-Output "Updating the dedicated server on $ServerHost (build $($check.build); this PC has '$build')."
        & $ssh @sshOptions $ServerHost "bash $remoteScript update"
        if ($LASTEXITCODE) { throw "Updating the server on $ServerHost failed." }
        $check = Read-Values (Invoke-BurnIn 'check')
    }
    if (!$check.address -or !$check.port) { throw "$ServerHost reported no address or free port." }
    $addons = Get-BurnInAddons $graph $repoPrefix $WorkshopDirectory
    foreach ($name in $addons.Keys) {
        $prefix = $addons[$name].TrimEnd('\') + '\'
        foreach ($file in Get-EnfusionProjectFiles $addons[$name]) {
            $destination = Join-Path $upload "addons/$name/$($file.FullName.Substring($prefix.Length))"
            [void][IO.Directory]::CreateDirectory((Split-Path -Parent $destination))
            Copy-Item -LiteralPath $file.FullName -Destination $destination
        }
    }
    $projectName = @($addons.Keys | Where-Object { $addons[$_] -eq (Split-Path -Parent $case.Project) })[0]
    $script:serverAddress = "$($check.address):$($check.port)"
    $serverArgs = @('-addons', $case.Addons, '-addonsDir', '@SERVER@/addons,@RUN@/addons', '-profile', '@RUN@/server', '-logsDir', 'run',
        '-noThrow', '-disableCrashReporter', '-maxFPS', '120', '-gproj', "@RUN@/addons/$projectName/$(Split-Path -Leaf $case.Project)",
        '-server', $case.World, '-addr', $serverAddress, '-noBackend', '-noPause', '-noSound')
    [IO.File]::WriteAllText((Join-Path $upload 'server-args.txt'), ($serverArgs -join "`n") + "`n", $utf8)
    Send-Directory $upload 'reforger/burnin/runs/'
    [void](Invoke-BurnIn "start $runId $($TimeoutSeconds + 300)")
    [void](New-Item -ItemType Directory -Path (Split-Path -Parent $serverLog) -Force)
}
# Mirrors the remote console.log into the server profile here, so the checks below read one file either way.
function Sync-RemoteServer {
    $script:remoteStatus = Read-Values (Invoke-BurnIn "status $runId $remoteLines")
    $output = @(Invoke-BurnIn "log $runId $remoteLines")
    if ($output.Count -gt 1) { [IO.File]::AppendAllLines($serverLog, [string[]]$output[0..($output.Count - 2)]) }
    $script:remoteLines = [int]($output[-1] -replace '^lines=', '')
}
function Stop-RemoteServer {
    if (!$remoteSent) { return }
    try { [void](Invoke-BurnIn "stop $runId") }
    finally {
        Push-Location -LiteralPath $SessionDirectory
        try { & $scp @sshOptions -r -q "${ServerHost}:$remoteRun" . }
        finally { Pop-Location }
    }
    if ($LASTEXITCODE) { throw "Server files stay on $ServerHost in $remoteRun." }
    [void](Invoke-BurnIn "clean $runId")
}
function Find-OwnedClients($Launcher, [string]$Profile, [int]$ClientId = 0) {
    foreach ($child in Get-CimInstance Win32_Process -Filter "ParentProcessId=$($Launcher.Id)") {
        if (($ClientId -and $child.ProcessId -ne $ClientId) -or $child.Name -ne 'ArmaReforgerSteamDiag.exe') { continue }
        $profileMatch = [regex]::Match($child.CommandLine, '(?i)(?:^|\s)-profile\s+(?:"([^"]+)"|(\S+))(?=\s|$)')
        $argument = $profileMatch.Groups[1].Value + $profileMatch.Groups[2].Value
        if (!$profileMatch.Success -or ![string]::Equals($argument, $Profile, [StringComparison]::OrdinalIgnoreCase)) { continue }
        $process = Get-Process -Id $child.ProcessId -ErrorAction SilentlyContinue
        if (!$process -or !$child.CreationDate -or $process.ProcessName -ne 'ArmaReforgerSteamDiag' -or $process.StartTime -lt $Launcher.StartTime) { continue }
        if ([Math]::Abs(($process.StartTime.ToUniversalTime() - $child.CreationDate.ToUniversalTime()).TotalSeconds) -gt 1) { continue }
        if (!@($ownedClients | Where-Object { $_.Id -eq $process.Id -and $_.StartTime -eq $process.StartTime }).Count) { $ownedClients.Add($process) }
        $process
    }
}
function Start-Client([string]$Profile) {
    $fps = if ($case.ClientMaxFps) { $case.ClientMaxFps } else { 60 }
    if ($ClientMaxFps) { $fps = $ClientMaxFps }
    if ($case.UncappedVideoProfile) {
        $saveRoot = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/profile/.save'
        $accounts = @(Get-ChildItem -LiteralPath $saveRoot -Directory | Where-Object { $_.Name -match '^app\d+_user\d+$' })
        if (!$accounts.Count) { throw 'No game account profile found; suite requires a scratch video-settings profile.' }
        foreach ($account in $accounts) {
            $settings = Join-Path $Profile ('profile/.save/' + $account.Name + '/settings')
            [void](New-Item -ItemType Directory -Path $settings -Force)
            [IO.File]::WriteAllText((Join-Path $settings 'ReforgerEngineSettings.conf'), "EngineUserSettings {`n VideoUserSettings VideoUserSettings {`n  Vsync 0`n  MaxFps 0`n }`n}`n")
        }
    }
    if ($ClientExecutable) {
        if (!(Test-Path -LiteralPath $ClientExecutable -PathType Leaf)) { throw "Client executable missing: $ClientExecutable" }
        [void](New-Item -ItemType Directory -Path $Profile -Force)
        $roots = @((Join-Path (Split-Path -Parent $ClientExecutable) 'addons')) + $localRoots
        $engineArgs = @('-addons', $case.Addons, '-addonsDir', (Quote-Argument ($roots -join ',')),
            '-gproj', (Quote-Argument $case.Project), '-client', $serverAddress,
            '-profile', (Quote-Argument $Profile), '-logsDir', 'run', '-maxFPS', "$fps",
            '-noBackend', '-noThrow', '-disableCrashReporter', '-forceUpdate', '-noSplash', '-noSound', '-noFocus')
        $process = Start-Process -FilePath $ClientExecutable -ArgumentList $engineArgs -WorkingDirectory $repo -PassThru
        $ownedClients.Add($process)
        return @{ Process = $process; Log = Join-Path $Profile 'logs/run/console.log' }
    }
    $args = @('join', $serverAddress, '--gproj', $case.Project) + @($repoRoots | ForEach-Object { '--source'; $_ }) + @(
        '--profile', $Profile, '--max-fps', "$fps",
        '--no-focus', '--force-update', '--budget', '60', '--keep-running')
    $info = New-Object Diagnostics.ProcessStartInfo
    $info.FileName = $LauncherPath
    $info.Arguments = ($args | ForEach-Object { Quote-Argument $_ }) -join ' '
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $launcher = [Diagnostics.Process]::Start($info)
    $launchers.Add($launcher)
    $errors = $launcher.StandardError.ReadToEndAsync()
    $lineTask = $launcher.StandardOutput.ReadLineAsync()
    $json = New-Object Text.StringBuilder
    $limit = (Get-Date).AddSeconds(75)
    try {
        while ((Get-Date) -lt $limit) {
            if (!$lineTask.IsCompleted) { Start-Sleep -Milliseconds 100; continue }
            $line = $lineTask.Result
            if ($null -eq $line) { throw ('Client launcher failed: ' + $(if ($errors.IsCompleted) { $errors.Result } else { 'no complete error report' })) }
            [void]$json.AppendLine($line)
            if ($line -eq '}') {
                $report = $json.ToString() | ConvertFrom-Json
                $reportedClient = @(Find-OwnedClients $launcher $Profile $report.running_pid)
                [IO.File]::WriteAllText((Join-Path $SessionDirectory ((Split-Path -Leaf $Profile) + '-launch.json')), $json.ToString())
                if ($report.outcome -ne 'mission_loaded' -or !$report.running_pid -or $reportedClient.Count -ne 1) { throw 'Client launch, ownership or connection failed.' }
                return @{ Process = $reportedClient[0]; Log = $report.console_log }
            }
            $lineTask = $launcher.StandardOutput.ReadLineAsync()
        }
        throw 'Client launcher timed out.'
    }
    catch {
        $launchFailure = $_
        try { [void]@(Find-OwnedClients $launcher $Profile) } catch { Write-Warning "Client ownership discovery failed: $($_.Exception.Message)" }
        try { Stop-OwnedProcess $launcher } catch { Write-Warning "Client launcher stop failed: $($_.Exception.Message)" }
        try { [void]@(Find-OwnedClients $launcher $Profile) } catch { Write-Warning "Client ownership discovery failed: $($_.Exception.Message)" }
        throw $launchFailure
    }
}

$server = $null
$client = $null
$late = $null
$ownedClients = New-Object 'System.Collections.Generic.List[Diagnostics.Process]'
$launchers = New-Object 'System.Collections.Generic.List[Diagnostics.Process]'
$passed = $false
$seen = New-Object 'System.Collections.Generic.HashSet[string]'
$stagedFiles = New-Object 'System.Collections.Generic.List[string]'
$stagedDirs = New-Object 'System.Collections.Generic.List[string]'
$projectBytes = $null
$runFailure = $null
$pendingFailure = $null
$clientFinishDeadline = $null

function Stage-Fixtures([string]$Source) {
    $sourceRoot = [IO.Path]::GetFullPath($Source).TrimEnd('\') + '\'
    foreach ($file in Get-ChildItem -LiteralPath $Source -Recurse -File) {
        if ($file.Extension -ne '.fixture') { throw "Missing .fixture extension: $($file.FullName)" }
        $relative = [IO.Path]::ChangeExtension($file.FullName.Substring($sourceRoot.Length), [NullString]::Value)
        $destination = [IO.Path]::GetFullPath((Join-Path $case.Target $relative))
        if (!$destination.StartsWith([IO.Path]::GetFullPath($case.Target).TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
            throw 'Fixture destination escaped its add-on.'
        }
        if (Test-Path -LiteralPath $destination) { throw "Fixture already exists: $destination" }
        $parent = Split-Path -Parent $destination
        $missing = $parent
        while (!(Test-Path -LiteralPath $missing)) {
            if (!$stagedDirs.Contains($missing)) { $stagedDirs.Add($missing) }
            $missing = Split-Path -Parent $missing
        }
        [void](New-Item -ItemType Directory -Path $parent -Force)
        Copy-Item -LiteralPath $file.FullName -Destination $destination
        $stagedFiles.Add($destination)
    }
}
$logPrefix = '(?:' + $case.LogMarkers + ')[^\r\n]*'
$failure = $logPrefix + '(?:\bFAIL\b|event=aborted|event=failed|failures=[1-9]|failed=[1-9])'
[void](New-Item -ItemType Directory -Path $injection)
try {
    $sources = foreach ($source in @($case.Source | Where-Object { $_ })) {
        if (Test-Path -LiteralPath $source -PathType Container) {
            Get-ChildItem -LiteralPath $source -Filter '*.c.fixture' -File
        }
        else { Get-Item -LiteralPath $source }
    }
    foreach ($file in $sources) {
        $destination = Join-Path $injection $file.BaseName
        if (Test-Path -LiteralPath $destination) { throw "Duplicate test source: $destination" }
        Copy-Item -LiteralPath $file.FullName -Destination $destination
    }
    if ($case.ExtraDependency) {
        $projectBytes = [IO.File]::ReadAllBytes($case.Project)
        $projectText = [IO.File]::ReadAllText($case.Project)
        $projectText = $projectText -replace '(Dependencies\s*\{)', ('$1' + "`r`n  `"" + $case.ExtraDependency + '"')
        [IO.File]::WriteAllText($case.Project, $projectText, (New-Object Text.UTF8Encoding($false)))
    }
    if ($case.Fixtures) {
        foreach ($fixtures in @($case.Fixtures)) { Stage-Fixtures $fixtures }
        $workbench = & (Join-Path $PSScriptRoot '../../../tools/Open-EnfusionWorld.ps1') -ProjectPath $case.Project -AdditionalAddonsDir $WorkshopDirectory -Hidden -PassThru `
            -EngineArgs @('-wbsilent', '-wbModule=ScriptEditor', '-validate', '-gprojConfig', 'HEADLESS')
        if (!$workbench.WaitForExit(60000)) {
            Stop-OwnedProcess $workbench
            throw 'Workbench validation timed out.'
        }
        if ($workbench.ExitCode -ne 0) { throw "Workbench validation failed (code $($workbench.ExitCode))." }
    }
    if ($ServerHost) {
        Start-RemoteServer
        Write-Output "$Suite server=${ServerHost}:$remoteRun address=$serverAddress session=$SessionDirectory"
    }
    else {
        $server = Start-Server $serverProfile
        Write-Output "$Suite server=$($server.Id) address=$serverAddress session=$SessionDirectory"
    }
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        if ($ServerHost) { Sync-RemoteServer }
        $serverText = Read-Log $serverLog
        if (!$client -and $serverText -match 'Starting RPL server, listening') {
            $clientSession = Start-Client $clientProfile
            $client = $clientSession.Process
            $clientLog = $clientSession.Log
            Write-Output "$Suite client=$($client.Id)"
        }
        $clientText = Read-Log $clientLog
        # Local clients share one identity, and the server drops a second connected one.
        $clientLeft = $case.LateJoin -and $clientText -match $case.ClientPass
        if ($clientLeft -and !$late -and $serverText -match $case.LateJoin -and $serverText -match 'Player disconnected') {
            $lateSession = Start-Client $lateProfile
            $late = $lateSession.Process
            $lateLog = $lateSession.Log
            Write-Output "$Suite late-client=$($late.Id)"
        }
        $lateText = Read-Log $lateLog
        foreach ($line in [regex]::Matches($serverText + $clientText + $lateText, $logPrefix)) {
            if ($seen.Add($line.Value)) { Write-Output $line.Value }
        }
        foreach ($errorLine in [regex]::Matches($serverText + $clientText + $lateText, '(' + $failure + ')[^\r\n]*')) {
            if ($case.DeferServerFailure -and $errorLine.Value -like $case.DeferServerFailure -and $clientText -notmatch $case.ClientCompletion) {
                if (!$pendingFailure) {
                    $pendingFailure = $errorLine.Value
                    $clientFinishDeadline = (Get-Date).AddSeconds(15)
                }
                continue
            }
            throw $errorLine.Value
        }
        if ($pendingFailure -and ($clientText -match $case.ClientCompletion -or (Get-Date) -ge $clientFinishDeadline)) {
            throw $pendingFailure
        }
        if ((!$case.ServerPass -or $serverText -match $case.ServerPass) -and $clientText -match $case.ClientPass -and (!$case.Required -or $serverText -match $case.Required) -and (!$case.LateJoin -or $lateText -match $case.ClientPass)) {
            $passed = $true
            break
        }
        foreach ($process in @($server, $client, $late)) {
            if (!$process -or ($clientLeft -and $process -eq $client)) { continue }
            $process.Refresh()
            if ($process.HasExited) { throw "Engine PID $($process.Id) exited before completing the regression (code $($process.ExitCode))." }
        }
        if ($ServerHost -and $remoteStatus.alive -ne '1') { throw "The server on $ServerHost exited before completing the regression (code $($remoteStatus.exit))." }
        Start-Sleep -Seconds 2
    }
    if (!$passed) { throw "Regression did not complete in $TimeoutSeconds seconds." }
}
catch { $runFailure = $_; throw }
finally {
    $cleanupFailures = New-Object 'System.Collections.Generic.List[string]'
    function Invoke-Cleanup([string]$Label, [scriptblock]$Action) {
        try { & $Action } catch { $cleanupFailures.Add("${Label}: $($_.Exception.Message)") }
    }
    try {
        foreach ($ownedClient in $ownedClients) { Invoke-Cleanup "client $($ownedClient.Id) stop" { Stop-OwnedProcess $ownedClient $clientProfile } }
        foreach ($ownedClient in $ownedClients) { Invoke-Cleanup "late client $($ownedClient.Id) stop" { Stop-OwnedProcess $ownedClient $lateProfile } }
        Invoke-Cleanup 'server stop' { if ($ServerHost) { Stop-RemoteServer } else { Stop-OwnedProcess $server $serverProfile } }
        foreach ($launcher in $launchers) {
            Invoke-Cleanup "client launcher $($launcher.Id) stop" { Stop-OwnedProcess $launcher }
            Invoke-Cleanup 'client launcher disposal' { $launcher.Dispose() }
        }
        Invoke-Cleanup 'test injection' {
            $expected = [IO.Path]::GetFullPath((Join-Path $case.Target 'Scripts/Game/__MooringRegression'))
            if ($injection -ne $expected -or !$expected.StartsWith($repo + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
                throw 'Refusing to clean a test injection outside the repository.'
            }
            if (Test-Path -LiteralPath $injection) { Remove-Item -LiteralPath $injection -Recurse -Force }
        }
        foreach ($path in $stagedFiles) { Invoke-Cleanup "fixture $path" { if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force } } }
        foreach ($path in $stagedDirs | Sort-Object Length -Descending) {
            Invoke-Cleanup "directory $path" {
                if (Test-Path -LiteralPath $path -PathType Container) {
                    if (!(Get-ChildItem -LiteralPath $path -Force | Select-Object -First 1)) { Remove-Item -LiteralPath $path }
                }
            }
        }
    }
    finally { Invoke-Cleanup 'project restoration' { if ($projectBytes) { [IO.File]::WriteAllBytes($case.Project, $projectBytes) } } }
    if ($cleanupFailures.Count) { $passed = $false }
    Invoke-Cleanup 'summary' {
        [IO.File]::WriteAllLines((Join-Path $SessionDirectory 'summary.txt'), [string[]]@("suite=$Suite", "passed=$passed", "serverLog=$serverLog", "clientLog=$clientLog", "failure=$runFailure") + [string[]]$seen + [string[]]($cleanupFailures | ForEach-Object { "cleanupFailure=$_" }))
    }
    if ($cleanupFailures.Count) {
        $passed = $false
        foreach ($cleanupFailure in $cleanupFailures) { Write-Warning "Cleanup failed: $cleanupFailure" }
        if (!$runFailure) { throw 'Regression cleanup failed; inspect the cleanup warnings and session summary.' }
    }
}
Write-Output "$Suite result=PASS"
