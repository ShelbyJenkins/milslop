[CmdletBinding()]
param(
    # Boat whose trials run: the name of its config, tools/boats/<Boat>.json.
    [Parameter(Mandatory = $true)][string]$Boat,
    # Both runs the boat's sea-trials and driving-trials worlds, each on its own server;
    # Sea or Driving runs one of them. Survey surveys the terrain of the boat's driving world.
    [ValidateSet('Both', 'Sea', 'Driving', 'Survey')][string]$Trial = 'Both',
    # WMO sea-state codes of the sea blocks, Nobody's Sea templates, comma separated, in order: they
    # replace the world's sea as authored and its storms, so the authored sea runs only where listed.
    # none runs no sea block; empty keeps the world's blocks.
    [string]$SeaStates,
    # Tuning step of the boat's config whose test the trials run, by name, alone: its trial, sea or
    # driving, one server per sea state of the step at once, no calm block in waves, and for a
    # driving step only its manoeuvres' ships at native handling, the ahead one starting at speed
    # for the step's ahead_s. A sea step without sea_states runs the calm block alone.
    [string]$Step,
    # Seconds of the seven driving manoeuvres, comma separated. Empty keeps the world's authored list.
    [string]$ManoeuvreSeconds,
    # Handling setting, 1 to 3, for every driven ship; omitted keeps each ship's authored one.
    [ValidateRange(1,3)][double]$Handling,
    # WMO sea-state code the driving manoeuvres run in, a Nobody's Sea template, after the sea has
    # had the trials' build time; 2 is the template nearest Everon's own sea. Omitted keeps the driving world's authored
    # value, the calm sea.
    [ValidateRange(0,9)][int]$DrivingSea,
    # Seconds into the ahead manoeuvre at which its ship is handed back to the native controller
    # with the throttle closed and its gear kept, then sampled to the manoeuvre's end.
    [ValidateRange(1,3600)][double]$ReleaseAfter,
    # Name of the one driving manoeuvre whose ship is kept, such as AHEAD; every other ship, the
    # watch-only ones included, is deleted before the trials start, so one boat meets the sea alone.
    [ValidateSet('AHEAD', 'ASTERN', 'SPIN', 'COAST', 'CRASH_STOP', 'TURN', 'ASTERN_TURN')][string]$Solo,
    # Course of the ships -Solo keeps, "x,z,heading": the first ship's home moves to world x and z,
    # any other kept ship's by the same offset, all on the heading in degrees. Needs -Solo.
    [ValidatePattern('^\s*-?[\d.]+\s*,\s*-?[\d.]+\s*,\s*-?[\d.]+\s*$')][string]$Course,
    # Lock the TURN ship's search starts from, whole degrees: it walks down a degree at a time to
    # the most that holds a full-helm turn, and the run prints that instead of its report.
    [ValidateRange(0,90)][int]$LockSearch,
    # Metres between the survey's points.
    [ValidateRange(1,1000)][double]$SurveySpacing = 100,
    [string]$ServerDirectory,
    # The first server binds this loopback port through -addr and the second the next one, so
    # the run neither needs nor disturbs UDP 2001, which Workbench Play and other servers use.
    [ValidateRange(1024,65534)][int]$Port = 22079,
    [ValidateRange(20,240)][int]$MaxFps = 120,
    [ValidateRange(120,3600)][int]$TimeoutSeconds = 2400,
    # Physical memory, in GB, that must be free before each server starts: a server started into
    # less dies with Out of memory mid-run when other work on the machine grows.
    [ValidateRange(1,64)][double]$MinFreeGB = 6,
    # Run one simulation at a time by default: loading another world can exhaust memory
    # before its process reaches its steady footprint.
    [ValidateRange(1,8)][int]$MaxConcurrentServers = 1,
    [string]$SessionDirectory
)

# Runs the trials worlds the boat's config names on dedicated servers, waits for each
# trial's terminal line, stops only the servers it started and summarizes each trial's samples.
# Servers start one at a time, each once MinFreeGB is free and the previous one has loaded.
# The run directory, outside the repository, holds one session per server with its server
# profile, logs, samples and report; a survey run instead copies seabed.csv into its session.

