[CmdletBinding()]
param(
    # Boat whose check runs: the name of its config, tools/boats/<Boat>.json.
    [Parameter(Mandatory = $true)][string]$Boat,
    [ValidateSet('beach', 'deck', 'helm', 'spawnpoint', 'heli-load', 'spring-scale', 'shots', 'flooding', 'flood-override', 'overtopping', 'held-wreck', 'engine-flood', 'hull-flood', 'damage', 'fuel', 'runway', 'compass', 'movement', 'reverse-key', 'wheel-frame', 'deck-frame', 'deck-drive', 'deck-lock', 'physics-block', 'deck-world', 'deck-bench', 'deck-mp', 'deck-bots', 'deck-helicopters', 'deck-arrivals', 'penetration', 'sequence', 'route-preview', 'helm-mp')][string]$Check,
    # Seat a captain for beach, or let the flooding observer own and pilot the hull.
    [switch]$Captain,
    # Shared authority/observer checks include a client by default. Use -Observer:$false
    # to run only their authority assertions for diagnosis.
    [switch]$Observer,
    # Show game clients; pass -ShowClient:$false for hidden automation.
    [switch]$ShowClient = $true,
    # Run flooding in its manual world and exercise its real user actions before the sequence.
    [switch]$Controls,
    # Join the flooding observer after the server has damaged the port compartment.
    [switch]$LateJoin,
    # Server-only severe asymmetry: one full port quarter, then both port quarters.
    [switch]$Heavy,
    # Use the ocean material's authored waves for heavy flooding or the moving-deck check.
    [switch]$Waves,
    # Exercise the deck and stairs at cruising speed instead of after beaching.
    [switch]$Underway,
    # Run the moving-deck check in the local game, including client physics and native audio events.
    [switch]$Game,
    # With -Boat HMAS_Adelaide and no -Check: play the Demo Deck world as a game client. A dedicated
    # server runs the world with no check, the ship cruising on its own, and a game client joins it
    # full screen; closing the game stops the server.
    [switch]$Play,
    # Free play in the authored vehicle preview, without an automated sequence or verdict.
    [switch]$PlayPreview,
    # With -Play: stop after the client has recorded the observation window authored on the selected
    # scenario's CBM_DeckViewRecorder component, then judge it. Loading does not count toward this window.
    [switch]$PlayUntilMeasured,
    # With -Play: use the Workbench-authored client-freeze stress scenario and require its disturbance.
    [switch]$PlayClientFreeze,
    # With -Play: select the Workbench-authored captain transfer, rough-sea or multiplayer scenario.
    [ValidateSet('captain', 'rough-sea', 'multiplayer')][string]$PlayManeuver,
    # Zero runs only the rough-sea server simulation; client checks require connected clients.
    [ValidateRange(0,4)][int]$PlayClients = 1,
    [ValidateRange(0,10)][int]$PlayClientStagger = 0,
    [switch]$PlayJoinDuringTurn,
    # Count each client's UDP traffic and sample process CPU; no packet contents are saved.
    [switch]$MeasureTraffic,
    # Optional engine settings override; automated behavior checks otherwise use CBM_TestGraphics.conf.
    [string]$ClientSettings,
    # With -Play: seconds after the server listens before the game client starts, to join a ship
    # already under way.
    [ValidateRange(0, 600)][int]$PlayClientDelay = 0,
    # With -Play: close the game this many seconds after it starts, for a session nobody plays; 0
    # waits for the game to be closed.
    [ValidateRange(0, 3600)][int]$PlaySeconds = 0,
    # The movement check's marker whose role a player's character takes instead of a bot: a
    # connected game client's, or with -Game the local game's own player.
    [string]$Player,
    # The movement check's markers that get a bot; every marker when none is named.
    [string[]]$Markers,
    # Spawn a connected game client's player through the deck spawn point instead of bots: at rest
    # as the player connects, and under way by a respawn.
    [switch]$Respawn,
    [string]$ServerDirectory,
    # The game whose client the helicopter or flooding check starts.
    [string]$GameDirectory,
    # The server binds this loopback port through -addr, so the run neither needs nor disturbs
    # UDP 2001, which Workbench Play and other servers use.
    [ValidateRange(1024,65535)][int]$Port = 22090,
    [ValidateRange(20,1000)][int]$MaxFps = 60,
    [ValidateRange(60,3600)][int]$TimeoutSeconds = 480,
    # Use one standalone game instance with a real local pilot for flight input.
    [switch]$LocalPilot,
    [ValidateSet('weight', 'flight', 'impact', 'inverted', 'cargo')][string]$SpringScenario = 'weight',
    # Rigid fixes the helicopter's surface to the ship and measures force without a spring.
    [ValidateSet('spring', 'rigid')][string]$SpringSupport = 'spring',
    # Use the shared rigid surface for fleet flight or cargo holding.
    [switch]$SpringFleet,
    # Opt into the load-dependent deck velocity matching trial. Zero runs its identical disturbances without correction.
    [ValidateRange(-1,10)][float]$DeckVelocityMatch = -1,
    # Compare the surface's SIMULATE event with the global pre-physics invoker.
    [ValidateSet('entity','world')][string]$DeckVelocityMatchHook = 'entity',
    # Isolate the rigid test plate's point velocity from the ship's point velocity.
    [ValidateSet('ship','surface')][string]$DeckVelocityMatchTarget = 'ship',
    # Add a measured holding reaction within the unused proportional velocity-matching allowance.
    [switch]$DeckHolding,
    # Where the wheel-frame diagnostic writes its velocity shift: around the native vehicle systems
    # through the Trials world-systems configuration, or in the step's entity events.
    [ValidateSet('system', 'entity')][string]$WheelFrameHook = 'system',
    # The deck-bench check's modes, comma separated: deck, hierarchy and carry by default, parented, or
    # static alone, the bodies parented at rest from the start with the flight deck off.
    [string]$DeckBenchModes,
    # Connect a game client to the deck-bench check, which measures its own frames in each window;
    # with -DeckBenchModes of deck and parented, or static.
    [switch]$BenchClient,
    # With -BenchClient and -DeckBenchModes deck: the client's own modes, comma separated, of deck,
    # cargo_parented and deck_off, while the server runs the deck throughout.
    [string]$BenchClientModes,
    # With -DeckBenchModes deck: delete the deck world's bodies and set down no extras, measuring the
    # bare ship.
    [switch]$BenchEmpty,
    # With -Check deck-bench: the ocean's wind speed in m/s for the run, for a seaway; the world's
    # authored sea otherwise.
    [string]$BenchWind,
    [string]$SessionDirectory
)

# Runs one engine check of a boat on a dedicated server in the free-drive world its config's trials
# section names. Deck acceptance uses authored Deck Test settings and no check arguments.
# Other diagnostics use -cbmCheck; the config's checks section reaches those checks as
# -cbmc<Key>=<value> arguments; a list of numbers becomes x,y,z and a list of lists x,y,z;x,y,z. It
# waits for the check's terminal line, stops only the server it started, writes the check's case
# lines to the session's summary.txt, and exits 1 unless the check ends with result=PASS.
#
# Shared authority/observer checks run both peers by default. The game client starts
# once the server logs CBMC event=ready (or the damaged port stage with -LateJoin). The run waits
# for both terminal lines. helm-mp also starts a late client on the server's late-join line.
# The shots check runs in Workbench Play instead, since it needs the renderer: the shared
# The shared Workbench launcher opens the free-drive world with CBMC_PlayOnLoadPlugin;
# the launcher returns the exact Workbench process it started, which the runner stops after copying
# pictures from its profile into the session.

