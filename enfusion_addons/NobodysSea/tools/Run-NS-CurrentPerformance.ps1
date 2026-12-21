[CmdletBinding()]
param(
    [string]$SettingsPath,
    [ValidateSet("CurrentPerformance","CurrentPopulationPerformance","CurrentSpherePerformance")][string]$Suite = "CurrentPerformance",
    [string]$ServerDirectory,
    [string]$GameDirectory,
    [ValidateRange(0,65535)][int]$Port = 0,
    [ValidateRange(60,600)][int]$TimeoutSeconds = 360,
    [ValidateRange(60,1000)][int]$MaxFps = 240,
    [ValidateRange(30,1000)][int]$ServerMaxFps = 120,
    [long]$ServerAffinityMask = 0,
    [long]$ClientAffinityMask = 0,
    [switch]$AboveNormalPriority,
    [switch]$Probe,
    [ValidateRange(1,10)][int]$NativeStreamingDiameter = 2,
    [ValidateRange(100,1000)][int]$NetworkCellSize = 400,
    [string]$BaselineFile,
    [ValidateRange(640,7680)][int]$Width = 1280,
    [ValidateRange(360,4320)][int]$Height = 720,
    [switch]$ShowClient = $true,
    [string]$SessionDirectory,
    [switch]$WhatIf
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'NS-TestRunner.ps1')
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$authored = (New-NSTestSettings $SettingsPath $Suite).Text
$Quick = [bool][int](Read-NSSetting $authored 'm_bPerfQuick' 0)
$ServerOnly = [bool][int](Read-NSSetting $authored 'm_bPerfServerOnly' 0)
$CapturePilot = [bool][int](Read-NSSetting $authored 'm_bPerfPilot' 0)
$BypassClientCurrent = [bool][int](Read-NSSetting $authored 'm_bPerfBypassClientCurrent' 0)
$ClientPopulation = [int](Read-NSSetting $authored 'm_iPerfClientPopulation' -1)
$StreamingStepMetres = [int](Read-NSSetting $authored 'm_iPerfStreamingStep' 100)
$StreamingStartMetres = [int](Read-NSSetting $authored 'm_iPerfStreamingStart' 2200)
$LayoutRadius = [int](Read-NSSetting $authored 'm_iPerfLayoutRadius' 200)
$ClientCurrentRadius = [int](Read-NSSetting $authored 'm_iPerfClientCurrentRadius' 0)
$CurrentPeriodSteps = [int](Read-NSSetting $authored 'm_iPerfPeriod' 0)
$SettleSeconds = [int](Read-NSSetting $authored 'm_fPerfSettleSeconds' 20)
$SphereClientPhysics = switch ([int](Read-NSSetting $authored 'm_iPerfSphereClientPhysics' 0)) { 1 { 'Simulation' } 2 { 'Collision' } default { '' } }
$Mode = 'Baseline'
$modeFields = [ordered]@{ Tune='m_bPerfTune'; Range='m_bPerfRange'; ClientScript='m_bPerfClientScript'; NativeProxy='m_bPerfNativeProxy'; Population='m_bPerfPopulation'; Streaming='m_bPerfStreaming' }
foreach ($candidate in $modeFields.Keys) { if ([int](Read-NSSetting $authored $modeFields[$candidate] 0)) { $Mode=$candidate } }
$cadence = [regex]::Match($authored, '(?s)m_aPerfCadence\s*\{([^}]*)\}').Groups[1].Value.Trim()
if ($cadence) { $Mode='Cadence' }
if ($Probe) { $Mode='Probe' }
if ($Suite -eq 'CurrentPopulationPerformance' -and $Mode -eq 'Baseline' -and $ClientPopulation -lt 0) { $Mode='Population' }
if ($Suite -eq 'CurrentSpherePerformance' -and $Mode -eq 'Baseline' -and !$SphereClientPhysics) { $Mode='NativeProxy' }
if ($Suite -eq 'CurrentSpherePerformance' -and $Mode -in @('Probe','Tune') -and !$SphereClientPhysics) { $SphereClientPhysics='Simulation' }
if ($Suite -eq 'CurrentSpherePerformance' -and $Mode -eq 'Baseline' -and $SphereClientPhysics) { $Mode='Probe' }
if ($Suite -eq 'CurrentPopulationPerformance' -and $Mode -in @('Probe','Tune') -and $ClientPopulation -lt 0) { $ClientPopulation=333 }
$utf8 = [Text.UTF8Encoding]::new($false)
$addon = $nsAddon
$modsRoot = [IO.Path]::GetFullPath((Join-Path $addon '..'))
$repository = [IO.Path]::GetFullPath((Join-Path $modsRoot '../..'))
$project = Join-Path $nsTestContent 'NobodysSeaTestContent.gproj'
$worldPath = 'Worlds/Testing/NS_OceanTest/NS_OceanTest.ent'
$worldFile = Join-Path $addon $worldPath
$worldLayerFile = Join-Path $nsTestContent 'Prefabs/Testing/Fixtures/NS_CurrentPerformance.et'
$floaterFile = Join-Path $nsTestContent 'Prefabs/Testing/NS_PerformanceHeavySphere.et'
$populationFixture = $Mode -in @('Population','Streaming') -or $ClientPopulation -ge 0
if ($populationFixture) {
    if ($SphereClientPhysics -and $SphereClientPhysics -ne 'Collision') { throw 'Population/streaming tests use the authored collision-only sphere proxies.' }
    if ($ServerOnly -or $ClientCurrentRadius -or $CurrentPeriodSteps) { throw 'Population/streaming tests require a connected client, no client current, and production cadence.' }
    if ($Mode -notin @('Population','Streaming','Baseline','Tune','Probe')) { throw 'Perf Client Population requires Baseline, Tune, or Probe.' }
    if ($Mode -in @('Population','Streaming') -and $ClientPopulation -ge 0) { throw 'Use Baseline, Tune, or Probe for a selected Perf Client Population.' }
    if ($Mode -eq 'Streaming' -and $StreamingStartMetres % $StreamingStepMetres) { throw 'Perf Streaming Start must be a multiple of Perf Streaming Step.' }
    $SphereClientPhysics = 'Collision'
    $LayoutRadius = 500
}
$sphereFixture = $Mode -eq 'NativeProxy' -or !!$SphereClientPhysics
if ($sphereFixture) {
    $Suite = 'CurrentSpherePerformance'
    $worldLayerFile = Join-Path $nsTestContent 'Prefabs/Testing/Fixtures/NS_CurrentSpherePerformance.et'
    $BypassClientCurrent = $true
}
if ($populationFixture) {
    $Suite = 'CurrentPopulationPerformance'
    $worldLayerFile = Join-Path $nsTestContent 'Prefabs/Testing/Fixtures/NS_CurrentPopulationPerformance.et'
}
if ($WhatIf) {
    [pscustomobject]@{ Suite=$Suite; Mode=$Mode; SphereClientPhysics=$SphereClientPhysics; ClientPopulation=$ClientPopulation; LayoutRadius=$LayoutRadius; BypassClientCurrent=[bool]$BypassClientCurrent; MaxFps=$MaxFps; TimeoutSeconds=$TimeoutSeconds }
    return
}
$harnessFile = Join-Path $nsTestContent 'Scripts/Game/Testing/NS_CurrentPerformanceComponent.c'
$cadenceHarnessPath = 'Scripts/Game/Testing/NS_CurrentCadencePerformance.c'
$cadenceHarnessFile = Join-Path $nsTestContent $cadenceHarnessPath
$rangeHarnessFile = Join-Path $nsTestContent 'Scripts/Game/Testing/NS_CurrentRangePerformance.c'
$rangeAnalyzerFile = Join-Path $PSScriptRoot 'Measure-NS-CurrentRange.ps1'
$clientScriptHarnessFile = Join-Path $nsTestContent 'Scripts/Game/Testing/NS_CurrentClientScriptPerformance.c'
$clientScriptAnalyzerFile = Join-Path $PSScriptRoot 'Measure-NS-CurrentClientScript.ps1'
$nativeProxyHarnessFile = Join-Path $nsTestContent 'Scripts/Game/Testing/NS_CurrentNativeProxyPerformance.c'
$nativeProxyAnalyzerFile = Join-Path $PSScriptRoot 'Measure-NS-CurrentNativeProxy.ps1'
$populationHarnessFile = Join-Path $nsTestContent 'Scripts/Game/Testing/NS_CurrentPopulationPerformance.c'
$populationAnalyzerFile = Join-Path $PSScriptRoot 'Measure-NS-CurrentPopulation.ps1'
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
if (!$GameDirectory) { $GameDirectory = (Get-ReforgerInstallation game).install_dir }
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$clientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
foreach ($required in @($project, $worldFile, $worldLayerFile, $floaterFile, $harnessFile, $cadenceHarnessFile, $rangeHarnessFile, $rangeAnalyzerFile, $clientScriptHarnessFile, $clientScriptAnalyzerFile, $nativeProxyHarnessFile, $nativeProxyAnalyzerFile, $populationHarnessFile, $populationAnalyzerFile, $serverExe, (Join-Path $addon 'resourceDatabase.rdb'))) {
    if (!(Test-Path -LiteralPath $required -PathType Leaf)) { throw "Missing: $required. Build the project's resource database in Workbench first if needed." }
}
if (!$ServerOnly -and !(Test-Path -LiteralPath $clientExe -PathType Leaf)) { throw "Missing: $clientExe" }
if ($ServerOnly -and $CapturePilot) { throw 'Perf Pilot requires a client.' }
if ($Mode -notin @('Baseline','Range','ClientScript','NativeProxy','Population','Streaming') -and $Quick) { throw 'Perf Quick requires a full fixture mode.' }
if ($Mode -eq 'Tune' -and !$BaselineFile) { throw 'Perf Tune requires -BaselineFile from a stable full baseline run.' }
if ($Mode -ne 'Tune' -and $BaselineFile) { throw '-BaselineFile is an input for Perf Tune only.' }
if ($ClientCurrentRadius -and $ClientCurrentRadius -ne $LayoutRadius) { throw 'The client current radius must match the observed group radius so exactly 111 of its 333 buoys are eligible.' }
if ($Mode -eq 'Range' -and ($ServerOnly -or $CurrentPeriodSteps -or $ClientCurrentRadius)) { throw 'Range requires a client and the production cadence; it selects its own client current radius per phase.' }
if ($Mode -eq 'ClientScript' -and ($ServerOnly -or $CurrentPeriodSteps -or $ClientCurrentRadius -or $BypassClientCurrent)) { throw 'ClientScript requires a client, the production cadence, and no local current impulses; it selects its own client script bypass phases.' }
if ($Mode -eq 'NativeProxy' -and ($ServerOnly -or $CurrentPeriodSteps -or $ClientCurrentRadius -or $SphereClientPhysics)) { throw 'NativeProxy requires a client and production cadence; it selects both sphere body modes with client current bypassed.' }
if ($SphereClientPhysics -and !$populationFixture -and $Mode -notin @('Tune','Probe')) { throw 'Perf Sphere Client Physics selects one native sphere mode for Tune or Probe.' }
if ($BypassClientCurrent -and ((!$populationFixture -and $Mode -notin @('Tune','Probe','NativeProxy')) -or $ServerOnly -or $ClientCurrentRadius)) { throw 'Perf Bypass Client Current requires a connected client, no client impulses, and a supported isolation mode.' }
if ($Mode -in @('Baseline','Cadence') -and $ClientCurrentRadius) { throw 'Baseline and Cadence use server-only current. Use Range for the client-current comparison, or Tune/Probe for a selected client current radius.' }
if ($ServerOnly -and $ClientCurrentRadius) { throw 'Perf Client Current Radius requires a connected client.' }
$cadencePlan = @()
$cadenceValues = @()
if ($Mode -eq 'Cadence') {
    if ($CurrentPeriodSteps) { throw 'Use Perf Cadence for a sweep, or Perf Period for a single Baseline/Tune/Probe run.' }
    $cadenceValues = @($cadence -split '\s+' | ForEach-Object { [int]$_ })
    if (@($cadenceValues | Where-Object { $_ -lt 1 -or $_ -gt 60 }).Count) { throw 'Cadences must be between 1 and 60 physics steps.' }
    $cadencePlan = @(0,16) + @($cadenceValues | Where-Object { $_ -ne 16 }) + @(16,0)
}
$Port = Get-NSFreePort $Port