$ErrorActionPreference = 'Stop'
$sharedTools = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../tools'))
. (Join-Path $sharedTools 'Enfusion-Projects.ps1')
$utf8 = New-Object System.Text.UTF8Encoding($false)
$repository = Get-EnfusionWorkspaceRoot
$boatConfig = Find-BoatConfig $Boat
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
# The Workshop download dir holds the Workshop mods the boats' models come from.
$workshopDir = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$repositoryAddonRoots = (Get-RepositoryAddonSearchRoots $repository) -join ','
$addonsDir = "$ServerDirectory/addons,$repositoryAddonRoots,$workshopDir"
foreach ($required in @($boatConfig, $serverExe, $workshopDir)) {
    if (!(Test-Path -LiteralPath $required)) { throw "Required path not found: $required" }
}
$boatConfigBytes = [IO.File]::ReadAllBytes($boatConfig)
$config = [Text.Encoding]::UTF8.GetString($boatConfigBytes).TrimStart([char]0xFEFF) | ConvertFrom-Json
$configHasher = [Security.Cryptography.SHA256]::Create()
try { $boatConfigHash = [BitConverter]::ToString($configHasher.ComputeHash($boatConfigBytes)).Replace('-', '') }
finally { $configHasher.Dispose() }
$trials = $config.trials
# The boat's own project holds its sea and driving worlds; tuning runs need no CBM Development project.
$firstWorld = $trials.sea_world
if (!$firstWorld) { $firstWorld = $trials.driving_world }
if (!$firstWorld) { throw "$boatConfig names no trials sea_world or driving_world." }
$project = Find-WorldProject $firstWorld $repository
# A tuning step's test reads only some of the trials; the run measures those alone, one server
# per sea state of the step, each with no calm block.
$calmBlock = $null
$stepRunSeas = @()
$stepHandling = $null
$soloManoeuvres = $Solo
$aheadAtSpeed = $null
$aheadSeconds = $null
if ($Step) {
    foreach ($option in @('SeaStates', 'DrivingSea', 'Handling', 'Solo', 'ManoeuvreSeconds', 'Course', 'ReleaseAfter', 'LockSearch')) {
        if ($PSBoundParameters.ContainsKey($option)) { throw "-Step takes its trials from the tuning step; leave out -$option." }
    }
    $steps = @($config.tuning.steps | Where-Object { $null -ne $_ })
    $tuningStep = $steps | Where-Object { $_.name -eq $Step } | Select-Object -First 1
    if (!$tuningStep) { throw "$boatConfig has no tuning step $Step; its steps are $(($steps | ForEach-Object { $_.name }) -join ', ')." }
    $stepTrial = @{ sea = 'Sea'; driving = 'Driving' }["$($tuningStep.trial)"]
    if (!$stepTrial) { throw "The tuning step $Step in $boatConfig names no trial, sea or driving, that tests it." }
    if ($PSBoundParameters.ContainsKey('Trial') -and $Trial -ne $stepTrial) { throw "The tuning step $Step runs the $stepTrial trials; it cannot run with -Trial $Trial." }
    $Trial = $stepTrial
    # A step without sea_states reads $null, which @() would count as one element.
    $stepSeas = @($tuningStep.sea_states | Where-Object { $null -ne $_ } | ForEach-Object { "$_" })
    if ($stepTrial -eq 'Sea') {
        if ($stepSeas.Count) { $stepRunSeas = $stepSeas; $calmBlock = '0' }
        else { $SeaStates = 'none' }
    }
    else {
        $stepManoeuvres = @($tuningStep.manoeuvres | Where-Object { $null -ne $_ })
        if (!$stepSeas.Count -or !$stepManoeuvres.Count) { throw "The driving step $Step in $boatConfig needs sea_states and manoeuvres." }
        $stepRunSeas = $stepSeas
        $calmBlock = '0'
        $stepHandling = '1'
        $soloManoeuvres = $stepManoeuvres -join ','
        if ($stepManoeuvres -contains 'AHEAD') {
            $aheadAtSpeed = '1'
            if ($tuningStep.ahead_s) { $aheadSeconds = "$($tuningStep.ahead_s)" }
        }
    }
}
# One spelling per list, codes separated by commas, so the server reads one argument.
if ($SeaStates -and $SeaStates.Trim() -eq 'none') { $SeaStates = 'none' }
elseif ($SeaStates) {
    $codes = @($SeaStates.Trim() -split '[\s,]+')
    foreach ($code in $codes) { if ($code -notmatch '^\d$') { throw "-SeaStates takes WMO sea-state codes 0 to 9; $code is not one." } }
    $SeaStates = $codes -join ','
}
$trialNames = @('Sea', 'Driving')
if ($Trial -ne 'Both') { $trialNames = @($Trial) }
$handlingSetting = $stepHandling
if ($PSBoundParameters.ContainsKey('Handling')) { $handlingSetting = "$Handling" }
$drivingSeaState = $null
if ($PSBoundParameters.ContainsKey('DrivingSea')) { $drivingSeaState = "$DrivingSea" }
$releaseAfterSeconds = $null
if ($PSBoundParameters.ContainsKey('ReleaseAfter')) { $releaseAfterSeconds = "$ReleaseAfter" }
# One spelling per course, so the manifest names a course the same however it was typed.
if ($Course) { $Course = $Course -replace '\s', '' }
$lockSearchMax = $null
if ($PSBoundParameters.ContainsKey('LockSearch')) {
    if ($Trial -ne 'Driving') { throw '-LockSearch needs -Trial Driving.' }
    $lockSearchMax = "$LockSearch"
}
$projectGraph = Get-EnfusionProjectGraph -Project $project -SearchRoots ($repositoryAddonRoots -split ',')
$repositoryProjects = $projectGraph.RepositoryProjects
$loadedGuids = $projectGraph.LoadedGuids
$addonGuids = $loadedGuids -join ','