$ErrorActionPreference = 'Stop'
$sharedTools = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../tools'))
. (Join-Path $sharedTools 'Enfusion-Projects.ps1')
$observerChecks = @('flooding', 'flood-override', 'overtopping', 'held-wreck', 'engine-flood')
$observerCoverageCheck = $Check -in $observerChecks -and !$Heavy
if ($observerCoverageCheck -and !$PSBoundParameters.ContainsKey('Observer')) { $Observer = $true }
if (!$Check -and !$Play) { throw '-Check is required unless -Play.' }
if ($PlayPreview -and (!$Play -or $Check -or $PlayUntilMeasured -or $PlayClientFreeze -or $PlayManeuver -or $PlayClients -ne 1)) { throw '-PlayPreview requires -Play with one client and no check, measured window, freeze or maneuver.' }
if ($Play -and $Check) { throw "-Play runs a boat's deck world without -Check." }
if ($PlayUntilMeasured -and (!$Play -or $PlaySeconds)) { throw '-PlayUntilMeasured requires -Play without -PlaySeconds.' }
if ($PlayClientFreeze -and !$Play) { throw '-PlayClientFreeze requires -Play.' }
if ($PlayManeuver -and (!$Play -or $PlayClientFreeze)) { throw '-PlayManeuver requires -Play without -PlayClientFreeze.' }
if ($MeasureTraffic -and !$PlayUntilMeasured) { throw 'Traffic measurement requires -PlayUntilMeasured.' }
if ($PlayClients -eq 0 -and (!$PlayUntilMeasured -or $PlayManeuver -ne 'rough-sea' -or $MeasureTraffic -or $ClientSettings)) { throw 'Zero clients requires measured rough-sea Play without traffic or client settings.' }
if ($PlayClients -gt 1 -and !(($Play -and $PlayUntilMeasured) -or ($PlayClients -eq 2 -and $Check -in @('deck-mp', 'deck-helicopters', 'movement', 'spawnpoint')))) { throw 'Multiple clients require measured Play, or two clients for deck-mp, deck-helicopters, movement or spawnpoint.' }
if ($PlayClientStagger -and $PlayClients -lt 2) { throw '-PlayClientStagger requires multiple clients.' }
if ($PlayJoinDuringTurn -and ($PlayClients -ne 2 -or $PlayManeuver -ne 'multiplayer' -or $PlayClientStagger)) { throw '-PlayJoinDuringTurn requires two clients in the multiplayer scenario, without a timed stagger.' }
if ($PlayUntilMeasured -and !$PSBoundParameters.ContainsKey('TimeoutSeconds')) { $TimeoutSeconds = 90 }
if (($PlayManeuver -or $PlayClientFreeze) -and !$PSBoundParameters.ContainsKey('TimeoutSeconds')) { $TimeoutSeconds = 240 }
if ($PlayManeuver -eq 'rough-sea' -and !$PSBoundParameters.ContainsKey('TimeoutSeconds')) { $TimeoutSeconds = 360 }
if ($PlayManeuver -eq 'multiplayer' -and !$PSBoundParameters.ContainsKey('TimeoutSeconds')) { $TimeoutSeconds = 480 }
if ($Check -eq 'deck-helicopters' -and $PlayClients -ne 2) { throw 'The concurrent vehicle scenario requires a helicopter pilot and jeep driver (-PlayClients 2).' }
$authoredDeckCheck = $Check -in @('deck-drive', 'deck-lock', 'deck-world', 'deck-mp', 'deck-bots', 'deck-helicopters', 'deck-arrivals')
$workbenchCheck = $Check -eq 'shots'
if ($Underway -and $Check -ne 'deck') { throw '-Underway requires -Check deck.' }
if ($Game -and (!(($Check -eq 'deck' -and $Underway) -or $Check -eq 'compass' -or ($Check -eq 'movement' -and $Player)) -or $Observer)) { throw '-Game requires -Check deck -Underway, -Check compass or -Check movement -Player, without -Observer.' }
if ($Player -and $Check -ne 'movement') { throw '-Player requires -Check movement.' }
if ($Markers -and $Check -ne 'movement') { throw '-Markers requires -Check movement.' }
if ($Respawn -and $Check -ne 'spawnpoint') { throw '-Respawn requires -Check spawnpoint.' }
if ($LocalPilot -and $Check -notin @('reverse-key', 'spring-scale')) { throw '-LocalPilot requires -Check reverse-key or spring-scale.' }
if ($SpringScenario -eq 'flight' -and ($Check -ne 'spring-scale' -or !$LocalPilot)) { throw '-SpringScenario flight requires -Check spring-scale -LocalPilot.' }
if ($SpringSupport -eq 'rigid' -and $Check -ne 'spring-scale') { throw '-SpringSupport rigid requires -Check spring-scale.' }
if ($SpringFleet -and ($Check -ne 'spring-scale' -or $SpringSupport -ne 'rigid' -or $SpringScenario -notin @('flight','cargo'))) { throw '-SpringFleet requires -Check spring-scale -SpringSupport rigid -SpringScenario flight or cargo.' }
if ($SpringScenario -eq 'cargo' -and (!$SpringFleet -or $DeckVelocityMatch -lt 0)) { throw '-SpringScenario cargo requires -SpringFleet and nonnegative -DeckVelocityMatch.' }
if ($DeckVelocityMatch -ge 0 -and !$SpringFleet) { throw '-DeckVelocityMatch requires -SpringFleet.' }
if ($DeckVelocityMatchHook -ne 'entity' -and $DeckVelocityMatch -lt 0) { throw '-DeckVelocityMatchHook requires -DeckVelocityMatch.' }
if ($DeckVelocityMatchTarget -ne 'ship' -and $DeckVelocityMatch -lt 0) { throw '-DeckVelocityMatchTarget requires -DeckVelocityMatch.' }
if ($DeckHolding -and $DeckVelocityMatch -le 0) { throw '-DeckHolding requires positive -DeckVelocityMatch.' }
if ($Check -eq 'reverse-key' -and !$LocalPilot) { throw '-Check reverse-key requires -LocalPilot: its captain is the local player.' }
if ($Observer -and $Check -notin ($observerChecks + 'fuel')) { throw '-Observer requires a flooding or fuel check.' }
if ($Captain -and $Check -in @('flood-override', 'overtopping', 'held-wreck', 'engine-flood', 'hull-flood')) { throw '-Captain is not supported by this check.' }
if ($Check -eq 'fuel' -and (!$Observer -or !$Captain)) { throw '-Check fuel requires -Observer -Captain for native pilot controls and HUD.' }
if ($Captain -and $Check -eq 'flooding' -and !$Observer) { throw 'The flooding -Captain check requires -Observer.' }
if ($Controls -and $Check -ne 'flooding') { throw '-Controls is supported by the flooding check.' }
if ($LateJoin -and (!$Observer -or $Check -ne 'flooding')) { throw '-LateJoin requires -Check flooding -Observer.' }
if ($Heavy -and ($Check -ne 'flooding' -or $Observer -or $Captain -or $LateJoin)) { throw '-Heavy requires -Check flooding without -Observer, -Captain or -LateJoin.' }
if ($Waves -and !$Heavy -and !$Underway) { throw '-Waves requires -Heavy or -Underway; configure Hold Waves in Workbench for deck-lock.' }
if (($DeckBenchModes -or $BenchClient) -and $Check -ne 'deck-bench') { throw '-DeckBenchModes and -BenchClient require -Check deck-bench.' }
if ($BenchClient -and $DeckBenchModes -ne 'static' -and (!$DeckBenchModes -or @($DeckBenchModes -split ',' | Where-Object { $_ -notin @('deck', 'parented') }).Count -gt 0)) { throw '-BenchClient requires -DeckBenchModes of deck and parented, or static.' }
if ($BenchClientModes -and !($BenchClient -and $DeckBenchModes -eq 'deck')) { throw '-BenchClientModes requires -BenchClient and -DeckBenchModes deck.' }
if ($BenchEmpty -and ($DeckBenchModes -ne 'deck' -or $BenchClientModes)) { throw '-BenchEmpty requires -DeckBenchModes deck without -BenchClientModes.' }
if ($BenchWind -and $Check -ne 'deck-bench') { throw '-BenchWind requires -Check deck-bench.' }
$withClient = $Observer -or $Check -in @('deck-mp', 'deck-bots', 'deck-helicopters', 'deck-arrivals', 'helm-mp') -or ($Player -and !$Game) -or $Respawn -or $BenchClient
if (!$Play -and $PlayClients -gt 1 -and !$withClient) { throw 'The paired check needs its acting client: -Player for movement, or -Respawn for spawnpoint.' }
# Keep frame/physics cadence intact; reduce rendering cost and lower headless server priority.
# Screenshot and throughput benchmarks need their original graphics and scheduling conditions.
$lightweightRun = (!$Play -or $PlayUntilMeasured -or $PlayPreview) -and $Check -notin @('shots', 'deck-bench')
if (!$ClientSettings -and $lightweightRun -and ($withClient -or $Game -or $LocalPilot -or (($PlayUntilMeasured -or $PlayPreview) -and $PlayClients -gt 0))) {
    $ClientSettings = Join-Path $PSScriptRoot 'CBM_TestGraphics.conf'
}
if ($ClientSettings -and !(Test-Path -LiteralPath $ClientSettings -PathType Leaf)) { throw "Client settings not found: $ClientSettings" }
$utf8 = New-Object System.Text.UTF8Encoding($false)
$repository = Get-EnfusionWorkspaceRoot
$boatConfig = Find-BoatConfig $Boat
$config = Get-Content -LiteralPath $boatConfig -Raw | ConvertFrom-Json
if ($Check -eq 'deck-frame' -and !$config.checks.deck_frame) { throw "$boatConfig must opt in with checks.deck_frame; see docs/checks.md." }
# The deck-lock check judges how bodies are drawn between physics steps, which shows only while
# frames outnumber the 60 Hz steps. The deck-bench check measures the time frames take, which a
# frame cap would pad to its own interval.
if ($Check -eq 'deck-lock' -and !$PSBoundParameters.ContainsKey('MaxFps')) { $MaxFps = 240 }
if ($Check -eq 'deck-bench' -and !$PSBoundParameters.ContainsKey('MaxFps')) { $MaxFps = 1000 }
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
if (!$GameDirectory) { $GameDirectory = (Get-ReforgerInstallation game).install_dir }
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$clientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
if ($LocalPilot) { $serverExe = $clientExe }
$workbenchLauncher = Join-Path $sharedTools 'Open-EnfusionWorld.ps1'
$documents = Get-EnfusionDocumentsDirectory
$workbenchProfile = Join-Path $documents 'My Games/ArmaReforgerWorkbench/profile'
# The Workshop download dir holds the Workshop mods the boats' models come from.
$workshopDir = Join-Path $documents 'My Games/ArmaReforger/addons'
$repositoryAddonRoots = (Get-RepositoryAddonSearchRoots $repository) -join ','
$addonsDir = "$ServerDirectory/addons,$repositoryAddonRoots,$workshopDir"
if ($LocalPilot) { $addonsDir = "$GameDirectory/addons,$repositoryAddonRoots,$workshopDir" }
$requiredPaths = @($workshopDir)
if ($workbenchCheck) { $requiredPaths += $workbenchLauncher } elseif (!$Game) { $requiredPaths += $serverExe }
if ($withClient -or $Game -or $Play) { $requiredPaths += $clientExe }
foreach ($required in $requiredPaths) {
    if (!(Test-Path -LiteralPath $required)) { throw "Required path not found: $required" }
}

