<#
.SYNOPSIS
Burns in the MS_Everon rotation: a dedicated server on clyde, the game on this PC.

.DESCRIPTION
Plays every enabled matchup Rotations times with Bots bots beside this PC's
client. A temporary copy of MS_Everon seats Bots + 1 players and backfills
every vacant seat with a bot. The temporary world stays loaded
throughout the run unless ReloadScenario is set. QuickCheck uses the Workbench
MS_BurnInSettings prefab and gives each matchup one turn per shuffled cycle.

Copies burnin-server.sh and the changed add-ons of the TestContent closure to
clyde, updates clyde's server when its build differs from this PC's, starts the
server, joins it, and stops both once each matchup has completed Rotations
times. Use Stop-MS_BurnIn.cmd to end early. Logs and summary.txt stay in the session
directory under %LOCALAPPDATA%\Mil Slop\burn-in, with server-feed.log: clyde's
status lines stamped with this PC's clock, and processes.log: this PC's busy CPU
cores between polls, its busiest programs' cores with how many of their processes
used CPU, and the cores of processes that ended in between.
A client that drops or fails to connect is relaunched, up to MaxClientLaunches times.
#>
[CmdletBinding()]
param(
    [string]$ServerHost = 'clyde',
    [ValidateRange(1, 127)][int]$Bots = 31,
    [ValidateRange(1, 10)][int]$Rotations = 2,
    [switch]$QuickCheck,
    # Replaces this PC's view with a camera turning above each arena's centre; MS_BurnInSettings sets its turn time.
    [switch]$Visuals,
    [switch]$ReloadScenario,
    [switch]$ReloadRecovery,
    [string]$GameDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger',
    [string]$SessionDirectory,
    [switch]$Stop,
    [string]$RetrySession,
    # Plays only these MS_Everon layers' matchups, each enabled whatever its authored activation.
    [string[]]$OnlyLayers,
    [ValidateRange(1, 100)][int]$MaxClientLaunches = 10,
    # Ends the run at this local time, mid-match if need be.
    [datetime]$StopAt = [datetime]::MaxValue,
    # Builds the temporary world and checks the add-ons, then stops before contacting the server.
    [switch]$Preflight
)
$ErrorActionPreference = 'Stop'
if ($RetrySession) {
    $retry = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $RetrySession 'retry.json') | ConvertFrom-Json
    if (!$retry.Matchup) { throw 'The interrupted session does not identify a matchup.' }
    $ServerHost = $retry.ServerHost
    $GameDirectory = $retry.GameDirectory
    $Bots = $retry.Bots
    $QuickCheck = $retry.QuickCheck
    $Visuals = [bool]$retry.Visuals
    $Rotations = 1
}
$stopEventName = "Local\MilSlop.BurnIn.Stop.$($ServerHost.ToLowerInvariant())"
if ($Stop) {
    try { $signal = [Threading.EventWaitHandle]::OpenExisting($stopEventName) }
    catch [Threading.WaitHandleCannotBeOpenedException] { throw "No active burn-in for $ServerHost on this PC." }
    try { [void]$signal.Set() } finally { $signal.Dispose() }
    Write-Output "Stop requested for the burn-in on $ServerHost."
    return
}
if ($ReloadScenario -and $Rotations -lt 2) { throw 'Scenario reload validation needs at least two rotations.' }
if ($ReloadRecovery -and !$ReloadScenario) { throw 'ReloadRecovery requires ReloadScenario.' }
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')

. (Join-Path $PSScriptRoot 'BurnIn-World.ps1')
. (Join-Path $PSScriptRoot 'BurnIn-Performance.ps1')

function Get-DirectoryFingerprint([string]$Directory) {
    $prefix = $Directory.TrimEnd('\') + '\'
    [string[]]$entries = @(Get-EnfusionProjectFiles $Directory | ForEach-Object {
        '{0}|{1}|{2}' -f $_.FullName.Substring($prefix.Length), $_.Length, $_.LastWriteTimeUtc.Ticks })
    [Array]::Sort($entries, [StringComparer]::Ordinal)
    $hash = [Security.Cryptography.SHA1]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($entries -join "`n"))
    return -join ($hash | ForEach-Object { $_.ToString('x2') })
}

# Ends a call to the server host after two minutes, so a stuck connection cannot keep a run from ending; the
# slowest call, stop, waits up to 75 s for the server to exit. Sets LASTEXITCODE like a native call.
function Invoke-Limited([string]$Program, [string[]]$Arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new($Program, (@($Arguments | ForEach-Object { Quote-Argument $_ }) -join ' '))
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.WorkingDirectory = (Get-Location).ProviderPath
    $process = [Diagnostics.Process]::Start($start)
    try {
        $output = $process.StandardOutput.ReadToEndAsync()
        if (!$process.WaitForExit(120000)) {
            $process.Kill()
            throw "'$(Split-Path -Leaf $Program) $($Arguments -join ' ')' did not finish within two minutes."
        }
        $global:LASTEXITCODE = $process.ExitCode
        return @($output.Result -split '\r?\n' | Where-Object { $_ })
    } finally { $process.Dispose() }
}

function Invoke-Server([string]$Command) {
    $output = Invoke-Limited $ssh ($sshOptions + $ServerHost + $Command)
    if ($LASTEXITCODE -ne 0) { throw "${ServerHost}: '$Command' failed with exit code $LASTEXITCODE." }
    return @($output)
}

function Invoke-BurnIn([string]$Arguments) { return Invoke-Server "bash $remoteScript $Arguments" }

function Read-Values([object[]]$Lines) {
    $values = @{}
    foreach ($line in $Lines) { if ($line -match '^(\w+)=(.*)$') { $values[$Matches[1]] = $Matches[2] } }
    return $values
}

# scp would read a drive letter as a host name, so copy by relative name.
function Send-Directory([string]$Source, [string]$Destination) {
    Push-Location -LiteralPath (Split-Path -Parent $Source)
    try { & $scp @sshOptions -r -q (Split-Path -Leaf $Source) "${ServerHost}:$Destination" }
    finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { throw "Copying $Source to $ServerHost failed." }
}

function Write-Stamped([string]$Text) { Write-Output ('{0}  {1}' -f (Get-Date).ToString('HH:mm:ss'), $Text) }