$runId = 'cbm-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) "CatalinaBoatMixerTrials/$runId" }
$SessionDirectory = [IO.Path]::GetFullPath($SessionDirectory)

$safeDirectory = "safe.directory=$($repository.Replace('\','/'))"
# Capture local dependencies too: an ocean material or sea template changes the trial's physics.
$sourceRoots = @($loadedGuids | Where-Object { $repositoryProjects.ContainsKey($_) } | ForEach-Object { Split-Path -Parent $repositoryProjects[$_] }) + @($PSScriptRoot, $sharedTools)
$sourceHashes = [ordered]@{}
$sources = @($sourceRoots | ForEach-Object { Get-ChildItem -LiteralPath $_ -Recurse -File -Include '*.c', '*.et', '*.ent', '*.layer', '*.gproj', '*.emat', '*.conf', '*.ct', '*.gamemat', '*.physmat', '*.xob', '*.meta', '*.json', '*.py', '*.ps1' })
foreach ($source in ($sources | Sort-Object FullName)) {
    $sourceHashes[$source.FullName.Substring($repository.Length).TrimStart('\')] = (Get-FileHash -LiteralPath $source.FullName -Algorithm SHA256).Hash
}
$revision = (& git -c $safeDirectory -C $repository rev-parse HEAD)
$sourceChanges = @(& git -c $safeDirectory -C $repository status --short -- EnfusionMods/tools ArmaAssets milslop enfusion_addons)

# Every port is checked and every session written before the first server starts. A step's run
# takes one server per sea state, its session named for the sea.
$runs = @()
$specs = @()
foreach ($name in $trialNames) {
    if ($stepRunSeas.Count) { foreach ($sea in $stepRunSeas) { $specs += [pscustomobject]@{ Trial = $name; Sea = $sea } } }
    else { $specs += [pscustomobject]@{ Trial = $name; Sea = $null } }
}
foreach ($spec in $specs) {
    $name = $spec.Trial
    $worldKey = 'sea_world'
    if ($name -ne 'Sea') { $worldKey = 'driving_world' }
    $world = $trials.$worldKey
    if (!$world) { throw "$boatConfig names no trials $worldKey." }
    if ((Find-WorldProject $world $repository) -ne $project) { throw "$world lies in another suite project than $project." }
    $runPort = $Port + $runs.Count
    if (@(Get-NetUDPEndpoint -LocalPort $runPort -ErrorAction SilentlyContinue).Count) {
        throw "UDP $runPort is occupied; pass another -Port. This runner never stops a server it did not start."
    }

    $runSeaStates = $SeaStates
    $runDrivingSea = $drivingSeaState
    $sessionName = $name.ToLower()
    if ($spec.Sea) {
        $sessionName += "-s$($spec.Sea)"
        if ($name -eq 'Sea') { $runSeaStates = $spec.Sea } else { $runDrivingSea = $spec.Sea }
    }
    $session = Join-Path $SessionDirectory $sessionName
    if (Test-Path -LiteralPath (Join-Path $session 'server/logs')) {
        throw "$session already contains engine logs. Choose a fresh session directory so an old completion cannot end a new trial."
    }
    $serverProfile = Join-Path $session 'server'
    New-Item -ItemType Directory -Force -Path $serverProfile | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $session 'boat-config.json'), $boatConfigBytes)
    $serverArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
        '-addonsDir', (Quote-Argument $addonsDir),
        '-server', $world, '-addr', "127.0.0.1:$runPort",
        '-profile', (Quote-Argument $serverProfile), '-logsDir', 'cbm',
        '-maxFPS', "$MaxFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound',
        '-cbmRunId', $runId)
    if ($runSeaStates -and $name -eq 'Sea') { $serverArgs += @('-cbmSeas', $runSeaStates) }
    if ($calmBlock -and $name -ne 'Survey') { $serverArgs += @('-cbmCalmBlock', $calmBlock) }
    if ($ManoeuvreSeconds -and $name -eq 'Driving') { $serverArgs += @('-cbmManoeuvreSeconds', $ManoeuvreSeconds) }
    if ($handlingSetting -and $name -eq 'Driving') { $serverArgs += @('-cbmHandling', $handlingSetting) }
    if ($runDrivingSea -and $name -eq 'Driving') { $serverArgs += @('-cbmDrivingSea', $runDrivingSea) }
    if ($releaseAfterSeconds -and $name -eq 'Driving') { $serverArgs += @('-cbmReleaseAfter', $releaseAfterSeconds) }
    if ($soloManoeuvres -and $name -eq 'Driving') { $serverArgs += @('-cbmSolo', $soloManoeuvres) }
    if ($lockSearchMax -and $name -eq 'Driving') { $serverArgs += @('-cbmLockSearch', $lockSearchMax) }
    if ($aheadAtSpeed -and $name -eq 'Driving') { $serverArgs += @('-cbmAheadAtSpeed', $aheadAtSpeed) }
    if ($aheadSeconds -and $name -eq 'Driving') { $serverArgs += @('-cbmAheadSeconds', $aheadSeconds) }
    if ($Course -and $name -eq 'Driving') {
        if (!$Solo) { throw '-Course needs -Solo: it moves the kept ships only.' }
        $serverArgs += @('-cbmCourse', $Course)
    }
    if ($name -eq 'Survey') { $serverArgs += @('-cbmSurvey', "$SurveySpacing") }

    $manifest = [ordered]@{
        runId = $runId; boat = $Boat; boatConfig = $boatConfig; trial = $name; world = $world; step = $Step; seaStates = $runSeaStates; calmBlock = $calmBlock; manoeuvreSeconds = $ManoeuvreSeconds; maxFps = $MaxFps
        boatConfigSha256 = $boatConfigHash
        handling = $handlingSetting; drivingSea = $runDrivingSea; releaseAfter = $releaseAfterSeconds; solo = $soloManoeuvres; lockSearch = $lockSearchMax; aheadAtSpeed = $aheadAtSpeed; aheadSeconds = $aheadSeconds; course = $Course; surveySpacing = $SurveySpacing
        revision = $revision
        engineExecutable = $serverExe
        engineVersion = (Get-Item -LiteralPath $serverExe).VersionInfo.FileVersion
        engineSha256 = (Get-FileHash -LiteralPath $serverExe -Algorithm SHA256).Hash
        sourceChanges = $sourceChanges
        sourceRoot = 'repository'
        sourceHashes = $sourceHashes
        serverArguments = ($serverArgs -join ' ')
    }
    [IO.File]::WriteAllText((Join-Path $session 'manifest.json'), ($manifest | ConvertTo-Json -Depth 6), $utf8)
    $logDirectory = Join-Path $serverProfile 'logs\cbm'
    $runs += [pscustomobject]@{
        Trial = $name; Label = $sessionName; Session = $session; Arguments = $serverArgs
        Logs = @((Join-Path $logDirectory 'script.log'), (Join-Path $logDirectory 'console.log'))
        Server = $null; Started = $null; QueueStarted = $null; Outcome = $null
    }
}