$world = $config.trials.free_world
if ($Check -eq 'sequence') {
    $world = $config.trials.sequence_world
    if (!$world) { throw "$boatConfig names no sequence world in trials.sequence_world." }
}
# A deck scenario is an entity in a shared deck world; every peer receives its name.
$deckScenarioKey = $null
if ($Play -or $Check -in @('heli-load', 'spring-scale', 'deck-world', 'deck-bench', 'deck-mp')) { $deckScenarioKey = 'deck_hierarchy' }
if ($PlayClientFreeze) { $deckScenarioKey = 'freeze' }
if ($PlayManeuver) { $deckScenarioKey = $PlayManeuver }
if ($PlayPreview) { $deckScenarioKey = 'preview' }
if (!$Play -and $PlayClients -gt 1) { $deckScenarioKey = 'peers' }
if ($authoredDeckCheck) {
    $deckScenarioKey = $Check
    if ($Check -eq 'deck-mp') {
        $deckScenarioKey = 'deck-mp-car'
        if ($PlayClients -gt 1) { $deckScenarioKey = 'deck-mp-car-peers' }
    }
}
$deckScenarioArguments = @()
if ($deckScenarioKey) {
    $deckScenario = $config.deck_scenarios.$deckScenarioKey
    if (!$deckScenario -or !$deckScenario.world -or !$deckScenario.entity) { throw "$boatConfig has no deck_scenarios.$deckScenarioKey world and entity." }
    $world = $deckScenario.world
    $deckScenarioArguments = @("-cbmcDeckScenario=$($deckScenario.entity)")
}
if (!$world) { throw "$boatConfig has no world for the requested deck scenario." }
if ($Controls -or $Check -in @('flood-override', 'overtopping', 'held-wreck', 'engine-flood', 'hull-flood')) {
    $world = $config.trials.flooding_world
    if (!$world) { throw "$boatConfig names no flooding world in trials.flooding_world." }
}
if (!$authoredDeckCheck -and !$config.checks) { throw "$boatConfig has no checks section." }
$project = Find-WorldProject $world $repository
$projectRoot = Split-Path -Parent $project
$worldPath = $world -replace '^\{[0-9A-Fa-f]{16}\}', ''
$worldFile = [IO.Path]::GetFullPath((Join-Path $projectRoot $worldPath))
$projectText = Get-Content -LiteralPath $project -Raw
$serverWorld = '$' + [regex]::Match($projectText, 'ID "([^"]+)"').Groups[1].Value + ":$worldPath"