$projectText = Get-Content -LiteralPath $project -Raw
$projectId = [regex]::Match($projectText, 'ID "([^"]+)"').Groups[1].Value
$projectGuid = [regex]::Match($projectText, 'GUID "([0-9A-Fa-f]{16})"').Groups[1].Value
if ($projectId -ne 'NobodysSeaTestContent' -or !$projectGuid) { throw "Unexpected project identity in $project" }
$world = '$NobodysSea:' + $worldPath
$dependencies = [regex]::Match($projectText, '(?s)Dependencies \{(.*?)\}').Groups[1].Value
$addonGuids = @($projectGuid) + @([regex]::Matches($dependencies, '"([0-9A-Fa-f]{16})"') | ForEach-Object { $_.Groups[1].Value })
$addonGuids = (@($addonGuids | Where-Object { $_ -ne '58D0FB3206B6F859' } | Select-Object -Unique)) -join ','

$logPattern = 'NS_TEST|NS_SCENE_PERF|SCRIPT\s+\(F\)|Can.t compile|Virtual Machine Exception|Unable to initialize the game|Unable to start replication|ReplicationError|RplLayoutError|Assertion failed|ENGINE\s+\(F\)'
function Get-PhaseMetric([string[]]$Lines, [string]$Event, [int]$Phase, [string]$Metric, [switch]$AllowNegative) {
    foreach ($line in $Lines) {
        if ($line -notmatch "NS_SCENE_PERF(?:_CLIENT)? event=$Event phase=$Phase(?:\s|$)") { continue }
        $found = [regex]::Match($line, "(?:^|\s)$Metric=(?<value>[-+]?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?)")
        if ($found.Success) {
            $number = [double]::Parse($found.Groups['value'].Value, [Globalization.CultureInfo]::InvariantCulture)
            if ($AllowNegative -or $number -ge 0) { return $number }
        }
    }
    throw "Missing usable $Metric for $Event phase $Phase. See the session logs."
}
function Get-PercentChange([double]$From, [double]$To) {
    if ($From -le 0) { throw 'Cannot compare a zero or negative frame time.' }
    return 100 * ($To - $From) / $From
}
function Get-MetricSeries([string[]]$Lines, [string]$Event, [string]$Metric, [int]$Count) {
    for ($phase = 0; $phase -lt $Count; $phase++) {
        Get-PhaseMetric -Lines $Lines -Event $Event -Phase $phase -Metric $Metric -AllowNegative:($Metric -eq 'mean_dx_m')
    }
}
function New-ComparisonEntry([string]$Name, [double]$BaselineOff, [double]$BaselineOn,
    [double]$TuneOff, [double]$TuneOn) {
    $baselineDelta = Get-PercentChange $BaselineOff $BaselineOn
    $tuneDelta = Get-PercentChange $TuneOff $TuneOn
    return [ordered]@{
        metric = $Name
        baselineOffMs = $BaselineOff
        baselineOnMs = $BaselineOn
        tuneOffMs = $TuneOff
        tuneOnMs = $TuneOn
        baselineCurrentDeltaPct = $baselineDelta
        tuneCurrentDeltaPct = $tuneDelta
        changePercentagePoints = $tuneDelta - $baselineDelta
        baselineOffToTuneOffPct = (Get-PercentChange $BaselineOff $TuneOff)
        baselineOnToTuneOnPct = (Get-PercentChange $BaselineOn $TuneOn)
    }
}
function Get-IdentityHash([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}
function Get-ForeignArmaProcesses([int[]]$OwnedIds) {
    return @(Get-Process -Name 'ArmaReforger*' -ErrorAction SilentlyContinue |
        Where-Object { $_.ProcessName -notlike '*CrashReporter*' -and $_.Id -notin $OwnedIds } |
        ForEach-Object { "$($_.ProcessName):$($_.Id)" })
}
function Get-ModeSettings([string]$RunMode, [string]$Physics, [int]$Population, [int[]]$Cadence = @()) {
    return @{
        m_bPerfTune=($RunMode -ne 'Baseline'); m_aPerfCadence=$Cadence; m_bPerfRange=($RunMode -eq 'Range')
        m_bPerfClientScript=($RunMode -eq 'ClientScript'); m_bPerfNativeProxy=($RunMode -eq 'NativeProxy')
        m_bPerfPopulation=($RunMode -eq 'Population'); m_bPerfStreaming=($RunMode -eq 'Streaming')
        m_iPerfSphereClientPhysics=[array]::IndexOf(@('', 'Simulation', 'Collision'), $Physics); m_iPerfClientPopulation=$Population
    }
}
function Write-TuneCommand([string]$Name, [hashtable]$Settings, [string]$Baseline, [int]$Timeout) {
    $settingsFile = Join-Path $session "tune-$Name.conf"
    $text = $testSettings.Text
    foreach ($key in $Settings.Keys) { $text = Set-NSSetting $text $key (ConvertTo-NSConfigValue $Settings[$key]) }
    [IO.File]::WriteAllText($settingsFile, $text, $utf8)
    $command = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $PSScriptRoot 'Run-NS-CurrentPerformance.ps1')`" -Suite $Suite -SettingsPath `"$settingsFile`" -BaselineFile `"$Baseline`" -Width $Width -Height $Height -MaxFps $MaxFps -ServerMaxFps $ServerMaxFps -ServerAffinityMask $ServerAffinityMask -ClientAffinityMask $ClientAffinityMask -NativeStreamingDiameter $NativeStreamingDiameter -NetworkCellSize $NetworkCellSize -TimeoutSeconds $Timeout"
    if ($AboveNormalPriority) { $command += ' -AboveNormalPriority' }
    [IO.File]::WriteAllText((Join-Path $session "tune-$Name.txt"), $command + [Environment]::NewLine, $utf8)
}
function Select-PhaseMetrics($Metrics, [int[]]$Indices) {
    $selected = [ordered]@{}
    foreach ($key in $Metrics.Keys) { $selected[$key] = @(if ($Metrics[$key].Count) { $Indices | ForEach-Object { $Metrics[$key][$_] } }) }
    return $selected
}
function Set-DriftStability($Quality) {
    foreach ($key in @($Quality.Keys)) { if ($key.EndsWith('DriftPct') -and $Quality[$key] -gt 10) { $Quality.stable = $false } }
}

