<#
.SYNOPSIS
Measures three completed Everon matches per sample. See MilSlopCore/docs/product/operations/PERF_ROTATION.md.

.PARAMETER Bots
Total player capacity (1 to 128). Each enabled team needs at least one seat.

.PARAMETER BotShare
Comma-separated matchupId:percent overrides for this run.

.PARAMETER WarmupSeconds
Global countdown in seconds. Zero skips the countdown.

.PARAMETER CommandOnly
Prepare the profile and print the launch command.

.PARAMETER SummarizeLog
Summarize an existing console.log without launching.
#>
[CmdletBinding()]
param(
    [string]$ServerExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe',
    [string]$AddonsDir = '',
    [int]$Bots = 120,
    [string]$BotShare,
    [ValidateRange(0,300)][int]$WarmupSeconds,
    [int]$Rotations = 1,
    [int]$MaxFps = 120,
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
    & (Join-Path $repoRoot 'milslop/enfusion_addons/MilSlopCore/tools/Prepare-ArenaSnapshotCache.ps1') -WorldPath (Join-Path $repoRoot 'milslop/enfusion_addons/MilSlopEveron/addon/Worlds/MS_Everon.ent') -IfMissing
}
$arguments = @('--server-exe', $ServerExe, '--bots', $Bots, '--rotations', $Rotations, '--max-fps', $MaxFps, '--timeout-minutes', $TimeoutMinutes)
if ($AddonsDir) { $arguments += @('--addons-dir', $AddonsDir) }
if ($BotShare) { $arguments += @('--bot-share', $BotShare) }
if ($PSBoundParameters.ContainsKey('WarmupSeconds')) { $arguments += @('--warmup-seconds', $WarmupSeconds) }
if ($ProfileDir) { $arguments += @('--profile-dir', $ProfileDir) }
if ($ExtraArgs) { $arguments += "--extra-args=$ExtraArgs" }
if ($CommandOnly) { $arguments += '--command-only' }
if ($SummarizeLog) { $arguments += @('--summarize-log', $SummarizeLog) }
if ($Attended) { $arguments += '--attended' }
if ($NoLedger) { $arguments += '--no-ledger' }
if ($LedgerDir) { $arguments += @('--ledger-dir', $LedgerDir) }
& python (Join-Path $PSScriptRoot 'Invoke-PerfRotation.py') @arguments
if ($LASTEXITCODE) { throw 'Performance rotation failed.' }