$checkAddons = @('ADE1A1DE00000006')
$projectGraph = Get-EnfusionProjectGraph -Project $project -SearchRoots ($repositoryAddonRoots -split ',') -AdditionalGuids ($checkAddons + @(Get-WorldAddonGuids $worldFile))
$repositoryProjects = $projectGraph.RepositoryProjects
$loadedGuids = $projectGraph.LoadedGuids
$addonGuids = $loadedGuids -join ','
# Each local dependency keeps its own resource catalog.
$catalogProjects = @($loadedGuids | Where-Object { $repositoryProjects.ContainsKey($_) } | ForEach-Object { $repositoryProjects[$_] })
foreach ($catalogProject in $catalogProjects) {
    $resourceDatabase = Join-Path (Split-Path -Parent $catalogProject) 'resourceDatabase.rdb'
    if (!$workbenchCheck -and !(Test-Path -LiteralPath $resourceDatabase -PathType Leaf)) {
        throw "Resource catalog not found: $resourceDatabase. Open $catalogProject in Workbench Resource Manager once to generate the catalog before running a dedicated-server check."
    }
}

function Format-CheckValue($Value) {
    if ($Value -is [array]) {
        $separator = ','
        if ($Value.Count -and $Value[0] -is [array]) { $separator = ';' }
        return (@($Value | ForEach-Object { Format-CheckValue $_ }) -join $separator)
    }
    if ($Value -is [bool]) { if ($Value) { return '1' } else { return '0' } }
    if ($Value -is [string]) { return $Value }
    return ([IFormattable]$Value).ToString($null, [Globalization.CultureInfo]::InvariantCulture)
}
# Every key but a note becomes -cbmc<Key>=<value>, snake_case turned into PascalCase after its
# parent's name. The value form keeps a negative number from reading as the next option.
function Get-CheckArguments($Section, [string]$Prefix) {
    foreach ($property in $Section.PSObject.Properties) {
        if ($property.Name -eq 'note') { continue }
        $name = $Prefix + (($property.Name -split '_' | ForEach-Object { $_.Substring(0, 1).ToUpper() + $_.Substring(1) }) -join '')
        if ($property.Value -is [pscustomobject]) {
            Get-CheckArguments $property.Value $name
            continue
        }
        "-$name=$(Format-CheckValue $property.Value)"
    }
}
# A machine's script log first, then its console log, wherever under its log directory they are.
function Get-MachineLogs($Machine) {
    if (!(Test-Path -LiteralPath $Machine.LogDirectory)) { return @() }
    return @(Get-ChildItem -LiteralPath $Machine.LogDirectory -Recurse -File -Include 'script.log', 'console.log' |
        Sort-Object Name -Descending | ForEach-Object { $_.FullName })
}
function Get-ClientSettingsArguments([string]$ProfileDirectory) {
    if (!$ClientSettings) { return @() }
    $settingsCopy = Join-Path $ProfileDirectory 'engine.conf'
    Copy-Item -LiteralPath $ClientSettings -Destination $settingsCopy
    return @('-cfg', (Quote-Argument $settingsCopy))
}
function Start-Machine($Machine) {
    $clientWindowStyle = if ($ShowClient) { 'Normal' } else { 'Hidden' }
    switch ($Machine.Name) {
        'server' {
            $serverWindowStyle = 'Hidden'
            if ($LocalPilot) { $serverWindowStyle = $clientWindowStyle }
            $arguments = $serverArgs
            if ($LocalPilot) { $arguments += @(Get-ClientSettingsArguments $serverProfile) }
            $Machine.Process = Start-Process -FilePath $serverExe -ArgumentList $arguments -WorkingDirectory $repository -WindowStyle $serverWindowStyle -PassThru
        }
        { $_ -in @('client', 'client2', 'late-client') } {
            $arguments = $clientArgs
            if ($Machine.Name -ne 'client') {
                $arguments = @($clientArgs | ForEach-Object {
                    if ($_ -eq (Quote-Argument $clientProfile)) { Quote-Argument (Join-Path $session $Machine.Name) } else { $_ }
                })
            }
            $arguments += @(Get-ClientSettingsArguments (Join-Path $session $Machine.Name))
            $Machine.Process = Start-Process -FilePath $clientExe -ArgumentList $arguments -WorkingDirectory $GameDirectory -WindowStyle $clientWindowStyle -PassThru
        }
        'game' {
            $arguments = $gameArgs + @(Get-ClientSettingsArguments $clientProfile)
            $Machine.Process = Start-Process -FilePath $clientExe -ArgumentList $arguments -WorkingDirectory $GameDirectory -WindowStyle $clientWindowStyle -PassThru
        }
        'workbench' {
            $Machine.Process = & $workbenchLauncher -ProjectPath $project -EngineArgs $workbenchArgs -Hidden -PassThru 6> $null
            if (!$Machine.Process) { throw 'Workbench did not return its launched process.' }
        }
    }
    if ($lightweightRun -and $Machine.Name -eq 'server' -and !$LocalPilot) { $Machine.Process.PriorityClass = 'BelowNormal' }
    Write-Output "$($Machine.Name) PID=$($Machine.Process.Id)"
}

$runId = 'cbmc-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) "CatalinaBoatMixerChecks/$runId" }
$runName = $Check
if ($Play) { $runName = 'play' }
$session = [IO.Path]::GetFullPath((Join-Path $SessionDirectory $runName))
$serverProfile = Join-Path $session 'server'
$clientProfile = Join-Path $session 'client'
$workbenchLogs = Join-Path $session 'workbench'
if (($Play -or $observerCoverageCheck) -and (Test-Path -LiteralPath $session)) { throw "Use a new session directory for this run: $session" }
if (!$workbenchCheck -and !$Game -and @(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue).Count) {
    throw "UDP $Port is occupied; pass another -Port. This runner never stops a server it did not start."
}
New-Item -ItemType Directory -Force -Path $session | Out-Null
if (!$workbenchCheck -and !$Game) { New-Item -ItemType Directory -Force -Path $serverProfile | Out-Null }
if ($withClient -or $Game) { New-Item -ItemType Directory -Force -Path $clientProfile | Out-Null }

