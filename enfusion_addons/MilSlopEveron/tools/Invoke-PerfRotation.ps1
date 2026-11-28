<#
.SYNOPSIS
Runs the Mil Slop performance rotation on a headless
dedicated server, summarizes the telemetry, and keeps local comparison records.

.DESCRIPTION
Launches MS_Everon on the diagnostic dedicated server with the
-msMaxPlayersOverride capacity override, the checked-in perf-rotation AL
runtime configuration, and -vdepSpawnPerf
frame telemetry. Polls the console log until the playlist has completed one
full rotation per requested repetition (three COMPLETE phases each), stops the
server, and writes a summary built from the MS_HOST phase timeline, the
VDEP_SPAWN_PERF frame windows, and the AL_POPULATION markers.

Every summarized run is appended as one JSON line to perf-runs.jsonl under
-LedgerDir (default: %LOCALAPPDATA%\MilSlop\perf-rotation), and the
human-readable LEDGER.md table is regenerated there. The canonical fixture - capacity
120 with a human slot occupied at every round start, on a clean working
tree - is the only comparison baseline: when the current run matches that
shape, its metrics are compared against the most recent clean attended
record at capacity 120 and threshold breaches are reported as REGRESSION lines.
Other shapes (different capacity, unattended, dirty tree) are recorded but
never compared and never become baselines. Keep these generated records outside
the checkout. Reviewed observations and limits belong in the owning validation
page; raw telemetry is not repository documentation.

Bot counts and backfill limits are authored on playlist entries. The capacity
override cannot scale them. Only runs whose explicit human count plus desired
bots matches capacity at every round start qualify for comparison.

The dedicated run is playerless by default: Aggressive Loitering allows
playerless matches, so the authored bot population rotates unattended. For the
canonical attended case, join the server with a retail client during the
first warm-up and stay through the rotation. Attendance is detected from the
explicit humans field in each round-start marker. This identifies occupied
human slots, not reviewer observation. See
milslop/enfusion_addons/MilSlopCore/docs/product/operations/PERF_ROTATION.md.

.PARAMETER Bots
Connection-capacity override (historical parameter name), between 3 and 128.
Does not author bot counts. Default 120.

.PARAMETER Rotations
Full three-entry playlist rotations to wait for. Default 1.

.PARAMETER CommandOnly
Generate the profile and fixture, print the launch command, and exit without
launching. Use this to host an attended run yourself, then summarize with
-SummarizeLog to record it.

.PARAMETER SummarizeLog
Skip launching entirely and summarize an existing console.log at this path.
The ledger is appended in this mode too - it is how attended runs are
recorded.

.PARAMETER Attended
Force the attended flag when auto-detection cannot see the observer (for
example a log without population markers). Recorded as forced.

.PARAMETER NoLedger
Skip the ledger append and LEDGER.md regeneration for this run. The baseline
comparison still prints.

.PARAMETER LedgerDir
Local comparison storage outside the checkout. Defaults to
%LOCALAPPDATA%\MilSlop\perf-rotation. Use another external directory to
share or retain a deliberate performance baseline.
#>
[CmdletBinding()]
param(
    [string]$ServerExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe',
    [string]$AddonsDir = '',
    [int]$Bots = 120,
    [int]$Rotations = 1,
    [int]$MaxFps = 60,
    [int]$TimeoutMinutes = 30,
    [string]$ProfileDir = '',
    [string]$ExtraArgs = '',
    [switch]$CommandOnly,
    [string]$SummarizeLog = '',
    [switch]$Attended,
    [switch]$NoLedger,
    [string]$LedgerDir = ''
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$repoRoot = Get-EnfusionWorkspaceRoot
if (-not $AddonsDir -and -not $SummarizeLog) {
    $AddonsDir = (@('D:\SteamLibrary\steamapps\common\Arma Reforger\addons') +
        @(Get-RepositoryAddonSearchRoots $repoRoot) +
        @(Join-Path (Get-EnfusionDocumentsDirectory) 'My Games\ArmaReforger\addons')) -join ','
}
if (!$CommandOnly -and !$SummarizeLog) {
    & (Join-Path $repoRoot 'milslop/enfusion_addons/MilSlopCore/tools/Prepare-ArenaSnapshotCache.ps1') -WorldPath (Join-Path $repoRoot 'milslop/enfusion_addons/MilSlopEveron/Worlds/MS_Everon.ent') -IfMissing
}
$arguments = @('--server-exe', $ServerExe, '--bots', $Bots, '--rotations', $Rotations, '--max-fps', $MaxFps, '--timeout-minutes', $TimeoutMinutes)
if ($AddonsDir) { $arguments += @('--addons-dir', $AddonsDir) }
if ($ProfileDir) { $arguments += @('--profile-dir', $ProfileDir) }
if ($ExtraArgs) { $arguments += "--extra-args=$ExtraArgs" }
if ($CommandOnly) { $arguments += '--command-only' }
if ($SummarizeLog) { $arguments += @('--summarize-log', $SummarizeLog) }
if ($Attended) { $arguments += '--attended' }
if ($NoLedger) { $arguments += '--no-ledger' }
if ($LedgerDir) { $arguments += @('--ledger-dir', $LedgerDir) }
& python (Join-Path $PSScriptRoot 'Invoke-PerfRotation.py') @arguments
if ($LASTEXITCODE) { throw 'Performance rotation failed.' }