$repository = Get-EnfusionWorkspaceRoot
if (!$Preflight) { & (Join-Path $repository 'milslop/enfusion_addons/MilSlopCore/tools/Prepare-ArenaSnapshotCache.ps1') -WorldPath (Join-Path $repository 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon.ent') -IfMissing }
$repositoryPrefix = $repository.TrimEnd('\') + '\'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../MilSlopTestContent.gproj'))
$clientExe = [IO.Path]::GetFullPath((Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'))
$ssh = Join-Path $env:SystemRoot 'System32\OpenSSH\ssh.exe'
$scp = Join-Path $env:SystemRoot 'System32\OpenSSH\scp.exe'
foreach ($path in @($project, $clientExe, $ssh, $scp)) { if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing: $path" } }
$sshOptions = @('-o', 'BatchMode=yes', '-o', 'ConnectTimeout=15')
$remoteScript = 'reforger/burnin/bin/burnin-server.sh'
$utf8 = New-Object Text.UTF8Encoding($false)
$capacity = $Bots + 1
$clientVersion = (Get-Item -LiteralPath $clientExe).VersionInfo.FileVersion
$quickSettings = @{}
if ($QuickCheck) {
    $settings = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '../Prefabs/Testing/MS_BurnInSettings.et'))
    foreach ($field in @('m_iWarmupSeconds', 'm_iTimeLimitSeconds', 'm_iMatchStartDelayAfterSpawnSeconds', 'm_iCompleteDurationMs', 'm_iFinishWaitSeconds', 'm_bFinishWithWall', 'm_iTransitionSeconds')) {
        $value = [regex]::Match($settings, '(?m)^\s*' + $field + '\s+(\d+)\s*$')
        if (!$value.Success) { throw "MS_BurnInSettings must author $field." }
        $quickSettings[$field] = $value.Groups[1].Value
    }
}

# The server mounts the same add-on directories as this client, flattened into one cache.
$workshop = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$roots = @(Get-RepositoryAddonSearchRoots $repository)
$graph = Get-EnfusionProjectGraph $project ($roots + @($workshop))
$addons = [ordered]@{}
$stale = @()
$incomplete = @()
foreach ($guid in $graph.LoadedGuids) {
    if (!$graph.RepositoryProjects.ContainsKey($guid)) { throw "Add-on $guid is in neither the repository nor $workshop." }
    $directory = Split-Path -Parent $graph.RepositoryProjects[$guid]
    $name = Split-Path -Leaf ($directory -replace '[\\/]addon$', '')
    if ($name -eq 'TestContent' -and $guid -ne $graph.ProjectGuid) { $name += "-$guid" }
    if ($addons.Contains($name)) { throw "Two add-ons share the directory name $name; the server cache keeps them side by side." }
    $addons[$name] = $directory
    if (!$directory.StartsWith($repositoryPrefix, [StringComparison]::OrdinalIgnoreCase)) { continue }
    $files = @(Get-EnfusionProjectFiles $directory)
    # An incomplete checkout would replace clyde's shared copy, which every later run mounts.
    $tracked = @(& git -C $directory -c core.quotePath=false ls-files -- .)
    if ($LASTEXITCODE -ne 0) { throw "Listing the tracked files of $name failed; no add-ons were uploaded." }
    $nested = @($tracked | Where-Object { $_ -match '/[^/]+\.gproj$' } | ForEach-Object { $_.Substring(0, $_.LastIndexOf('/') + 1) })
    $present = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($file in $files) { [void]$present.Add($file.FullName.Substring($directory.Length + 1).Replace('\', '/')) }
    $absent = @($tracked | Where-Object { $path = $_; !$present.Contains($path) -and $path -notmatch '(^|/)(\.git|\.claude|\.codex|\.codex-build|docs|tools)/' -and !@($nested | Where-Object { $path.StartsWith($_) }).Count })
    if ($absent.Count) { $incomplete += "$name lacks $($absent.Count), such as $($absent[0])" }
    $pointers = @($files | Where-Object {
        $_.Length -lt 1024 -and [IO.File]::ReadAllText($_.FullName).StartsWith('version https://git-lfs.github.com/spec/v1')
    })
    if ($pointers.Count) {
        $gitRoot = & git -C $directory rev-parse --show-toplevel
        if ($LASTEXITCODE -ne 0) { throw "Could not find the Git repository for $name." }
        $paths = @($pointers | ForEach-Object { $_.FullName.Substring($gitRoot.Length + 1).Replace('\', '/') })
        & git -C $gitRoot lfs checkout -- @paths
        if ($LASTEXITCODE -ne 0) { throw "Git LFS checkout failed for $name; no add-ons were uploaded." }
        foreach ($pointer in $pointers) {
            $pointer.Refresh()
            if ($pointer.Length -lt 1024 -and [IO.File]::ReadAllText($pointer.FullName).StartsWith('version https://git-lfs.github.com/spec/v1')) {
                throw "Git LFS content is missing from the local cache for $($pointer.FullName); no add-ons were uploaded."
            }
        }
    }
    # A dedicated server does not scan .meta files; resources missing from the cache break replication.
    $database = Join-Path $directory 'resourceDatabase.rdb'
    if (!(Test-Path -LiteralPath $database -PathType Leaf)) { $stale += "$name has no resourceDatabase.rdb"; continue }
    $missing = @(Get-MissingDatabaseResources $database $files)
    if ($missing.Count) { $stale += "$name lacks $($missing.Count), such as $($missing[0].FullName.Substring($directory.Length + 1))" }
}
if ($incomplete.Count) { throw "Tracked files are missing from this checkout; restore them before a burn-in. No add-ons were uploaded: $($incomplete -join '; ')." }
if ($stale.Count) { throw "Open MilSlopTestContent in Workbench so it refreshes the resource databases: $($stale -join '; ')." }

$runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0, 6)
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) "Mil Slop/burn-in/$runId" }
$session = [IO.Path]::GetFullPath($SessionDirectory)
if ($session.StartsWith($repositoryPrefix, [StringComparison]::OrdinalIgnoreCase)) { throw 'SessionDirectory must be outside the repository.' }
if (Test-Path -LiteralPath $session) { throw 'SessionDirectory must be new.' }
$stage = Join-Path $session "upload/$runId"
$clientProfile = Join-Path $session 'client'

# Both peers load the same temporary world from their own profile.
$sourceWorld = Join-Path $repository 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon.ent'
$sourceLayers = Join-Path $repository 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon_Layers'
$layers = [ordered]@{}
$enabled = 0
$selectedLayers = @()
$weights = @()
$root = $null
foreach ($file in Get-ChildItem -LiteralPath $sourceLayers -Filter '*.layer' -File -Recurse) {
    $text = [IO.File]::ReadAllText($file.FullName)
    if ($QuickCheck) {
        $teamMatchups = @(Get-InstanceBlocks $text 'AL_MatchupEntity')
        for ($index = $teamMatchups.Count - 1; $index -ge 0; $index--) {
            $teamMatchup = $teamMatchups[$index]
            $fields = @{ m_iMatchStartDelayAfterSpawnSeconds = $quickSettings.m_iMatchStartDelayAfterSpawnSeconds }
            $text = $text.Remove($teamMatchup.Start, $teamMatchup.Text.Length).Insert($teamMatchup.Start, (Set-BlockFields $teamMatchup.Text $fields))
        }
    }
    $matchups = @(Get-InstanceBlocks $text '[A-Za-z]+_\w*MatchupEntity')
    for ($index = $matchups.Count - 1; $index -ge 0; $index--) {
        $matchup = $matchups[$index]
        $activation = [regex]::Match($matchup.Text, 'm_eActivation\s+(ENABLED|1)\b')
        if (!$activation.Success -and !$RetrySession -and !$OnlyLayers) { continue }
        $selected = !$ReloadRecovery -or $file.BaseName -in @('SkauPoint', 'SaintPierre')
        if ($OnlyLayers) { $selected = $file.BaseName -in $OnlyLayers }
        if ($RetrySession) {
            $id = [regex]::Match($matchup.Text, 'm_sMatchupId\s+"([^"]+)"').Groups[1].Value
            $selected = $id -eq $retry.Matchup
        }
        if (!$selected) {
            if ($activation.Success) {
                $disabled = Set-BlockFields $matchup.Text @{ m_eActivation = 'DISABLED' }
                $text = $text.Remove($matchup.Start, $matchup.Text.Length).Insert($matchup.Start, $disabled)
            }
            continue
        }
        $enabled++
        $selectedLayers += "$($file.BaseName)"
        $configured = Set-MatchupPopulation $matchup.Text
        if ($ReloadRecovery -or $RetrySession -or $OnlyLayers) { $configured = Set-BlockFields $configured @{ m_eActivation = 'ENABLED' } }
        if ($QuickCheck) { $configured = Set-QuickMatchup $configured $matchup.Class $quickSettings }
        $weight = Get-BlockField $configured 'm_fWeight'
        $weights += $(if ($weight) { [double]$weight } else { 1 })
        $text = $text.Remove($matchup.Start, $matchup.Text.Length).Insert($matchup.Start, $configured)
    }
    $key = $file.FullName.Substring($sourceLayers.Length + 1)
    $layers[$key] = $text
    foreach ($block in (Get-InstanceBlocks $text '[A-Za-z]+_\w*WorldRootEntity')) {
        if ($root) { throw 'Multiple world roots in MS_Everon.' }
        $root = $block
        $rootLayer = $key
    }
}
if ($ReloadRecovery -and $enabled -ne 2) { throw 'Reload recovery requires the enabled SkauPoint and Saint-Pierre matchups.' }
if ($RetrySession -and $enabled -ne 1) { throw "Expected one matchup matching '$($retry.Matchup)' in the retry world. Found $enabled." }
$matchupCount = $enabled
if (!$matchupCount) { throw 'MS_Everon enables no matchups.' }
$missingLayers = @($OnlyLayers | Where-Object { $_ -and $_ -notin $selectedLayers })
if ($missingLayers.Count -and !$RetrySession) { throw "No matchup in OnlyLayers layer(s): $($missingLayers -join ', ')." }
if (!$root) { throw 'Missing world root in MS_Everon.' }
$plannedMatches = Get-RotationMatches $weights $Rotations
$fields = [ordered]@{ m_iMaximumPlayers = $capacity }
if (!$ReloadScenario) { $fields.m_iMatchesBetweenReloads = $plannedMatches + 1 }
elseif ($ReloadRecovery) { $fields.m_iMatchesBetweenReloads = $matchupCount }
if ($QuickCheck) {
    $fields.m_iWarmupSeconds = $quickSettings.m_iWarmupSeconds
    $fields.m_iCompleteDurationMs = $quickSettings.m_iCompleteDurationMs
}
$layers[$rootLayer] = $layers[$rootLayer].Remove($root.Start, $root.Text.Length).Insert($root.Start, (Set-BlockFields $root.Text $fields))
$worldGuid = [Guid]::NewGuid().ToString('N').Substring(0, 16).ToUpperInvariant()
$worldMeta = [regex]::Replace([IO.File]::ReadAllText("$sourceWorld.meta"), 'Name "\{[0-9A-Fa-f]{16}\}[^"]*"',
    ('Name "{' + $worldGuid + '}MSBurnIn/MS_EveronBurnIn.ent"'))
foreach ($profileDirectory in @((Join-Path $stage 'server'), $clientProfile)) {
    $worldDirectory = Join-Path $profileDirectory 'profile/MSBurnIn'
    New-Item -ItemType Directory -Force -Path $worldDirectory | Out-Null
    [IO.File]::WriteAllText((Join-Path $worldDirectory 'MS_EveronBurnIn.ent'), [IO.File]::ReadAllText($sourceWorld), $utf8)
    [IO.File]::WriteAllText((Join-Path $worldDirectory 'MS_EveronBurnIn.ent.meta'), $worldMeta, $utf8)
    foreach ($key in $layers.Keys) {
        $target = Join-Path $worldDirectory "MS_EveronBurnIn_Layers/$key"
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        [IO.File]::WriteAllText($target, $layers[$key], $utf8)
    }
}
$world = '$profile:MSBurnIn/MS_EveronBurnIn.ent'
$matchTarget = $Rotations * $matchupCount
Write-Output "Burn-in ${runId}: $matchupCount matchups x $Rotations, up to $plannedMatches matches, with $Bots bots on $ServerHost. Session: $session"
if ($QuickCheck) { Write-Output "Match check: one turn per matchup, $($quickSettings.m_iWarmupSeconds)s warm-up, $($quickSettings.m_iTimeLimitSeconds)s minimum rounds." }
Write-Output "Layers: $($selectedLayers -join ', ')"
if ($Preflight) { Write-Output 'Preflight only: nothing was sent to the server.'; return }

# A checkout with CRLF endings must not reach bash.
$binDirectory = Join-Path $session 'bin'
New-Item -ItemType Directory -Force -Path $binDirectory | Out-Null
[IO.File]::WriteAllText((Join-Path $binDirectory 'burnin-server.sh'),
    ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'burnin-server.sh')) -replace "`r`n", "`n"), $utf8)
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Join-MS_BurnIn.ps1'), (Join-Path $PSScriptRoot 'Join-MS_BurnIn.cmd') -Destination $binDirectory
Invoke-Server 'mkdir -p reforger/burnin' | Out-Null
Send-Directory $binDirectory 'reforger/burnin/'
$check = Read-Values (Invoke-BurnIn 'check')
if ($check.busy -eq '1') { throw "A burn-in server is already running on $ServerHost." }
$pcManifest = Join-Path $GameDirectory '../../appmanifest_1874900.acf'
$pcBuild = ''
if (Test-Path -LiteralPath $pcManifest) { $pcBuild = [regex]::Match([IO.File]::ReadAllText($pcManifest), '"buildid"\s+"(\d+)"').Groups[1].Value }
if ($check.build -ne $pcBuild) {
    if ($check.servers -ne '0') { throw "$ServerHost's server build $($check.build) differs from this PC's '$pcBuild', and another server is running from that installation." }
    Write-Output "Updating the dedicated server on $ServerHost (build $($check.build); this PC has '$pcBuild')."
    & $ssh @sshOptions $ServerHost "bash $remoteScript update"
    if ($LASTEXITCODE -ne 0) { throw "Updating the server on $ServerHost failed." }
    $check = Read-Values (Invoke-BurnIn 'check')
}
if ([int]$check.memory -lt 8192) { Write-Warning "$ServerHost has $($check.memory) MB of memory available." }
$freeMemory = [int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024)
if ($freeMemory -lt 8192) { Write-Warning "This PC has $freeMemory MB of free memory." }

$remoteFingerprints = @{}
foreach ($line in (Invoke-BurnIn 'fingerprints')) {
    $parts = "$line" -split ' ', 2
    if ($parts.Count -eq 2) { $remoteFingerprints[$parts[0]] = $parts[1] }
}
foreach ($name in $addons.Keys) {
    $fingerprint = Get-DirectoryFingerprint $addons[$name]
    if ($remoteFingerprints[$name] -eq $fingerprint) { continue }
    Write-Output "Copying $name to $ServerHost."
    Invoke-BurnIn "receive $name" | Out-Null
    $uploadDirectory = Join-Path $session "addons/$name"
    $sourcePrefix = $addons[$name].TrimEnd('\') + '\'
    foreach ($file in Get-EnfusionProjectFiles $addons[$name]) {
        $destination = Join-Path $uploadDirectory $file.FullName.Substring($sourcePrefix.Length)
        [IO.Directory]::CreateDirectory((Split-Path -Parent $destination)) | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $destination
    }
    Send-Directory $uploadDirectory 'reforger/burnin/addons/.incoming/'
    Invoke-BurnIn "commit $name $fingerprint" | Out-Null
}
Invoke-BurnIn ('prune ' + (@($addons.Keys) -join ' '))

$address = $check.address
$port = $check.port
if (!$address -or !$port) { throw "$ServerHost reported no address or free port." }
$guids = $graph.LoadedGuids -join ','
$serverArgs = @('-gproj', "@CACHE@/$(Split-Path -Leaf (Split-Path -Parent $project))/$(Split-Path -Leaf $project)",
    '-addons', $guids, '-addonsDir', '@SERVER@/addons,@CACHE@', '-server', $world, '-addr', "${address}:$port",
    '-profile', '@RUN@/server', '-logsDir', 'burnin', '-msBurnInPerf', '-noBackend', '-alSpawnBenchmark', '-alSpawnBenchmarkLocalIdentity', '-logLevel', 'debug', '-logStats', '10000',
    '-maxFPS', '60', '-noThrow', '-disableCrashReporter', '-noSound')
$serverArgs += '-msBurnInWaitForClient'
if ($QuickCheck -or $ReloadScenario -or $RetrySession) { $serverArgs += @('-msBurnInMatchLimit', "$matchTarget") }
if ($ReloadScenario) { $serverArgs += '-msValidateScenarioReload' }
if ($ReloadRecovery) { $serverArgs += '-msValidateScenarioReloadRecovery' }
[IO.File]::WriteAllText((Join-Path $stage 'server-args.txt'), ($serverArgs -join "`n") + "`n", $utf8)
$clientArgs = @('-gproj', (Quote-Argument $project), '-addons', $guids,
    '-addonsDir', (Quote-Argument "$GameDirectory/addons,$($roots -join ','),$workshop"),
    '-client', "${address}:$port", '-profile', (Quote-Argument $clientProfile), '-logsDir', '@LOGS@',
    '-msBurnInPerf', '-noBackend', '-alSpawnBenchmark', '-alSpawnBenchmarkLocalIdentity', '-logLevel', 'debug', '-logStats', '10000',
    '-noThrow', '-disableCrashReporter', '-forceUpdate', '-noSplash', '-noSound')
$clientLaunches = 0
$clientRelaunchAt = $null
$clientEvents = New-Object 'System.Collections.Generic.List[string]'
$feed = Join-Path $session 'server-feed.log'
function Restart-Client([string]$Why) {
    $script:clientEvents.Add(('{0} launch {1}: {2} (match {3} {4})' -f (Get-Date).ToString('HH:mm:ss'), $script:clientLaunches, $Why, $script:activeSequence, $script:activeEntry))
    Write-Stamped "client lost: $Why"
    Stop-OwnedProcess $script:client $session
    if ($script:client -and !$script:client.WaitForExit(15000)) { Write-Warning 'Client exit timed out.' }
    $script:client = $null
    $script:pcConnectionId = $null
    $script:pcConnected = $false
    $script:clientJoinVerified = $false
    $script:peerLoss = ''
    $script:liveSequence = ''
    $script:completedEntry = ''
    $script:clientRelaunchAt = (Get-Date).AddSeconds(30)
}
if ($QuickCheck) { $clientArgs += '-msCheckCessna' }
if ($ReloadScenario) { $clientArgs += '-msValidateScenarioReload' }
if ($Visuals) { $clientArgs += '-msBurnInCamera' }
# A second checkout can replace the shared helper while checking whether Clyde is busy.
Copy-Item -LiteralPath (Join-Path $binDirectory 'burnin-server.sh') -Destination $stage
Send-Directory $stage 'reforger/burnin/runs/'
$remoteScript = "reforger/burnin/runs/$runId/burnin-server.sh"

$client = $null
$clientLaunchedAt = $null
$serverVersion = ''
$serverExit = ''
$lines = 0
$connectionFailures = 0
$completes = [ordered]@{}
$ended = @{}
$activeEntry = ''
$activeSequence = ''
$liveSequence = ''
$completedEntry = ''
$rotationCovered = $false
$failures = New-Object 'System.Collections.Generic.List[string]'
$failureKeys = @{}
$counts = @{}
$live = $false
$statsSeen = $false
$statsSamples = 0
$fpsSum = 0.0
$fpsLowest = [double]::MaxValue
$frameWorst = 0.0
$memoryFirst = 0
$memoryLast = 0
$aiMost = 0
$latest = $null
$pcConnectionId = $null
$pcConnected = $false
$clientJoinVerified = $false
$peerLoss = ''
$serverListening = $false
$serverReady = $false
$extraWarned = $false
$nextReport = (Get-Date).AddMinutes(5)
$outcome = 'FAILED'
$reason = 'The burn-in was interrupted.'
$pollMs = 10000
if ($QuickCheck) { $pollMs = 1000 }
# Performance data also covers the services whose process times need elevation.
$processCategory = [Diagnostics.PerformanceCounterCategory]::new('Process')
$processTimes = @{}
$processStamp = 0L
function Write-ProcessLog {
    $data = $processCategory.ReadCategory()
    $ids = $data['ID Process']
    $times = @{}
    $names = @{}
    foreach ($instance in $data['% Processor Time'].Values) {
        if ($instance.InstanceName -eq '_Total') { continue }
        $id = [int]$ids[$instance.InstanceName].RawValue
        $times[$id] = $instance.RawValue
        $names[$id] = $instance.InstanceName -replace '#\d+$'
    }
    $stamp = $data['% Processor Time']['Idle'].Sample.TimeStamp100nSec
    if ($processStamp) {
        $span = [double]($stamp - $processStamp)
        # Idle, process 0, holds every logical processor's idle time, so busy also counts processes that have ended.
        $busy =[Environment]::ProcessorCount - ($times[0] - $processTimes[0]) / $span
        $ended = $busy
        $cores = @{}
        $counts = @{}
        foreach ($id in $times.Keys) {
            if (!$id) { continue }
            $used = $times[$id]
            # A process that started since the last poll counts whole.
            if ($processTimes.ContainsKey($id) -and $processTimes[$id] -le $used) { $used -= $processTimes[$id] }
            if (!$used) { continue }
            $cores[$names[$id]] += $used / $span
            $counts[$names[$id]]++
            $ended -= $used / $span
        }
        $busiest = @($cores.GetEnumerator() | Where-Object { $_.Value -ge 0.05 } | Sort-Object Value -Descending | Select-Object -First 12 |
            ForEach-Object { '{0}[{1}]={2:F2}' -f $_.Key, $counts[$_.Key], $_.Value })
        [IO.File]::AppendAllText((Join-Path $session 'processes.log'), ('{0} busy={1:F2} ended={2:F2} {3}' -f
            (Get-Date).ToString('yyyy-MM-dd HH:mm:ss'), $busy, [Math]::Max(0, $ended), ($busiest -join ' ')) + "`r`n")
    }
    $script:processTimes = $times
    $script:processStamp = $stamp
}
# Keep an unattended run awake without changing the user's power plan.
Add-Type 'using System.Runtime.InteropServices; public static class MSBurnInPower { [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags); }'
$created = $false
$stopSignal = [Threading.EventWaitHandle]::new($false, [Threading.EventResetMode]::ManualReset, $stopEventName, [ref]$created)
if (!$created) { $stopSignal.Dispose(); throw "A burn-in for $ServerHost is already active on this PC." }
try {
    if (![MSBurnInPower]::SetThreadExecutionState(2147483649)) { throw 'Could not keep the PC awake for the burn-in.' }
    # Allow 25 minutes per match; the server's own limit covers a PC that never returns.
    $deadline = (Get-Date).AddMinutes(25 * $plannedMatches + 15)
    $limitSeconds = (25 * $plannedMatches + 30) * 60
    Invoke-BurnIn "start $runId $limitSeconds" | Out-Null
    Write-Stamped "Server starting on ${address}:$port."
    while ($true) {
        [void]$stopSignal.WaitOne($pollMs)
        Write-ProcessLog
        try {
            $status = Invoke-BurnIn "status $runId $lines"
            if ($connectionFailures) { Write-Stamped "Connection to $ServerHost restored after $connectionFailures failed polls." }
            $connectionFailures = 0
            $stamp = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
            $fresh = @($status | Where-Object { "$_" -match '^(phase|stats|perf|failure|peer|pc|cpu) ' } | ForEach-Object { "$stamp $_" })
            if ($fresh.Count) { [IO.File]::AppendAllText($feed, ($fresh -join "`r`n") + "`r`n") }
        } catch {
            # Retry transient SSH failures before ending the run.
            if (!$stopSignal.WaitOne(0) -and (Get-Date) -le $StopAt) {
                if (++$connectionFailures -ge 180) { throw }
                if ($connectionFailures -eq 1) { Write-Stamped "Lost the connection to ${ServerHost}: $($_.Exception.Message)" }
                continue
            }
            $status = @()
        }
        $values = Read-Values $status
        if ($client) { $client.Refresh() }
        foreach ($line in $status) {
            if ($line -match '^pc .*identity=0x([\da-f]+),') {
                if ($client -and !$pcConnected) { $pcConnectionId = [Convert]::ToUInt32($Matches[1], 16) }
            } elseif ($line -match '^peer .*Player (connected|disconnected): connectionID=(\d+)') {
                if ($null -eq $pcConnectionId -or $pcConnectionId -ne [uint32]$Matches[2]) { continue }
                if ($Matches[1] -eq 'disconnected') { $peerLoss = "$ServerHost reported this PC disconnected (connection $pcConnectionId)."; continue }
                $pcConnected = $true
            } elseif ($line -match '^peer .*Disconnect(?:ed)? \(identity=0x([\da-f]+), group=(\d+), reason=(\d+)\)') {
                if ($null -ne $pcConnectionId -and $pcConnectionId -eq [Convert]::ToUInt32($Matches[1], 16)) {
                    $peerLoss = "This PC disconnected (group=$($Matches[2]), reason=$($Matches[3]))."
                }
            } elseif ($line -match '^count\.(\w+)=(\d+)$') {
                $counts[$Matches[1]] = [int]$counts[$Matches[1]] + [int]$Matches[2]
            } elseif ($line -match '^failure (.*)$') {
                Write-Stamped $Matches[1]
            } elseif ($line -match '^phase .*phase=(\w+) sequence=(\d+) generation=\d+ entry=(\S*) arena=\S* mode=\S* ruleset=\S* failure=(\w+) reason=(.*)$') {
                $phase = $Matches[1]; $sequence = $Matches[2]; $entry = $Matches[3]; $failure = $Matches[4]; $why = $Matches[5]
                if ($entry -and $sequence -ne $activeSequence) {
                    $activeEntry = $entry
                    $activeSequence = $sequence
                    $liveSequence = $completedEntry = ''
                }
                if ($phase -eq 'LIVE') {
                    $live = $true
                    if (!$pcConnected -or $peerLoss) { Write-Stamped "match $sequence $entry live without this PC; not counted"; continue }
                    $console = Join-Path $clientProfile "logs/burnin-$clientLaunches/console.log"
                    if (!$clientJoinVerified) {
                        $clientJoinVerified = (Test-Path -LiteralPath $console) -and (Select-String -LiteralPath $console -Quiet -Pattern 'RPL +: Client event Connected\s*$')
                        if (!$clientJoinVerified) { $peerLoss = "This PC's console did not confirm the game connection before live play."; continue }
                    }
                    $liveSequence = $sequence
                    Write-Stamped "match $sequence $entry live"
                }
                if ($phase -eq 'COMPLETE' -and $sequence -eq $liveSequence -and $failure -eq 'NONE') {
                    $completedEntry = $entry
                }
                if ($phase -eq 'TEARDOWN') { $ended[$sequence] = $true }
                if ($failure -ne 'NONE' -and !$failureKeys.ContainsKey("$sequence $failure")) {
                    $liveSequence = $completedEntry = ''
                    $failureKeys["$sequence $failure"] = $true
                    $failures.Add("match $sequence $entry $failure $why")
                    Write-Stamped "match $sequence $entry failed: $failure $why"
                }
                if ($phase -eq 'SELECTING' -and $sequence -eq $activeSequence) {
                    if ($completedEntry -and $sequence -eq $liveSequence) {
                        if (!$client -or $client.HasExited) { $activeEntry = $activeSequence = $liveSequence = $completedEntry = ''; continue }
                        if ($QuickCheck -and $completedEntry -eq 'favorite-movie-race') {
                            $flight = Select-String -LiteralPath $console -Pattern "MS_CESSNA_CHECK seq=$sequence " | Select-Object -Last 1
                            if (!$flight) { throw "Match $sequence ended without a flight result from the base Cessna pilot." }
                            if ($flight.Line -notmatch ' pass=1 ') { throw "Favorite Movie flight failed. $($flight.Line)" }
                            Write-Stamped $flight.Line
                        }
                        $completes[$completedEntry] = [int]$completes[$completedEntry] + 1
                        Write-Stamped "match $sequence $completedEntry retired with this PC connected ($($completes[$completedEntry]) of $Rotations)"
                        $rotationCovered = $completes.Count -ge $matchupCount -and !@($completes.Values | Where-Object { $_ -lt $Rotations }).Count
                    }
                    $activeEntry = $activeSequence = $liveSequence = $completedEntry = ''
                    if ($rotationCovered) { break }
                }
            } elseif ($line -match '^stats .*FPS: ([\d.]+), frame time \(avg: [\d.]+ ms, min: [\d.]+ ms, max: ([\d.]+) ms[^)]*\), Mem: (\d+) kB, Player: (\d+), AI: \d+, AIChar: (\d+)') {
                $latest = @{ Fps = [double]$Matches[1]; Memory = [long]$Matches[3]; Players = [int]$Matches[4]; Ai = [int]$Matches[5] }
                $statsSeen = $true
                if ($liveSequence -and $latest.Players -eq 0 -and !$peerLoss) { $peerLoss = 'The server reported zero players during the match.' }
                # World loading stalls frames for seconds; measure from the first live match.
                if (!$live) { continue }
                $statsSamples++
                $fpsSum += $latest.Fps
                $fpsLowest = [Math]::Min($fpsLowest, $latest.Fps)
                $frameWorst = [Math]::Max($frameWorst, [double]$Matches[2])
                if (!$memoryFirst) { $memoryFirst = $latest.Memory }
                $memoryLast = $latest.Memory
                $aiMost = [Math]::Max($aiMost, $latest.Ai)
            }
        }
        if ($stopSignal.WaitOne(0)) { $outcome = 'STOPPED'; $reason = "Stopped at the operator's request."; break }
        if ((Get-Date) -gt $StopAt) { $outcome = 'STOPPED'; $reason = "Reached the scheduled stop time $StopAt."; break }
        if ($peerLoss) { Restart-Client $peerLoss }
        if ($values.lines) { $lines = [int]$values.lines }
        if ($values.version) { $serverVersion = $values.version }
        if ($values.exit) { $serverExit = $values.exit }
        if ($values.listening) { $serverListening = $true }
        if ($values.ready) { $serverReady = $true }
        if ($serverVersion -and $serverVersion -ne $clientVersion) { $reason = "$ServerHost runs $serverVersion; this PC's game is $clientVersion."; break }
        if ($counts.start_failed) { $reason = 'The server could not start the Mil Slop host; see its console.log.'; break }
        if ($QuickCheck -and $failures.Count) { $reason = 'A match failed during the quick check; see the host failure and peer logs.'; break }
        if ($rotationCovered) {
            $outcome = 'PASSED'
            $reason = 'This PC stayed connected through retirement for every required round.'
            break
        }
        if ($values.alive -ne '1') { $reason = "The server exited with code '$serverExit'."; break }
        if (!$client -and $clientLaunches -ge $MaxClientLaunches) { $reason = "The client was launched $clientLaunches times; giving up."; break }
        if (!$client -and $serverListening -and $serverReady -and (!$clientRelaunchAt -or (Get-Date) -gt $clientRelaunchAt)) {
            $clientLaunches++
            $launchArgs = @($clientArgs | ForEach-Object { if ($_ -eq '@LOGS@') { "burnin-$clientLaunches" } else { $_ } })
            $client = Start-Process -FilePath $clientExe -ArgumentList $launchArgs -WorkingDirectory $GameDirectory -PassThru
            $clientLaunchedAt = Get-Date
            Write-Stamped "This PC is joining $ServerHost (launch $clientLaunches, pid $($client.Id)). Use Stop-MS_BurnIn.cmd to stop early."
            if ($clientLaunches -eq 1) { try {
                $shareUrl = (Read-Values (Invoke-BurnIn "share $runId $limitSeconds $serverVersion")).url
                Write-Stamped "Other PCs with Steam and Arma Reforger can join with Join-MS_BurnIn.cmd from $shareUrl"
            } catch { Write-Warning "Other PCs cannot join: $($_.Exception.Message)" } }
        }
        if ($client) {
            if ($client.HasExited) { Restart-Client "The game closed with exit code $($client.ExitCode)." }
            elseif (!$pcConnected -and (Get-Date) -gt $clientLaunchedAt.AddMinutes(6)) {
                Restart-Client "The server did not confirm this PC's game connection within 6 minutes."
            }
        }
        if ($completes.Count -gt $matchupCount -and !$extraWarned) {
            Write-Warning "The rotation has more matchups than the $matchupCount enabled in MS_Everon's layers; all of them must complete."
            $extraWarned = $true
        }
        if ($ended.Count -ge (Get-RotationMatches $weights $Rotations 2)) { $reason = "$($ended.Count) matches ended without every matchup completing $Rotations times."; break }
        if ((Get-Date) -gt $deadline) { $reason = 'The burn-in ran past its time limit.'; break }
        if ($latest -and (Get-Date) -gt $nextReport) {
            $done = 0
            foreach ($count in $completes.Values) { $done += [Math]::Min($count, $Rotations) }
            Write-Stamped ('{0:N0} fps, {1} players, {2} reported AI characters, {3:N1} GB, {4} of {5} matches complete' -f
                $latest.Fps, $latest.Players, $latest.Ai, ($latest.Memory / 1MB), $done, $matchTarget)
            $nextReport = (Get-Date).AddMinutes(5)
        }
    }
} catch {
    $reason = $_.Exception.Message
} finally {
    $stopSignal.Dispose()
    [void][MSBurnInPower]::SetThreadExecutionState(2147483648)
    Stop-OwnedProcess $client $session
    if ($client -and !$client.WaitForExit(10000)) { Write-Warning 'Client exit timed out; its final log may be incomplete.' }
    try { Invoke-BurnIn "stop $runId" | Out-Null } catch { Write-Warning "Stopping the server on $ServerHost failed: $($_.Exception.Message)" }
    try {
        Push-Location -LiteralPath $session
        try { Invoke-Limited $scp ($sshOptions + @('-r', '-q', "${ServerHost}:reforger/burnin/runs/$runId", 'server')) }
        finally { Pop-Location }
        if ($LASTEXITCODE -ne 0) { throw "scp exited with code $LASTEXITCODE" }
        Invoke-BurnIn "clean $runId" | Out-Null
    } catch { Write-Warning "Server files stay on $ServerHost in reforger/burnin/runs/$runId ($($_.Exception.Message))." }
    $exitFile = Join-Path $session 'server/exit-code'
    if (Test-Path -LiteralPath $exitFile) { $serverExit = [IO.File]::ReadAllText($exitFile).Trim() }

    $clientCounts = @{}
    $clientLogs = @(Get-ChildItem -LiteralPath $clientProfile -Recurse -Filter console.log -ErrorAction SilentlyContinue)
    $clientLog = $clientLogs | Select-Object -Last 1
    if ($clientLog) {
        foreach ($pattern in @{ script_error = 'SCRIPT +\(E\)'; vm_exception = 'Virtual Machine Exception'; replication_error = 'RPL +\(E\)'; runtime_destructible = 'DestructibleEntity .*was spawned at runtime'; fatal = 'SCRIPT +\(F\)|ENGINE +\(F\)' }.GetEnumerator()) {
            $clientCounts[$pattern.Key] = @($clientLogs | ForEach-Object { Select-String -LiteralPath $_.FullName -Pattern $pattern.Value }).Count
        }
        if ($outcome -eq 'FAILED') {
            $kick = Select-String -LiteralPath $clientLog.FullName -Pattern "Kick cause code: (group=\d+ '[^']+', reason=\d+ '[^']+')" | Select-Object -Last 1
            if ($kick) { $reason += " Client kick: $($kick.Matches[0].Groups[1].Value)." }
        }
    }
    $serverLog = Get-ChildItem -LiteralPath (Join-Path $session 'server') -Recurse -Filter console.log -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($serverLog) {
        foreach ($pattern in @{ script_error = 'SCRIPT +\(E\)'; vm_exception = 'Virtual Machine Exception'; replication_error = 'RPL +\(E\)'; runtime_destructible = 'DestructibleEntity .*was spawned at runtime'; fatal = 'SCRIPT +\(F\)|ENGINE +\(F\)'; out_of_memory = 'Out of memory' }.GetEnumerator()) {
            $counts[$pattern.Key] = @(Select-String -LiteralPath $serverLog.FullName -Pattern $pattern.Value).Count
        }
        # Vanilla support stations validate their weak catalog reference in
        # OnDelete after world shutdown has already deleted the game mode.
        $stopLineFile = Join-Path $session 'server/stop-log-line'
        if (Test-Path -LiteralPath $stopLineFile) {
            $stopLine = [int][IO.File]::ReadAllText($stopLineFile).Trim()
            $counts.shutdown_catalog = @(Select-String -LiteralPath $serverLog.FullName -Pattern "SCRIPT +\(E\): 'SCR_BaseResupplySupportStationComponent' needs a entity catalog manager!$" |
                Where-Object { $_.LineNumber -gt $stopLine }).Count
            $counts.script_error -= $counts.shutdown_catalog
        }
    }
    $ignoredFuelAreaMeshDiagnostic = "SCRIPT +\(E\): 'SCR_SupportStationAreaMeshComponent' .* linked support station \(FUEL\) has an offset but the local position of the area mesh is: '<[^>\r\n]+>' were as the support station offset is '<[^>\r\n]+>' this must be the same else the zone shows an incorrect area!$"
    foreach ($peer in @(@{ Profile = $clientProfile; Counts = $clientCounts; Log = $clientLog }, @{ Profile = (Join-Path $session 'server'); Counts = $counts; Log = $serverLog })) {
        if ($peer.Log) {
            $peer.Counts.script_error -= @(Select-String -LiteralPath $peer.Log.FullName -Pattern $ignoredFuelAreaMeshDiagnostic).Count
        }
        $crashLogs = @(Get-ChildItem -LiteralPath $peer.Profile -Recurse -Filter crash.log -ErrorAction SilentlyContinue)
        foreach ($pattern in @{ assertion = '^Assertion failed'; native_exception = '^Unhandled exception' }.GetEnumerator()) {
            $peer.Counts[$pattern.Key] = @($crashLogs | Select-String -Pattern $pattern.Value).Count
        }
    }
    $reloadSummary = @()
    if ($ReloadScenario -and $outcome -ne 'STOPPED' -and $serverLog -and $clientLog) {
        $serverText = Get-Content -LiteralPath $serverLog.FullName -Raw
        $reloads = [regex]::Matches($serverText, 'MS_SCENARIO_RELOAD event=restored epoch=\d+ sequence=\d+ completed=\d+').Count
        $expectedWorlds = $reloads + 1
        $expectedEpochs = @(1..$expectedWorlds)
        foreach ($peerLog in @($serverLog, $clientLog)) {
            $peerText = Get-Content -LiteralPath $peerLog.FullName -Raw
            $starts = [regex]::Matches($peerText, 'MS_RELOAD event=world_start epoch=(\d+)[^\r\n]*')
            $live = @([regex]::Matches($peerText, 'MS_RELOAD event=live epoch=(\d+)[^\r\n]*'))
            if ($peerLog.FullName -eq $clientLog.FullName) { $live = @($live | Where-Object { $_.Value -match 'client_controlled=1$' }) }
            $liveEpochs = @($live | ForEach-Object { [int]$_.Groups[1].Value })
            $cleanStarts = @($starts | Where-Object { $_.Value -match 'remaining=0 ownership_entries=0 stale_authoring=0$' })
            $sampledStarts = @($starts | Where-Object { [int]$_.Groups[1].Value -gt 1 -and $_.Value -match 'previous_entities=[1-9]\d* ' })
            $observedEpochs = @($starts | ForEach-Object { [int]$_.Groups[1].Value })
            $verified = $reloads -gt 0 -and ($observedEpochs -join ',') -eq ($expectedEpochs -join ',') -and
                ($liveEpochs -join ',') -eq ($expectedEpochs -join ',') -and $cleanStarts.Count -eq $expectedWorlds -and $sampledStarts.Count -eq $reloads
            $reloadSummary += "Reload lifecycle ($($peerLog.Directory.Parent.Parent.Name)): worlds=$($starts.Count), live=$($liveEpochs.Count), clean starts=$($cleanStarts.Count), verified=$verified"
            if (!$verified -and $outcome -eq 'PASSED') { $outcome = 'FAILED'; $reason = 'Scenario reload lifecycle or return to live play was not verified on both peers.' }
        }
        if ($ReloadRecovery) {
            $recovered = @([regex]::Matches($serverText, 'MS_RELOAD_RECOVERY event=verified epoch=(\d+)') |
                ForEach-Object { [int]$_.Groups[1].Value } | Sort-Object -Unique)
            $verified = ($recovered -join ',') -eq ($expectedEpochs -join ',')
            $reloadSummary += "Reload readiness recovery: worlds=$($recovered.Count), verified=$verified"
            if (!$verified -and $outcome -eq 'PASSED') { $outcome = 'FAILED'; $reason = 'Readiness retry and stale-epoch rejection were not verified in every world.' }
        }
    }
    if ($outcome -eq 'PASSED') {
        if (!$statsSeen -or !$clientLog -or !$serverLog) {
            $outcome = 'FAILED'
            $reason = 'The rotation completed without server statistics or logs from both peers.'
        } elseif ($failures.Count -or $counts.runtime_destructible -or $clientCounts.runtime_destructible) {
            $outcome = 'FAILED'
            $reason = 'The rotation completed, but host failures or unsupported runtime destructibles were recorded.'
        }
    }
    $summary = New-Object 'System.Collections.Generic.List[string]'
    if ($activeEntry) { $reason += " Incomplete match $activeSequence ($activeEntry)." }
    $summary.Add("Burn-in $runId ${outcome}: $reason")
    $perMatchup = @($completes.Keys | ForEach-Object { "$_ $($completes[$_])" }) -join ', '
    if (!$perMatchup) { $perMatchup = 'none' }
    $summary.Add("Completed matches ($matchupCount matchups x $Rotations): $perMatchup")
    if ($activeEntry -and $outcome -ne 'PASSED') {
        $retry = @{ Runner = $PSCommandPath; Matchup = $activeEntry; ServerHost = $ServerHost; GameDirectory = $GameDirectory; Bots = $Bots; QuickCheck = [bool]$QuickCheck; Visuals = [bool]$Visuals }
        [IO.File]::WriteAllText((Join-Path $session 'retry.json'), ($retry | ConvertTo-Json), $utf8)
        $retryCommand = @(
            '@echo off'
            'setlocal DisableDelayedExpansion'
            'set "MS_RETRY_SESSION=%~dp0."'
            '"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -Command ^'
            '  "$ErrorActionPreference=''Stop''; $job = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $env:MS_RETRY_SESSION retry.json) | ConvertFrom-Json; & $job.Runner -RetrySession $env:MS_RETRY_SESSION; exit $LASTEXITCODE"'
            'exit /b %ERRORLEVEL%'
        )
        [IO.File]::WriteAllLines((Join-Path $session 'Retry-Match.cmd'), $retryCommand, [Text.Encoding]::ASCII)
        $summary.Add("Retry $activeEntry from the beginning with Retry-Match.cmd in this session directory.")
    }
    foreach ($line in $reloadSummary) { $summary.Add($line) }
    if ($failures.Count) { $summary.Add('Host failures: ' + ($failures -join '; ')) } else { $summary.Add('Host failures: none') }
    $serverLine = 'Server ({0} {1}, exit {2}): {3} script errors, {4} VM exceptions, {5} replication errors, {6} fatal, {7} assertions, {8} native exceptions, {9} unsupported runtime destructibles' -f $ServerHost, $serverVersion, $serverExit,
        [int]$counts.script_error, [int]$counts.vm_exception, [int]$counts.replication_error, [int]$counts.fatal, [int]$counts.assertion, [int]$counts.native_exception, [int]$counts.runtime_destructible
    if ($statsSamples) {
        $serverLine += '; {0:N1} fps average, {1:N1} lowest, worst frame {2:N0} ms; memory {3:N1} -> {4:N1} GB; peak reported AI characters {5}' -f
            ($fpsSum / $statsSamples), $fpsLowest, $frameWorst, ($memoryFirst / 1MB), ($memoryLast / 1MB), $aiMost
    }
    $summary.Add($serverLine)
    if ($counts.shutdown_catalog) { $summary.Add("Server shutdown: $($counts.shutdown_catalog) base-game catalog-manager cleanup errors after the stop request; retained in console.log.") }
    if ($clientLog) {
        $clientLine = 'Client: {0} script errors, {1} VM exceptions, {2} replication errors, {3} fatal, {4} assertions, {5} native exceptions, {6} unsupported runtime destructibles' -f
            $clientCounts.script_error, $clientCounts.vm_exception, $clientCounts.replication_error, $clientCounts.fatal, $clientCounts.assertion, $clientCounts.native_exception, $clientCounts.runtime_destructible
        $summary.Add($clientLine)
    } else { $summary.Add('Client: no log') }
    $summary.Add("Client launches: $clientLaunches")
    foreach ($event in $clientEvents) { $summary.Add("Client lost: $event") }
    $summary.Add((Write-BurnInPerformanceReport $session $serverLog $clientLogs))
    $summary.Add("Logs: $session")
    [IO.File]::WriteAllLines((Join-Path $session 'summary.txt'), $summary, $utf8)
    $summary | ForEach-Object { Write-Output $_ }
}
if ($outcome -eq 'STOPPED') { exit 2 }
if ($outcome -ne 'PASSED') { exit 1 }