$checkArguments = @()
if (!$authoredDeckCheck) {
    $checkArguments = @('-cbmCheck', $Check, "-cbmcPrefab=$($config.prefab)") + @(Get-CheckArguments $config.checks 'cbmc')
}
$checkArguments += $deckScenarioArguments
if ($Captain) { $checkArguments += '-cbmcCaptain=1' }
if ($Observer -and $Check -eq 'flooding') {
    $checkArguments += '-cbmcFloodingObserver=1'
    if (!$LateJoin) { $checkArguments += '-cbmcFloodingObserverWait=60' }
}
if ($Observer -and $Check -eq 'flood-override') { $checkArguments += '-cbmcFloodOverrideObserver=1' }
if ($Observer -and $Check -eq 'overtopping') { $checkArguments += '-cbmcOvertoppingObserver=1' }
if ($Observer -and $Check -eq 'held-wreck') { $checkArguments += '-cbmcHeldWreckObserver=1' }
if ($Observer -and $Check -eq 'engine-flood') { $checkArguments += '-cbmcEngineFloodObserver=1' }
if ($Controls) { $checkArguments += '-cbmcFloodingControls=1' }
if ($LateJoin) { $checkArguments += '-cbmcFloodingLateJoin=1' }
if ($Heavy) { $checkArguments += '-cbmcFloodingHeavy=1' }
if ($Waves -and $Heavy) { $checkArguments += '-cbmcFloodingWaves=1' }
if ($Waves -and $Underway) { $checkArguments += '-cbmcDeckWaves=1' }
if ($Underway) { $checkArguments += '-cbmcDeckUnderway=1' }
if ($Player) { $checkArguments += "-cbmcMovementPlayer=$Player" }
if ($Markers) { $checkArguments += "-cbmcMovementMarkers=$($Markers -join ',')" }
if ($Respawn) { $checkArguments += '-cbmcSpawnPlayer=1' }
if ($workbenchCheck -or ($Observer -and $Check -eq 'flooding')) { $checkArguments += "-cbmcRun=$runId" }
if ($Check -eq 'spring-scale') { $checkArguments += @("-cbmcSpringScenario=$SpringScenario", "-cbmcSpringSupport=$SpringSupport") }
if ($SpringFleet) { $checkArguments += '-cbmcSpringFleet=1' }
if ($Check -eq 'wheel-frame') { $checkArguments += "-cbmcWheelFrameHook=$WheelFrameHook" }
if ($DeckBenchModes) { $checkArguments += "-cbmcDeckBenchModes=$DeckBenchModes" }
if ($BenchClient) { $checkArguments += '-cbmcDeckBenchClient=1' }
if ($BenchClientModes) { $checkArguments += "-cbmcDeckBenchClientModes=$BenchClientModes" }
if ($BenchEmpty) { $checkArguments += '-cbmcDeckBenchEmpty=1' }
if ($BenchWind) { $checkArguments += "-cbmcDeckBenchWind=$BenchWind" }
if ($DeckVelocityMatch -ge 0) { $checkArguments += "-cbmcDeckVelocityMatch=$($DeckVelocityMatch.ToString([Globalization.CultureInfo]::InvariantCulture))" }
if ($DeckVelocityMatch -ge 0) { $checkArguments += "-cbmcDeckVelocityMatchHook=$DeckVelocityMatchHook" }
if ($DeckVelocityMatch -ge 0) { $checkArguments += "-cbmcDeckVelocityMatchTarget=$DeckVelocityMatchTarget" }
if ($DeckHolding) { $checkArguments += '-cbmcDeckHolding=1' }
$quotedCheckArguments = @($checkArguments | ForEach-Object { if ($_ -match '\s') { Quote-Argument $_ } else { $_ } })
$serverFps = if ($PSBoundParameters.ContainsKey('MaxFps') -or $Check -in 'deck-lock','deck-bench') { $MaxFps } else { 120 }
$serverArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
    '-addonsDir', (Quote-Argument $addonsDir),
    '-server', (Quote-Argument $serverWorld), '-addr', "127.0.0.1:$Port",
    '-profile', (Quote-Argument $serverProfile), '-logsDir', 'cbmc',
    '-maxFPS', "$serverFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound') + $quotedCheckArguments
if ($Check -eq 'heli-load' -or ($Check -eq 'wheel-frame' -and $WheelFrameHook -eq 'system')) {
    # The passive force recorder and the wheel-frame shift need ordered world systems, each
    # selected only for its own run.
    $serverArgs += @('-worldSystemsConfig', '{ADE1A1DE5EA00039}Configs/Systems/CBMC_HeliLoadSystems.conf')
}
if ($LocalPilot) {
    $serverArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
        '-addonsDir', (Quote-Argument $addonsDir), '-world', $serverWorld,
        '-profile', (Quote-Argument $serverProfile), '-logsDir', 'cbmc',
        '-maxFPS', "$MaxFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound',
        '-forceUpdate', '-noFocus',
        '-cbmcProbeLocalPilot') + $quotedCheckArguments
}
$clientArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
    '-addonsDir', (Quote-Argument "$GameDirectory/addons,$repositoryAddonRoots,$workshopDir"),
    '-client', "127.0.0.1:$Port",
    '-profile', (Quote-Argument $clientProfile), '-logsDir', 'cbmc',
    '-maxFPS', "$MaxFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound', '-forceUpdate') + $quotedCheckArguments
# Each boat world's CBM_SpawnLogic deploys the client through VoroDeploy. It is not given
# -autodeployFaction: a diagnostics client answers each death with a diagnostics-only spawn
# request that the server, built without diagnostics, cannot decode, and the server crashes.
$gameArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
    '-addonsDir', (Quote-Argument "$GameDirectory/addons,$repositoryAddonRoots,$workshopDir"),
    '-world', $serverWorld, '-profile', (Quote-Argument $clientProfile), '-logsDir', 'cbmc',
    '-maxFPS', "$MaxFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound', '-forceUpdate', '-noFocus') + $quotedCheckArguments
# The deck-mp client's player flies or drives from script, and the deck-bench client measures its
# frames, which a window out of focus must not pause.
if ($Check -in @('deck-mp', 'deck-bots', 'deck-helicopters', 'deck-arrivals', 'deck-bench', 'helm-mp') -or (!$Play -and $PlayClients -gt 1)) { $clientArgs += '-noFocus' }
# Open-EnfusionWorld.ps1 quotes each argument itself.
$workbenchArgs = @('-addons', $addonGuids, '-wbModule=WorldEditor', '-run', '-load', $worldFile, '-logsDir', $workbenchLogs,
    '-plugin=CBMC_PlayOnLoadPlugin') + $checkArguments