$clientExeHash = ''
if (!$ServerOnly) { $clientExeHash = Get-IdentityHash $clientExe }
$identity = [ordered]@{
    world = $world
    bodies = 999
    serverOnly = [bool]$ServerOnly
    width = $Width
    height = $Height
    maxFps = $MaxFps
    serverMaxFps = $ServerMaxFps
    serverAffinityMask = $ServerAffinityMask
    clientAffinityMask = $ClientAffinityMask
    aboveNormalPriority = [bool]$AboveNormalPriority
    settleSeconds = $SettleSeconds
    fixtureRevision = 'three-groups-client-current-v1'
    layoutRadius = $LayoutRadius
    groupCount = 3
    groupBodyCount = 333
    groupSpacingMetres = 2000
    groupOuterRadiusMetres = 600
    clientCurrentEligibleCount = 111
    nativeStreamingDiameter = $NativeStreamingDiameter
    networkCellSize = $NetworkCellSize
    rangeHarnessSha256 = (Get-IdentityHash $rangeHarnessFile)
    rangeAnalyzerSha256 = (Get-IdentityHash $rangeAnalyzerFile)
    clientScriptHarnessSha256 = (Get-IdentityHash $clientScriptHarnessFile)
    clientScriptAnalyzerSha256 = (Get-IdentityHash $clientScriptAnalyzerFile)
    projectSha256 = (Get-IdentityHash $project)
    worldSha256 = (Get-IdentityHash $worldFile)
    layerSha256 = (Get-IdentityHash $worldLayerFile)
    floaterSha256 = (Get-IdentityHash $floaterFile)
    harnessSha256 = (Get-IdentityHash $harnessFile)
    serverExeSha256 = (Get-IdentityHash $serverExe)
    clientExeSha256 = $clientExeHash
}
if ($sphereFixture) {
    $identity.fixtureRevision = 'three-groups-heavy-sphere-native-proxy-v1'
    $identity.clientPhysicsMode = $SphereClientPhysics
    if ($Mode -eq 'NativeProxy') { $identity.clientPhysicsMode = 'Mixed' }
    $identity.nativeProxyHarnessSha256 = Get-IdentityHash $nativeProxyHarnessFile
    $identity.nativeProxyAnalyzerSha256 = Get-IdentityHash $nativeProxyAnalyzerFile
    $assetFiles = @(
        'Prefabs/Props/NS_BeachBall.et', 'Prefabs/Props/NS_HeavyFloatSphere.et',
        'Scripts/Game/NS_FloatingSphereComponent.c', 'Scripts/Game/NS_BeachBallComponent.c',
        'Assets/Props/FloatingSpheres/NS_HeavyFloatSphere.xob'
    ) + @(Get-ChildItem -LiteralPath (Join-Path $addon 'Assets/Props/FloatingSpheres/Data') -Filter '*.emat' -File | ForEach-Object { $_.FullName.Substring($addon.Length + 1).Replace('\', '/') })
    $identity.sphereAssetFingerprints = (@($assetFiles | Sort-Object | ForEach-Object { $_ + ':' + (Get-IdentityHash (Join-Path $addon $_)) }) -join '|')
}
if ($populationFixture) {
    $identity.fixtureRevision = 'variable-client-population-spheres-v1'
    $identity.clientPopulation = $ClientPopulation
    $identity.populationHarnessSha256 = Get-IdentityHash $populationHarnessFile
    $identity.populationAnalyzerSha256 = Get-IdentityHash $populationAnalyzerFile
    $identity.streamingStepMetres = $StreamingStepMetres
    $identity.streamingStartMetres = $StreamingStartMetres
    $identity.clientCurrentEligibleCount = 0
    $identity.groupBodyCount = 'variable; 999 total'
}
$runOptions = [ordered]@{
    mode = $Mode
    clientCurrentRadiusMetres = $ClientCurrentRadius
    bypassClientCurrent = [bool]$BypassClientCurrent
    currentPeriodSteps = $CurrentPeriodSteps
    sphereClientPhysics = $SphereClientPhysics
    clientPopulation = $ClientPopulation
}
$scriptSources = @(Get-ChildItem -LiteralPath (Join-Path $addon 'Scripts'), (Join-Path $nsTestContent 'Scripts') -Recurse -File -Filter '*.c' |
    Sort-Object FullName | ForEach-Object {
        [ordered]@{
            path = $_.FullName.Substring($modsRoot.Length + 1).Replace('\', '/')
            sha256 = (Get-IdentityHash $_.FullName)
        }
    })
$reference = $null
$referencePath = ''
if ($Mode -eq 'Tune') {
    $referencePath = [IO.Path]::GetFullPath($BaselineFile)
    if (!(Test-Path -LiteralPath $referencePath -PathType Leaf)) { throw "Baseline file missing: $referencePath" }
    $reference = Get-Content -LiteralPath $referencePath -Raw | ConvertFrom-Json
    if ($reference.schemaVersion -ne 1 -or $reference.kind -ne 'NS_CurrentPerformanceBaseline' -or !$reference.quality.stable) {
        throw "The baseline is missing, incompatible, or marked unstable: $referencePath"
    }
    foreach ($key in $identity.Keys) {
        $expected = $reference.identity.PSObject.Properties[$key]
        if (!$expected -or [string]$expected.Value -cne [string]$identity[$key]) {
            throw "Baseline mismatch for $key. Establish a new baseline with the intended scene and settings."
        }
    }
    $referenceCadenceHarness = @($reference.scriptSources | Where-Object { $_.path -eq $cadenceHarnessPath })
    if ($referenceCadenceHarness.Count -ne 1 -or $referenceCadenceHarness[0].sha256 -cne (Get-IdentityHash $cadenceHarnessFile)) {
        throw 'Baseline mismatch for the cadence measurement harness. Establish a new baseline with the intended measurement code.'
    }
}
$foreignProcesses = @(Get-ForeignArmaProcesses @())
if ($foreignProcesses.Count) {
    throw "Another Arma Reforger or Workbench process is active: $($foreignProcesses -join ', '). Wait for it to finish before benchmarking."
}

if (!$SessionDirectory) {
    $runId = 'ns-current-performance-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + ([guid]::NewGuid().ToString('N').Substring(0, 6))
    $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) "NSCurrentPerformance/$runId"
}
$session = [IO.Path]::GetFullPath($SessionDirectory)
if ($session.StartsWith($repository.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'SessionDirectory must be outside the repository.'
}
if ((Test-Path -LiteralPath $session) -and @(Get-ChildItem -LiteralPath $session -Force).Count) {
    throw 'SessionDirectory must be new or empty so prior logs and baselines cannot affect this run.'
}
$serverProfile = Join-Path $session 'server'
$clientProfile = Join-Path $session 'client'
$graphicsConfig = Join-Path $session 'graphics.conf'
$serverLogs = Join-Path $serverProfile 'logs/ns-current-performance'
$clientLogs = Join-Path $clientProfile 'logs/ns-current-performance'
New-Item -ItemType Directory -Force -Path $serverProfile | Out-Null
if (!$ServerOnly) { New-Item -ItemType Directory -Force -Path $clientProfile | Out-Null }
if (!$ServerOnly) {
    $graphics = "EngineUserSettings {`r`n VideoUserSettings VideoUserSettings {`r`n  ScreenWidth $Width`r`n  ScreenHeight $Height`r`n  ResolutionScale 1`r`n  Vsync 0`r`n  FsrEnabled 0`r`n }`r`n}`r`n"
    [IO.File]::WriteAllText($graphicsConfig, $graphics, $utf8)
}

$serverArgs = @('-gproj', (Quote-NSArgument $project), '-addons', $addonGuids,
    '-addonsDir', (Quote-NSArgument "$ServerDirectory/addons,$modsRoot"),
    '-server', $world, '-addr', "127.0.0.1:$Port", '-profile', (Quote-NSArgument $serverProfile),
    '-logsDir', 'ns-current-performance', '-maxFPS', "$ServerMaxFps", '-noBackend', '-noThrow',
    '-disableCrashReporter', '-noPause', '-noSound')
$serverArgs += @('-nds', "$NativeStreamingDiameter", '-nwkResolution', "$NetworkCellSize")
$clientArgs = @('-gproj', (Quote-NSArgument $project), '-addons', $addonGuids,
    '-addonsDir', (Quote-NSArgument "$GameDirectory/addons,$modsRoot"),
    '-client', "127.0.0.1:$Port", '-profile', (Quote-NSArgument $clientProfile),
    '-logsDir', 'ns-current-performance', '-maxFPS', "$MaxFps", '-noBackend', '-noThrow',
    '-disableCrashReporter', '-noPause', '-noSound', '-cfg', (Quote-NSArgument $graphicsConfig), '-forceUpdate', '-noFocus')
$clientArgs += @('-nds', "$NativeStreamingDiameter", '-nwkResolution', "$NetworkCellSize")
$testSettings = New-NSTestSettings $SettingsPath $Suite (Get-ModeSettings $Mode $SphereClientPhysics $ClientPopulation $cadenceValues)
Write-NSProfileSettings $serverProfile $testSettings.Text
if (!$ServerOnly) { Write-NSProfileSettings $clientProfile $testSettings.Text }
$fatalPattern = 'NS_TEST event=error|NS_SCENE_PERF event=error'

Write-Output "session: $session"
Write-Output "world: $world"
Write-Output "mode: $Mode; host: $(if ($ServerOnly) { 'server only' } else { 'server plus client' }); bodies: 999; quick: $Quick; cap_fps: $MaxFps; resolution: ${Width}x${Height}"
$server = $null
$client = $null
$outcome = 'FAILED: timeout'
$begin = Get-Date
try {
    $server = Start-Process -FilePath $serverExe -ArgumentList $serverArgs -WorkingDirectory $repository -WindowStyle Hidden -PassThru
    if ($ServerAffinityMask) { $server.ProcessorAffinity = [IntPtr]$ServerAffinityMask }
    if ($AboveNormalPriority) { $server.PriorityClass = 'AboveNormal' }
    Write-Output "server PID: $($server.Id)"
    $deadline = $begin.AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        $ownedIds = @($server.Id)
        if ($client) { $ownedIds += $client.Id }
        $foreignProcesses = @(Get-ForeignArmaProcesses $ownedIds)
        if ($foreignProcesses.Count) {
            $outcome = "FAILED: another Arma Reforger or Workbench process appeared: $($foreignProcesses -join ', ')"
            break
        }
        $serverLines = @(Get-NSLogs $serverLogs $logPattern)
        $clientLines = @(Get-NSLogs $clientLogs $logPattern)
        $serverText = $serverLines -join "`n"
        $clientText = $clientLines -join "`n"
        if ($serverText -match $fatalPattern -or $clientText -match $fatalPattern) {
            $outcome = 'FAILED: trial error logged'
            break
        }
        if (!$ServerOnly -and !$client -and $serverText -match 'NS_SCENE_PERF event=bodies_ready') {
            if ($ShowClient) {
                $client = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -PassThru
            } else {
                $client = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -WindowStyle Hidden -PassThru
            }
            Write-Output "client PID: $($client.Id)"
            if ($ClientAffinityMask) { $client.ProcessorAffinity = [IntPtr]$ClientAffinityMask }
            if ($AboveNormalPriority) { $client.PriorityClass = 'AboveNormal' }
        }
        if ($serverText -match 'NS_SCENE_PERF event=complete' -and
            ($ServerOnly -or $clientText -match 'NS_SCENE_PERF_CLIENT event=complete')) {
            $outcome = 'COMPLETE'
            break
        }
        if ($client) {
            $client.Refresh()
            if ($client.HasExited) { $outcome = "FAILED: client exit $($client.ExitCode)"; break }
        }
        $server.Refresh()
        if ($server.HasExited) { $outcome = "FAILED: server exit $($server.ExitCode)"; break }
        Start-Sleep -Seconds 1
    }
}
finally {
    try { Stop-NSOwnedProcess $client @($project, "127.0.0.1:$Port", $clientProfile) }
    finally { Stop-NSOwnedProcess $server @($project, $world, $serverProfile) }
}
$serverLines = @(Get-NSLogs $serverLogs $logPattern)
$clientLines = @(Get-NSLogs $clientLogs $logPattern)
$summaryFile = Join-Path $session 'summary.txt'
$analysisLines = @()
$analysisFile = ''
if ($outcome -eq 'COMPLETE' -and !$Quick) {
    try {
        $phaseCount = if ($Mode -eq 'Baseline') { 4 } else { 2 }
        if ($Mode -eq 'Cadence') { $phaseCount = $cadencePlan.Count }
        if ($Mode -in @('Range','ClientScript')) { $phaseCount = 6 }
        if ($Mode -eq 'NativeProxy') { $phaseCount = 8 }
        if ($Mode -eq 'Population') { $phaseCount = 12 }
        if ($Mode -eq 'Streaming') { $phaseCount = 2 * ($StreamingStartMetres / $StreamingStepMetres) + 1 }
        $serverFrame = @(Get-MetricSeries $serverLines 'server_timing' 'frame_p50' $phaseCount)
        $serverSimulation = @(Get-MetricSeries $serverLines 'server_timing' 'sim_p50' $phaseCount)
        $serverFrameCounts = @(Get-MetricSeries $serverLines 'server_phase' 'profile_frames' $phaseCount)
        $wetBodies = @(Get-MetricSeries $serverLines 'server_phase' 'wet' $phaseCount)
        $rosterBodies = @(Get-MetricSeries $serverLines 'server_phase' 'roster' $phaseCount)
        $impulses = @(Get-MetricSeries $serverLines 'server_phase' 'impulses' $phaseCount)
        for ($phase = 0; $phase -lt $phaseCount; $phase++) {
            $currentOn = $phase -eq 1 -or ($Mode -eq 'Baseline' -and $phase -eq 2)
            if ($Mode -eq 'Cadence') { $currentOn = $cadencePlan[$phase] -gt 0 }
            if ($Mode -in @('Range','ClientScript')) { $currentOn = $phase -gt 0 -and $phase -lt 5 }
            if ($Mode -eq 'NativeProxy') { $currentOn = $phase -in @(1,2,5,6) }
            if ($Mode -eq 'Population') { $currentOn = $phase -in @(1,3,5,6,8,10) }
            if ($Mode -eq 'Streaming') { $currentOn = $true }
            if ($serverFrameCounts[$phase] -lt 30) { throw "Phase $phase had too few server profile frames." }
            if ($wetBodies[$phase] -ne 999 -or $rosterBodies[$phase] -ne 999) {
                throw "Phase $phase did not retain all 999 wet bodies in the current roster."
            }
            if (($currentOn -and $impulses[$phase] -le 0) -or (!$currentOn -and $impulses[$phase] -ne 0)) {
                throw "Phase $phase had an unexpected current impulse count."
            }
        }
        $clientFrame = @()
        $clientRender = @()
        $clientSimulation = @()
        $clientFrameCounts = @()
        if (!$ServerOnly) {
            $clientFrame = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p50' $phaseCount)
            $clientRender = @(Get-MetricSeries $clientLines 'client_timing' 'render_p50' $phaseCount)
            $clientSimulation = @(Get-MetricSeries $clientLines 'client_sim' 'sim_p50' $phaseCount)
            $clientFrameCounts = @(Get-MetricSeries $clientLines 'client_phase' 'profile_frames' $phaseCount)
            $clientCamera = @(Get-MetricSeries $clientLines 'client_phase' 'camera' $phaseCount)
            for ($phase = 0; $phase -lt $phaseCount; $phase++) {
                if ($clientFrameCounts[$phase] -lt 30 -or $clientCamera[$phase] -ne 1) {
                    throw "Phase $phase had too few client profile frames or no fixed camera."
                }
            }
        }
        $metrics = [ordered]@{
            serverFrameP50Ms = $serverFrame
            serverSimulationP50Ms = $serverSimulation
            serverProfileFrames = $serverFrameCounts
            wetBodies = $wetBodies
            rosterBodies = $rosterBodies
            impulses = $impulses
            clientFrameP50Ms = $clientFrame
            clientRenderP50Ms = $clientRender
            clientSimulationP50Ms = $clientSimulation
            clientProfileFrames = $clientFrameCounts
        }
        if ($Mode -eq 'Cadence' -or $CurrentPeriodSteps) {
            $metrics.currentPeriodSteps = @(Get-MetricSeries $serverLines 'server_cadence' 'actual_steps' $phaseCount)
            $metrics.physicsStepSeconds = @(Get-MetricSeries $serverLines 'server_cadence' 'step_s' $phaseCount)
            $metrics.peakPushMps = @(Get-MetricSeries $serverLines 'server_cadence' 'peak_push_mps' $phaseCount)
            $metrics.meanTravelMetres = @(Get-MetricSeries $serverLines 'server_cadence' 'mean_dx_m' $phaseCount)
            $metrics.clientFrameP95Ms = @()
            $metrics.clientFrameP99Ms = @()
            if (!$ServerOnly) {
                $metrics.clientFrameP95Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p95' $phaseCount)
                $metrics.clientFrameP99Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p99' $phaseCount)
            }
        }
        if ($populationFixture) {
            . $clientScriptAnalyzerFile
            . $populationAnalyzerFile
        } else {
            . $rangeAnalyzerFile
            if ($Mode -eq 'ClientScript' -or $BypassClientCurrent) { . $clientScriptAnalyzerFile }
        }
        if ($Mode -eq 'NativeProxy') { . $nativeProxyAnalyzerFile }
        if ($Mode -eq 'Cadence') {
            $last = $phaseCount - 1
            $lastReference = $last - 1
            $serverOffDrift = [math]::Abs((Get-PercentChange $serverFrame[0] $serverFrame[$last]))
            $serverReferenceDrift = [math]::Abs((Get-PercentChange $serverFrame[1] $serverFrame[$lastReference]))
            $clientOffDrift = 0.0
            $clientReferenceDrift = 0.0
            if (!$ServerOnly) {
                $clientOffDrift = [math]::Abs((Get-PercentChange $clientFrame[0] $clientFrame[$last]))
                $clientReferenceDrift = [math]::Abs((Get-PercentChange $clientFrame[1] $clientFrame[$lastReference]))
            }
            $stable = $serverOffDrift -le 10 -and $serverReferenceDrift -le 10 -and $clientOffDrift -le 10 -and $clientReferenceDrift -le 10
            $quality = [ordered]@{
                stable = $stable; maxDriftPct = 10
                serverOffDriftPct = $serverOffDrift; serverReferenceDriftPct = $serverReferenceDrift
                clientOffDriftPct = $clientOffDrift; clientReferenceDriftPct = $clientReferenceDrift
            }
            $rows = @(for ($phase = 0; $phase -lt $phaseCount; $phase++) {
                if ($metrics.currentPeriodSteps[$phase] -ne $cadencePlan[$phase]) { throw "Phase $phase did not run its requested cadence." }
                $clientMs = $null; $clientFps = $null; $clientP95 = $null; $clientP99 = $null
                if (!$ServerOnly) {
                    $clientMs = $clientFrame[$phase]; $clientFps = 1000 / $clientMs
                    $clientP95 = $metrics.clientFrameP95Ms[$phase]; $clientP99 = $metrics.clientFrameP99Ms[$phase]
                }
                [pscustomobject][ordered]@{
                    phase = $phase; steps = $cadencePlan[$phase]
                    intervalSeconds = $cadencePlan[$phase] * $metrics.physicsStepSeconds[$phase]
                    clientFrameMs = $clientMs; clientFps = $clientFps; clientP95Ms = $clientP95; clientP99Ms = $clientP99
                    serverSimulationMs = $serverSimulation[$phase]
                    impulses = $impulses[$phase]; peakPushMps = $metrics.peakPushMps[$phase]
                    meanTravelMetres = $metrics.meanTravelMetres[$phase]
                }
            })
            $analysisFile = Join-Path $session 'cadence.json'
            $record = [ordered]@{
                schemaVersion = 1; kind = 'NS_CurrentCadenceSweep'; createdUtc = (Get-Date).ToUniversalTime().ToString('o')
                summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources
                runOptions = $runOptions
                planSteps = $cadencePlan; warmupSeconds = 10; sampleSeconds = 15
                pushPolicy = 'Production drag push; only the period changes'
                metrics = $metrics; quality = $quality; rows = $rows
            }
            [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
            $rows | Export-Csv -LiteralPath (Join-Path $session 'cadence.csv') -NoTypeInformation -Encoding UTF8
            $analysisLines += "measurement_file: $analysisFile"
            $analysisLines += "measurement_stable: $stable; server_off_drift_pct: $([math]::Round($serverOffDrift, 2)); client_off_drift_pct: $([math]::Round($clientOffDrift, 2)); reference_drift_pct: $([math]::Round($clientReferenceDrift, 2))"
            $referenceIndices = @(0,1,$lastReference,$last)
            $baseline = [ordered]@{
                schemaVersion = 1; kind = 'NS_CurrentPerformanceBaseline'; createdUtc = $record.createdUtc
                summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources
                sourceSweep = $analysisFile; sourcePhases = $referenceIndices; warmupSeconds = 10; sampleSeconds = 15
                metrics = (Select-PhaseMetrics $metrics $referenceIndices); quality = $quality
            }
            $baselineName = if ($stable) { 'baseline.json' } else { 'baseline-candidate.json' }
            $savedBaseline = Join-Path $session $baselineName
            [IO.File]::WriteAllText($savedBaseline, ($baseline | ConvertTo-Json -Depth 8), $utf8)
            $analysisLines += "baseline_file: $savedBaseline"
            if (!$stable) { $outcome = 'FAILED: cadence sweep controls or repeated reference drifted more than 10 percent' }
        } elseif ($Mode -eq 'Baseline' -and !$populationFixture) {
            $serverDrift = [math]::Abs((Get-PercentChange $serverFrame[0] $serverFrame[3]))
            $clientDrift = 0.0
            if (!$ServerOnly) { $clientDrift = [math]::Abs((Get-PercentChange $clientFrame[0] $clientFrame[3])) }
            $stable = $serverDrift -le 10 -and ($ServerOnly -or $clientDrift -le 10)
            $clientDriftValue = $null
            if (!$ServerOnly) { $clientDriftValue = $clientDrift }
            $record = [ordered]@{
                schemaVersion = 1
                kind = 'NS_CurrentPerformanceBaseline'
                createdUtc = (Get-Date).ToUniversalTime().ToString('o')
                summaryFile = $summaryFile
                identity = $identity
                scriptSources = $scriptSources
                runOptions = $runOptions
                metrics = $metrics
                quality = [ordered]@{
                    stable = $stable
                    maxOffDriftPct = 10
                    serverOffDriftPct = $serverDrift
                    clientOffDriftPct = $clientDriftValue
                }
            }
            if ($stable) {
                $analysisFile = Join-Path $session 'baseline.json'
            } else {
                $analysisFile = Join-Path $session 'baseline-candidate.json'
            }
            [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
            $analysisLines += "baseline_file: $analysisFile"
            $analysisLines += "baseline_stable: $stable; server_off_drift_pct: $([math]::Round($serverDrift, 2)); client_off_drift_pct: $([math]::Round($clientDrift, 2))"
            if (!$stable) { $outcome = 'FAILED: baseline off phases drifted more than 10 percent' }
        } elseif ($Mode -eq 'Probe') {
            $analysisFile = Join-Path $session 'measurement.json'
            $measurement = [ordered]@{
                schemaVersion = 1
                kind = 'NS_CurrentPerformanceProbe'
                createdUtc = (Get-Date).ToUniversalTime().ToString('o')
                summaryFile = $summaryFile
                identity = $identity
                scriptSources = $scriptSources
                runOptions = $runOptions
                metrics = $metrics
            }
            [IO.File]::WriteAllText($analysisFile, ($measurement | ConvertTo-Json -Depth 8), $utf8)
            $analysisLines += "measurement_file: $analysisFile"
            $analysisLines += 'measurement_note: short diagnostic only; no baseline stability or cross-run comparability claim'
        } elseif ($Mode -eq 'Tune') {
            $baselineMetrics = $reference.metrics
            $entries = @(
                (New-ComparisonEntry 'server_frame' (($baselineMetrics.serverFrameP50Ms[0] + $baselineMetrics.serverFrameP50Ms[3]) / 2) (($baselineMetrics.serverFrameP50Ms[1] + $baselineMetrics.serverFrameP50Ms[2]) / 2) $serverFrame[0] $serverFrame[1]),
                (New-ComparisonEntry 'server_simulation' (($baselineMetrics.serverSimulationP50Ms[0] + $baselineMetrics.serverSimulationP50Ms[3]) / 2) (($baselineMetrics.serverSimulationP50Ms[1] + $baselineMetrics.serverSimulationP50Ms[2]) / 2) $serverSimulation[0] $serverSimulation[1])
            )
            if (!$ServerOnly) {
                $entries += New-ComparisonEntry 'client_frame' (($baselineMetrics.clientFrameP50Ms[0] + $baselineMetrics.clientFrameP50Ms[3]) / 2) (($baselineMetrics.clientFrameP50Ms[1] + $baselineMetrics.clientFrameP50Ms[2]) / 2) $clientFrame[0] $clientFrame[1]
                $entries += New-ComparisonEntry 'client_render' (($baselineMetrics.clientRenderP50Ms[0] + $baselineMetrics.clientRenderP50Ms[3]) / 2) (($baselineMetrics.clientRenderP50Ms[1] + $baselineMetrics.clientRenderP50Ms[2]) / 2) $clientRender[0] $clientRender[1]
                $entries += New-ComparisonEntry 'client_simulation' (($baselineMetrics.clientSimulationP50Ms[0] + $baselineMetrics.clientSimulationP50Ms[3]) / 2) (($baselineMetrics.clientSimulationP50Ms[1] + $baselineMetrics.clientSimulationP50Ms[2]) / 2) $clientSimulation[0] $clientSimulation[1]
            }
            $environmentStable = [math]::Abs($entries[0].baselineOffToTuneOffPct) -le 10
            if (!$ServerOnly) { $environmentStable = $environmentStable -and [math]::Abs($entries[2].baselineOffToTuneOffPct) -le 10 }
            $comparison = [ordered]@{
                schemaVersion = 1
                kind = 'NS_CurrentPerformanceComparison'
                createdUtc = (Get-Date).ToUniversalTime().ToString('o')
                baselineFile = $referencePath
                summaryFile = $summaryFile
                identity = $identity
                scriptSources = $scriptSources
                runOptions = $runOptions
                metrics = $metrics
                environmentComparable = $environmentStable
                maxBaselineOffShiftPct = 10
                comparisons = $entries
            }
            $analysisFile = Join-Path $session 'comparison.json'
            [IO.File]::WriteAllText($analysisFile, ($comparison | ConvertTo-Json -Depth 8), $utf8)
            $analysisLines += "baseline_file: $referencePath"
            $analysisLines += "comparison_file: $analysisFile"
            $analysisLines += "environment_comparable: $environmentStable"
            foreach ($entry in $entries) {
                $analysisLines += "compare $($entry.metric): on_shift_pct=$([math]::Round($entry.baselineOnToTuneOnPct, 2)) baseline_delta_pct=$([math]::Round($entry.baselineCurrentDeltaPct, 2)) tune_delta_pct=$([math]::Round($entry.tuneCurrentDeltaPct, 2)) change_percentage_points=$([math]::Round($entry.changePercentagePoints, 2)) off_shift_pct=$([math]::Round($entry.baselineOffToTuneOffPct, 2))"
            }
            if (!$environmentStable) { $outcome = 'FAILED: off-phase timing shifted more than 10 percent from the baseline; comparison is inconclusive' }
        }
    } catch {
        $outcome = "FAILED: could not analyze phase timings: $($_.Exception.Message)"
    }
}
$summary = @("world: $world", "duration_s: $([math]::Round(((Get-Date) - $begin).TotalSeconds, 2))",
    "run_mode: $Mode", "host_mode: $(if ($ServerOnly) { 'server only' } else { 'server plus client' })", "bodies: 999", "quick: $Quick",
    "current_period_steps_override: $CurrentPeriodSteps", "cadence_plan_steps: $($cadencePlan -join ',')",
    "observed_group_radius_m: $LayoutRadius", "client_current_radius_m: $ClientCurrentRadius",
    "sphere_client_physics: $SphereClientPhysics", "bypass_client_current: $BypassClientCurrent",
    "native_streaming_diameter_cells: $NativeStreamingDiameter", "network_cell_size_m: $NetworkCellSize",
    "cap_fps: $MaxFps", "server_cap_fps: $ServerMaxFps", "resolution: ${Width}x${Height}", "pilot_capture: $CapturePilot", "outcome: $outcome",
    "client_settle_seconds: $SettleSeconds",
    "server_logs: $serverLogs", "client_logs: $clientLogs", "graphics_config: $graphicsConfig")
$summary += $analysisLines
$summary += @($serverLines | Where-Object { $_ -match 'NS_SCENE_PERF|SCRIPT\s+\(F\)' } | ForEach-Object { "server: $_" })
$summary += @($clientLines | Where-Object { $_ -match 'NS_SCENE_PERF|SCRIPT\s+\(F\)' } | ForEach-Object { "client: $_" })
[IO.File]::WriteAllLines($summaryFile, [string[]]$summary, $utf8)
$summary | Where-Object { $_ -match 'NS_SCENE_PERF.*(event=(server_phase|server_timing|client_phase|client_timing|client_sim|complete|error))|^outcome:|^baseline_|^comparison_|^measurement_|^environment_|^compare ' } | Write-Output
Write-Output "summary: $summaryFile"
if ($outcome -ne 'COMPLETE') { exit 1 }