# A body that leaves the world's bounds trips an engine assertion on which the server hangs instead of exiting.
$fatalPattern = 'CBM_TRIALS event=failed'
$completePattern = 'CBM_TRIALS event=complete'
# A server takes about 20 s to load its world and most of its memory; the next one starts after.
$startSpacingSeconds = 20
Write-Output "$Boat trials run: $SessionDirectory"
$lastStart = $null
try {
    while ($true) {
        $pending = @($runs | Where-Object { !$_.Outcome })
        if (!$pending.Count) { break }
        $waiting = @($pending | Where-Object { !$_.Server })
        $activeRuns = @($pending | Where-Object { $_.Server })
        if ($waiting.Count -and $activeRuns.Count -lt $MaxConcurrentServers -and (!$lastStart -or ((Get-Date) - $lastStart).TotalSeconds -ge $startSpacingSeconds)) {
            $run = $waiting[0]
            if (!$run.QueueStarted) { $run.QueueStarted = Get-Date }
            $freeGB = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
            if ($freeGB -ge $MinFreeGB) {
                $run.Server = Start-Process -FilePath $serverExe -ArgumentList $run.Arguments -WorkingDirectory $repository -WindowStyle Hidden -PassThru
                $run.Started = Get-Date
                $lastStart = $run.Started
                Write-Output "$($run.Label) trials: server PID=$($run.Server.Id), session $($run.Session)"
            }
            elseif (((Get-Date) - $run.QueueStarted).TotalSeconds -ge $TimeoutSeconds) {
                $run.Outcome = "FAILED: under $MinFreeGB GB of memory free for $TimeoutSeconds s; not started"
                Write-Output "$($run.Label) trials: $($run.Outcome)"
            }
        }
        foreach ($run in @($pending | Where-Object { $_.Server })) {
            $run.Server.Refresh()
            foreach ($log in $run.Logs) {
                if (!(Test-Path -LiteralPath $log)) { continue }
                $fatal = Select-String -LiteralPath $log -Pattern $fatalPattern | Select-Object -First 1
                if ($fatal) { $run.Outcome = "FAILED: $($fatal.Line.Trim())"; break }
                $complete = Select-String -LiteralPath $log -SimpleMatch $completePattern | Select-Object -Last 1
                if ($complete) { $run.Outcome = $complete.Line.Trim(); break }
            }
            if (!$run.Outcome -and $run.Server.HasExited) { $run.Outcome = "FAILED: server exited with code $($run.Server.ExitCode)" }
            if (!$run.Outcome -and ((Get-Date) - $run.Started).TotalSeconds -ge $TimeoutSeconds) { $run.Outcome = "FAILED: no terminal line within $TimeoutSeconds s" }
            if ($run.Outcome) {
                Stop-OwnedProcess $run.Server
                Write-Output "$($run.Label) trials: $($run.Outcome)"
            }
        }
        Start-Sleep -Seconds 2
    }
}
finally {
    foreach ($run in $runs) { Stop-OwnedProcess $run.Server }
}

$failed = $false
foreach ($run in $runs) {
    if ($run.Outcome -like 'FAILED*') { $failed = $true }
    if (!$run.Server) { continue }
    if ($run.Trial -eq 'Survey') {
        if ($run.Outcome -like 'FAILED*') { continue }
        $seabed = Join-Path $run.Session 'seabed.csv'
        Copy-Item -LiteralPath (Join-Path $run.Session "server/profile/CatalinaBoatMixer/$runId/seabed.csv") -Destination $seabed
        Write-Output "Survey: $seabed"
        continue
    }
    if ($lockSearchMax) {
        $limit = Select-String -LiteralPath @($run.Logs | Where-Object { Test-Path -LiteralPath $_ }) -Pattern 'event=lock_limit .*' | Select-Object -Last 1
        if (!$limit) { throw "$($run.Label) trials found no lock limit." }
        Write-Output "$($run.Label) trials: $($limit.Matches[0].Value)"
        continue
    }
    & python (Join-Path $PSScriptRoot 'Summarize-CBM_Trials.py') $run.Session
    if ($LASTEXITCODE -ne 0) { throw "Summarizer failed with exit code $LASTEXITCODE" }
}
if ($failed) { exit 1 }