# A played run: the server alone, with no check, then the game client once the server listens, until
# the game is closed. Both machines record what they draw of the deck, and Check-CBM_DeckView.py then
# judges the session from those recordings.
if ($Play) {
    $playServerArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
        '-addonsDir', (Quote-Argument $addonsDir),
        '-server', $serverWorld, '-addr', "127.0.0.1:$Port",
        '-profile', (Quote-Argument $serverProfile), '-logsDir', 'play',
        '-maxFPS', "$serverFps", '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-noSound') + $deckScenarioArguments
    $playClientArgs = @('-gproj', (Quote-Argument $project), '-addons', $addonGuids,
        '-addonsDir', (Quote-Argument "$GameDirectory/addons,$repositoryAddonRoots,$workshopDir"),
        '-client', "127.0.0.1:$Port",
        '-profile', (Quote-Argument $clientProfile), '-logsDir', 'play',
        '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-forceUpdate') + $deckScenarioArguments
    if ($PlayUntilMeasured) { $playClientArgs += @('-noFocus', '-noSound') }
    New-Item -ItemType Directory -Force -Path $clientProfile | Out-Null
    $playWatch = [Diagnostics.Stopwatch]::StartNew()
    $clients = @()
    $meter = $null
    $server = $null
    $measure = $MeasureTraffic -or $PlayClients -gt 1
    $cpuPath = Join-Path $session 'cpu.csv'
    if ($measure) { 'epoch,machine,cpu_seconds,working_set_bytes' | Set-Content -LiteralPath $cpuPath }
    try {
        $ports = @($Port) * $PlayClients
        if ($measure) {
            $meterArgs = @((Quote-Argument (Join-Path $PSScriptRoot 'Measure-CBM_Traffic.py')), (Quote-Argument $session), '--server-port', $Port, '--clients', $PlayClients)
            $meter = Start-Process -FilePath 'python' -ArgumentList $meterArgs -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $session 'traffic-stderr.txt')
            $null = $meter.Handle
            $readyPath = Join-Path $session 'traffic-ready.json'
            $meterDeadline = (Get-Date).AddSeconds(15)
            while (!(Test-Path -LiteralPath $readyPath)) {
                if ($meter.HasExited -or (Get-Date) -gt $meterDeadline) { throw "Traffic relay did not start; see $session/traffic-stderr.txt" }
                Start-Sleep -Milliseconds 100
            }
            $ports = Get-Content -LiteralPath $readyPath -Raw | ConvertFrom-Json
        }
        $server = Start-Process -FilePath $serverExe -ArgumentList $playServerArgs -WorkingDirectory $repository -WindowStyle Hidden -PassThru
        if ($lightweightRun) { $server.PriorityClass = 'BelowNormal' }
        Write-Output "server PID=$($server.Id) world=$world port=$Port logs=$serverProfile\logs\play"
        $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
        $listening = $false
        while (!$listening) {
            if ($server.HasExited) { throw "The server exited before it listened; see $serverProfile\logs\play." }
            if ((Get-Date) -gt $deadline) { throw "The server did not listen within $TimeoutSeconds s; see $serverProfile\logs\play." }
            Start-Sleep -Seconds 2
            $console = Get-ChildItem -LiteralPath (Join-Path $serverProfile 'logs') -Recurse -File -Filter 'console.log' -ErrorAction SilentlyContinue | Select-Object -First 1
            $listening = $console -and (Select-String -LiteralPath $console.FullName -Pattern 'Starting RPL server, listening' -Quiet)
        }

        Start-Sleep -Seconds $PlayClientDelay
        for ($index = 0; $index -lt $PlayClients; $index++) {
            if ($index -eq 1) {
                $actorDeadline = (Get-Date).AddSeconds($TimeoutSeconds)
                while (!$clients[0].PlayerId) {
                    if ($server.HasExited -or $clients[0].Process.HasExited -or (Get-Date) -gt $actorDeadline) { throw 'The first client did not deploy before the observer joined.' }
                    $actorLog = Get-ChildItem -LiteralPath (Join-Path $clients[0].Profile 'logs') -Recurse -File -Filter 'console.log' -ErrorAction SilentlyContinue | Select-Object -First 1
                    if ($actorLog) {
                        $identity = [regex]::Match([string](Get-Content -LiteralPath $actorLog.FullName -Raw), 'CBM_DECK_VIEW event=player id=(\d+)')
                        if ($identity.Success) { $clients[0].PlayerId = [int]$identity.Groups[1].Value }
                    }
                    if (!$clients[0].PlayerId) { Start-Sleep -Milliseconds 500 }
                }
                if ($clients[0].PlayerId -ne 1) { throw 'The first client did not receive actor player ID 1.' }
            }
            if ($index -gt 0 -and $PlayClientStagger) { Start-Sleep -Seconds $PlayClientStagger }
            if ($index -gt 0 -and $PlayJoinDuringTurn) {
                $turnDeadline = (Get-Date).AddSeconds($TimeoutSeconds)
                while (!(Select-String -LiteralPath $console.FullName -Pattern 'CBM_DECK_MANEUVER event=stage stage=turn ' -Quiet)) {
                    if ($server.HasExited -or $clients[0].Process.HasExited -or (Get-Date) -gt $turnDeadline) { throw 'The late-join run did not reach its turn.' }
                    Start-Sleep -Seconds 1
                }
            }
            $name = 'client'
            if ($index -gt 0) { $name = "client$($index + 1)" }
            $profile = Join-Path $session $name
            New-Item -ItemType Directory -Force -Path $profile | Out-Null
            $arguments = @($playClientArgs | ForEach-Object {
                if ($_ -eq (Quote-Argument $clientProfile)) { Quote-Argument $profile }
                elseif ($_ -eq "127.0.0.1:$Port") { "127.0.0.1:$($ports[$index])" }
                else { $_ }
            }) + @('-maxFPS', "$MaxFps")
            if ($PlayClients -gt 1 -or $PlayManeuver -eq 'multiplayer') { $arguments += '-noFocus' }
            $arguments += @(Get-ClientSettingsArguments $profile)
            $style = if ($ShowClient) { 'Normal' } else { 'Hidden' }
            $process = Start-Process -FilePath $clientExe -ArgumentList $arguments -WorkingDirectory $GameDirectory -WindowStyle $style -PassThru
            $clients += [pscustomobject]@{ Name = $name; Profile = $profile; Process = $process; Console = $null; PlayerId = $null }
            Write-Output "$name PID=$($process.Id) logs=$profile\logs\play"
        }
        $client = $null
        if ($clients.Count) { $client = $clients[0].Process }
        [ordered]@{ world = $world; revision = (& git -C $repository rev-parse HEAD); maxFps = $MaxFps; clientSettings = $ClientSettings
            serverPid = $server.Id; clients = @($clients | ForEach-Object { @{ name = $_.Name; pid = $_.Process.Id; profile = $_.Profile } })
        } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $session 'manifest.json') -Encoding UTF8
        if ($PlayUntilMeasured) {
            $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
            $complete = $false
            while (!$complete) {
                $server.Refresh()
                if ($server.HasExited) { throw 'The server exited before all clients completed their recordings.' }
                if ((Get-Date) -gt $deadline) { throw "Not every client completed within $TimeoutSeconds s; see $session." }
                if ($measure -and $meter.HasExited) { throw "Traffic relay exited; see $session/traffic-stderr.txt" }
                $complete = $true
                $sampleEpoch = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() / 1000
                foreach ($participant in $clients) {
                    $participant.Process.Refresh()
                    if ($participant.Process.HasExited) { throw "$($participant.Name) exited before the run completed." }
                    if (!$participant.Console) { $participant.Console = Get-ChildItem -LiteralPath (Join-Path $participant.Profile 'logs') -Recurse -File -Filter 'console.log' -ErrorAction SilentlyContinue | Select-Object -First 1 }
                    if (!$participant.Console) { $complete = $false; continue }
                    $log = [string](Get-Content -LiteralPath $participant.Console.FullName -Raw)
                    if ($log -match 'CBM_DECK_VIEW event=record_\w+_failed') { throw "$($participant.Name) reported a recorder failure." }
                    $playerMatch = [regex]::Match([string]$log, 'CBM_DECK_VIEW event=player id=(\d+)')
                    if ($playerMatch.Success) { $participant.PlayerId = [int]$playerMatch.Groups[1].Value }
                    if ($log -notmatch 'CBM_DECK_VIEW event=window_complete') { $complete = $false }
                    if ($measure) { "$sampleEpoch,$($participant.Name),$($participant.Process.TotalProcessorTime.TotalSeconds),$($participant.Process.WorkingSet64)" | Add-Content -LiteralPath $cpuPath }
                }
                if ($measure) {
                    "$sampleEpoch,server,$($server.TotalProcessorTime.TotalSeconds),$($server.WorkingSet64)" | Add-Content -LiteralPath $cpuPath
                    if (!@($clients | Where-Object { !$_.PlayerId }).Count -and !(Test-Path -LiteralPath (Join-Path $session 'traffic.measure'))) {
                        if (@($clients.PlayerId | Select-Object -Unique).Count -ne $PlayClients) { throw 'Clients did not join as distinct players.' }
                        New-Item -ItemType File -Path (Join-Path $session 'traffic.measure') | Out-Null
                    }
                }
                if ($complete -and ($PlayManeuver -or $PlayClientFreeze)) {
                    $serverConsole = Get-ChildItem -LiteralPath (Join-Path $serverProfile 'logs') -Recurse -File -Filter 'console.log' -ErrorAction SilentlyContinue | Select-Object -First 1
                    $serverLog = if ($serverConsole) { [string](Get-Content -LiteralPath $serverConsole.FullName -Raw) } else { '' }
                    if ($serverLog -match 'CBM_DECK_VIEW event=record_\w+_failed|CBM_DECK_MANEUVER event=stage stage=failed') { throw 'The server reported a recorder or maneuver failure.' }
                    $complete = $serverLog -match 'CBM_DECK_VIEW event=window_complete'
                }
                if (!$complete) { Start-Sleep -Milliseconds 500 }
            }
            Write-Output ("Deck observation recorded after {0:N1} s including server/client startup." -f $playWatch.Elapsed.TotalSeconds)
        }
        elseif (!$PlaySeconds) {
            Write-Output 'Close the game to stop the server.'
            $client.WaitForExit()
        }
        else { $client.WaitForExit($PlaySeconds * 1000) | Out-Null }
    }
    finally {
        foreach ($participant in $clients) { Stop-OwnedProcess $participant.Process $session }
        Stop-OwnedProcess $server $session
        if ($meter -and !$meter.HasExited) {
            New-Item -ItemType File -Path (Join-Path $session 'traffic.stop') -Force | Out-Null
            $meter.WaitForExit(5000) | Out-Null
        }
        Stop-OwnedProcess $meter $session
    }

    if ($PlayPreview) {
        Write-Output "Manual preview closed; no automated verdict. Logs: $session"
        exit 0
    }
    $deckGateArguments = @($session)
    if ($PlayManeuver -eq 'multiplayer') { $deckGateArguments += '--require-sharp-turn' }
    elseif ($PlayManeuver) { $deckGateArguments += "--require-$PlayManeuver" }
    $summary = @()
    $passed = $true
    if (!$clients.Count) {
        $summary = @(& python (Join-Path $PSScriptRoot 'Check-CBM_DeckView.py') @deckGateArguments --server-only)
        $passed = $LASTEXITCODE -eq 0
    }
    foreach ($participant in $clients) {
        $peerGateArguments = @($deckGateArguments)
        if ($PlayClientFreeze -and $participant.Name -eq 'client') { $peerGateArguments += '--require-freeze' }
        if ($PlayManeuver -eq 'captain' -and $participant.Name -ne 'client') { $peerGateArguments += @('--controller-profile', 'client') }
        if ($PlayJoinDuringTurn -and $participant.Name -eq 'client2') { $peerGateArguments += '--late-join' }
        $result = @(& python (Join-Path $PSScriptRoot 'Check-CBM_DeckView.py') @peerGateArguments --client-profile $participant.Name)
        if ($LASTEXITCODE -ne 0) { $passed = $false }
        $summary += @($result | ForEach-Object { "$($participant.Name): $_" })
    }
    if ($PlayClients -gt 0 -and (@($clients | Where-Object { !$_.PlayerId }).Count -or @($clients.PlayerId | Select-Object -Unique).Count -ne $PlayClients)) {
        if ($PlayUntilMeasured) { $passed = $false; $summary += 'FAIL: missing or duplicate client player IDs.' }
    }
    if ($measure -and (!(Test-Path -LiteralPath (Join-Path $session 'traffic-summary.json')) -or $meter.ExitCode -ne 0)) { $passed = $false; $summary += 'FAIL: incomplete traffic measurement.' }
    if ($PlayClients -eq 2) {
        $summary += @(& python (Join-Path $PSScriptRoot 'Check-CBM_DeckPeers.py') $session)
        if ($LASTEXITCODE -ne 0) { $passed = $false }
    }
    [IO.File]::WriteAllLines((Join-Path $session 'summary.txt'), [string[]]$summary, $utf8)
    $summary | Write-Output
    if (!$passed) { exit 1 }
    exit 0
}

# StartAfter is the first machine's log line a machine waits for; Done holds its terminal line.
$machines = @()
if ($workbenchCheck) {
    if (!(Test-Path -LiteralPath $worldFile)) { throw "World file not found: $worldFile" }
    $machines += [pscustomobject]@{ Name = 'workbench'; Process = $null; StartAfter = $null; LogDirectory = $workbenchLogs; CommandLineMark = $null; Done = $null }
}
elseif ($Game) {
    $machines += [pscustomobject]@{ Name = 'game'; Process = $null; StartAfter = $null; LogDirectory = (Join-Path $clientProfile 'logs\cbmc'); CommandLineMark = $session; Done = $null }
}
else {
    $machines += [pscustomobject]@{ Name = 'server'; Process = $null; StartAfter = $null; LogDirectory = (Join-Path $serverProfile 'logs\cbmc'); CommandLineMark = $null; Done = $null }
}
if ($withClient) {
    $clientStartAfter = 'CBMC event=ready'
    if ($LateJoin) { $clientStartAfter = 'CBMC event=stage check=flooding stage=port ' }
    $machines += [pscustomobject]@{ Name = 'client'; Process = $null; StartAfter = $clientStartAfter; LogDirectory = (Join-Path $clientProfile 'logs\cbmc'); CommandLineMark = $null; Done = $null }
    if ($PlayClients -gt 1) {
        $peerProfile = Join-Path $session 'client2'
        New-Item -ItemType Directory -Force -Path $peerProfile | Out-Null
        $machines += [pscustomobject]@{ Name = 'client2'; Process = $null; StartAfter = 'CBM_DECK_VIEW event=player id=1'; LogDirectory = (Join-Path $peerProfile 'logs\cbmc'); CommandLineMark = $null; Done = $null }
    }
    if ($Check -eq 'helm-mp') {
        $lateProfile = Join-Path $session 'late-client'
        New-Item -ItemType Directory -Force -Path $lateProfile | Out-Null
        $machines += [pscustomobject]@{ Name = 'late-client'; Process = $null; StartAfter = 'CBMC event=late_join_window check=helm-mp'; LogDirectory = (Join-Path $lateProfile 'logs\cbmc'); CommandLineMark = $null; Done = $null }
    }
}

$verdictMachines = @($machines | Where-Object { $_.Name -ne 'client2' -or $Check -eq 'deck-helicopters' })
$safeDirectory = "safe.directory=$($repository.Replace('\','/'))"
$manifest = [ordered]@{
    runId = $runId; boat = $Boat; boatConfig = $boatConfig; check = $Check; captain = [bool]$Captain; observer = [bool]$Observer; controls = [bool]$Controls; lateJoin = [bool]$LateJoin; heavy = [bool]$Heavy; waves = [bool]$Waves; world = $world; maxFps = $MaxFps
    showClient = [bool]$ShowClient
    clientSettings = $ClientSettings
    localPilot = [bool]$LocalPilot
    springScenario = $SpringScenario
    springSupport = $SpringSupport
    springFleet = [bool]$SpringFleet
    deckVelocityMatch = $DeckVelocityMatch
    deckVelocityMatchHook = $DeckVelocityMatchHook
    deckVelocityMatchTarget = $DeckVelocityMatchTarget
    deckHolding = [bool]$DeckHolding
    wheelFrameHook = $WheelFrameHook
    revision = (& git -c $safeDirectory -C $repository rev-parse HEAD)
    sourceChanges = @(& git -c $safeDirectory -C $repository status --short -- EnfusionMods/tools ArmaAssets milslop enfusion_addons)
    underway = [bool]$Underway; game = [bool]$Game
    player = $Player; respawn = [bool]$Respawn; markers = @($Markers)
}
if ($workbenchCheck) { $manifest.workbenchArguments = ($workbenchArgs -join ' ') } elseif (!$Game) { $manifest.serverArguments = ($serverArgs -join ' ') }
if ($withClient) { $manifest.clientArguments = ($clientArgs -join ' ') }
if ($Game) { $manifest.gameArguments = ($gameArgs -join ' ') }
[IO.File]::WriteAllText((Join-Path $session 'manifest.json'), ($manifest | ConvertTo-Json -Depth 6), $utf8)

$fatalPattern = 'CBMC event=failed'
$donePattern = 'CBMC event=done'
if ($observerCoverageCheck) { $donePattern += " check=$Check " }
$summaryPattern = 'CBMC event=(deck_bench_window|deck_bench_timing|deck_bench_bob|deck_bench_jitter|deck_bench_jumps|deck_bench_damage|deck_bench_cost|deck_bench_static|deck_bench_found|deck_bench_client_in|deck_bench_cruise|sea|boat|helm_door|begin|beach|contacts|spawn_point|ready|helicopters_found|entry|owned|stage|arrival_start|arrival_sea|drive|hold|release|station|case|part_done|part_failed|done|failed|runway_placed|runway_phase|spawn |spawn_given_over|movement_markers|movement_phase|movement_seat|movement_spawn|movement_player|movement_incident|reverse_key_captain|reverse_key_phase|deck_frame_setup|deck_frame_phase|deck_frame_left_deck|deck_drive_setup|deck_drive_seated|deck_drive_phase|deck_drive_left_deck|deck_lock_setup|deck_lock_phase|deck_lock_event|deck_lock_push|deck_mp_setup|deck_mp_found|deck_mp_entry|deck_mp_phase|penetration_speed|penetration_case|penetration_round)'

Write-Output "$Boat $Check check: $session"
$outcome = $null
try {
    foreach ($machine in $machines) {
        if (!$machine.StartAfter) { Start-Machine $machine }
    }
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while (!$outcome -and (Get-Date) -lt $deadline) {
        foreach ($machine in $machines) {
            if (!$machine.Process) {
                $source = $machines[0]
                if ($machine.Name -eq 'client2') { $source = $machines[1] }
                $gate = @(Get-MachineLogs $source) | Select-Object -First 1
                if ($gate -and (Select-String -LiteralPath $gate -SimpleMatch $machine.StartAfter -Quiet)) { Start-Machine $machine }
                continue
            }
            # Observe exit before reading logs so its final writes are included in that read.
            $machine.Process.Refresh()
            $exited = $machine.Process.HasExited
            if ($machine -eq $machines[0]) { $authorityExited = $exited }
            foreach ($log in (Get-MachineLogs $machine)) {
                $fatal = Select-String -LiteralPath $log -Pattern $fatalPattern | Select-Object -First 1
                if ($fatal) { $outcome = "FAILED on $($machine.Name): $($fatal.Line.Trim())"; break }
                $done = Select-String -LiteralPath $log -SimpleMatch $donePattern | Select-Object -Last 1
                if ($done) { $machine.Done = $done.Line.Trim() }
            }
            if ($outcome) { break }
            if (!$machine.Done -and $exited) { $outcome = "FAILED: $($machine.Name) exited with code $($machine.Process.ExitCode)"; break }
        }
        if (!$outcome -and !@($verdictMachines | Where-Object { !$_.Done }).Count) {
            # This check requests shutdown itself; its PASS line must survive native world cleanup.
            if ($Check -eq 'physics-block' -and $machines[0].Done -match 'result=PASS') {
                $authority = $machines[0]
                if (!$authorityExited) {
                    Start-Sleep -Seconds 2
                    continue
                }
                if ($authority.Process.ExitCode -ne 0) { $outcome = "FAILED: $($authority.Name) exited with code $($authority.Process.ExitCode)"; break }
            }
            Start-Sleep -Seconds 2
            $outcome = 'done'
        }
        if (!$outcome) { Start-Sleep -Seconds 2 }
    }
    if (!$outcome) {
        $pending = @($verdictMachines | Where-Object { !$_.Done } | ForEach-Object { $_.Name }) -join ', '
        if (!$pending) { $pending = 'check' }
        $outcome = "FAILED: $pending did not complete within $TimeoutSeconds s"
    }
}
finally {
    foreach ($machine in @($machines | Sort-Object Name)) { Stop-OwnedProcess $machine.Process $machine.CommandLineMark }
}

$passed = $outcome -eq 'done' -and !@($verdictMachines | Where-Object { $_.Done -notmatch 'CBMC event=done .*result=PASS' }).Count
$summary = @()
if ($observerCoverageCheck) {
    if ($Observer) { $summary += 'scope: server + observer' }
    else { $summary += 'scope: server only (diagnostic; observer assertions not run)' }
}
foreach ($machine in $machines) {
    $scriptLog = @(Get-MachineLogs $machine) | Select-Object -First 1
    if ($scriptLog) {
        $summary += @(Select-String -LiteralPath $scriptLog -Pattern $summaryPattern | ForEach-Object { "$($machine.Name): " + ($_.Line -replace '^.*?CBMC ', '') })
    }
}
if ($outcome -eq 'done') { $outcome = (@($machines | ForEach-Object { "$($_.Name) $($_.Done -replace '^.*?CBMC ', '')" }) -join '; ') }
$summary += "outcome: $outcome"
if ($PlayClients -gt 1) {
    $summary += @(& python (Join-Path $PSScriptRoot 'Check-CBM_DeckPeers.py') $session --check $Check)
    if ($LASTEXITCODE -ne 0) { $passed = $false }
}
if ($workbenchCheck) {
    $captured = Join-Path $workbenchProfile "CatalinaBoatMixerChecks/$runId"
    $shots = Join-Path $session 'shots'
    if (Test-Path -LiteralPath $captured) {
        New-Item -ItemType Directory -Force -Path $shots | Out-Null
        Copy-Item -Path (Join-Path $captured '*.png') -Destination $shots
        $summary += @(Get-ChildItem -LiteralPath $shots -Filter '*.png' | ForEach-Object { "picture: $($_.FullName)" })
    }
}
if ($Observer -and $Check -eq 'flooding') {
    $captured = Join-Path $clientProfile "profile/CBMFlooding/$runId"
    $shots = Join-Path $session 'observer-shots'
    if (Test-Path -LiteralPath $captured) {
        New-Item -ItemType Directory -Force -Path $shots | Out-Null
        Get-ChildItem -LiteralPath $captured -Filter '*.bmp' -File | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $shots
        }
        $summary += @(Get-ChildItem -LiteralPath $shots -Filter '*.bmp' | ForEach-Object { "observer picture: $($_.FullName)" })
    }
}
[IO.File]::WriteAllLines((Join-Path $session 'summary.txt'), [string[]]$summary, $utf8)
$summary | Write-Output
if (!$passed) { exit 1 }
