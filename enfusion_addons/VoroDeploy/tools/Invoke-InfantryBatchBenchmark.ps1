<#
.SYNOPSIS
Runs the real infantry benchmark on the diagnostic dedicated server, without Workbench.
.DESCRIPTION
Uses a fresh external profile, waits for completion, and stops only the server
process it starts. Raw logs remain in OutputDirectory for the summary tool.
#>
[CmdletBinding()]
param(
    [string]$ServerExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe',
    [string]$GameAddonsDir = 'D:\SteamLibrary\steamapps\common\Arma Reforger\addons',
    [ValidatePattern('^\d+( \d+)*$')][string]$BatchSizes = '1 2 4 8 16 32',
    [ValidateRange(1, 128)][int]$WaveSize = 32,
    [ValidateSet('frame', 'ordinary')][string]$Pacing = 'frame',
    [ValidateRange(1, 32)][int]$FramePacedBatchLimit = 1,
    [ValidateSet('generated', 'reference', 'disc')][string]$Placement = 'generated',
    [switch]$LogPositions,
    [ValidatePattern('^\d+(\.\d+)?( \d+(\.\d+)?)*$')][string]$Spacing = '1.5',
    [ValidateSet('open', 'obstructed', 'narrow')][string[]]$Scenarios = @('open', 'obstructed', 'narrow'),
    [ValidateRange(4, 256)][int]$Budget = 24,
    [ValidatePattern('^(legacy|deduplicated|distinct)( (legacy|deduplicated|distinct))*$')][string]$Rotations = 'legacy',
    [ValidateRange(1, 20)][int]$Warmups = 2,
    [ValidateRange(1, 200)][int]$Samples = 20,
    [ValidateRange(5, 120)][int]$TrialTimeoutSeconds = 20,
    [ValidateRange(30, 86400)][int]$RunTimeoutSeconds = 3600,
    [ValidateRange(1, 240)][int]$MaxFps = 60,
    [string]$OutputDirectory = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../../..'))
foreach ($batchSize in ($BatchSizes -split ' ')) {
    $size = [int]$batchSize
    if ($size -lt 1 -or $size -gt 32 -or $WaveSize % $size -ne 0) {
        throw 'Every batch size must be between 1 and 32 and divide WaveSize exactly.'
    }
}
if (-not (Test-Path -LiteralPath $ServerExe -PathType Leaf)) { throw "Missing server: $ServerExe" }
if (-not (Test-Path -LiteralPath $GameAddonsDir -PathType Container)) { throw "Missing game addons: $GameAddonsDir" }
. (Join-Path $repoRoot 'EnfusionMods/tools/Enfusion-Projects.ps1')
$addons = (@($GameAddonsDir) + @(Get-RepositoryAddonSearchRoots $repoRoot)) -join ','
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../TestContent/VoroDeployTestContent.gproj')).ProviderPath
if (-not $OutputDirectory) {
    $OutputDirectory = Join-Path $env:TEMP ('vdep-batch-benchmark-' + [Guid]::NewGuid().ToString('N'))
}
$OutputDirectory = [System.IO.Path]::GetFullPath($OutputDirectory)
if ($OutputDirectory -eq $repoRoot -or $OutputDirectory.StartsWith($repoRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be outside the checkout.'
}
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Use a new OutputDirectory for each run.' }
$logsDir = Join-Path $OutputDirectory 'logs'
New-Item -ItemType Directory -Path $logsDir -Force | Out-Null
$world = '$VoroDeployTestContent:Worlds/Testing/VDEP_InfantryBatchBenchmark/VDEP_InfantryBatchBenchmark.ent'
$arguments = '-gproj "{0}" -server "{1}" -addonsDir "{2}" -profile "{3}" -logsDir "{4}" -logLevel debug -maxFPS {5} -noBackend -noThrow -disableCrashReport' -f $project, $world, $addons, $OutputDirectory, $logsDir, $MaxFps
$arguments += ' -vdepBatchBenchSizes "{0}" -vdepBatchBenchSpacing "{1}" -vdepBatchBenchScenarios "{2}" -vdepBatchBenchBudget {3} -vdepBatchBenchWarmups {4} -vdepBatchBenchSamples {5} -vdepBatchBenchTimeout {6}' -f $BatchSizes, $Spacing, ($Scenarios -join ' '), $Budget, $Warmups, $Samples, $TrialTimeoutSeconds
$serverProcess = $null
$arguments += ' -vdepBatchBenchRotations "{0}"' -f $Rotations
$arguments += ' -vdepBatchBenchWaveSize {0} -vdepBatchBenchPacing {1}' -f $WaveSize, $Pacing
$arguments += ' -vdepBatchBenchFrameLimit {0}' -f $FramePacedBatchLimit
$arguments += ' -vdepBatchBenchPlacement {0}' -f $Placement
if ($LogPositions) { $arguments += ' -vdepBatchBenchPositions' }
$complete = $false
$consoleLog = ''
try {
    $serverProcess = Start-Process -FilePath $ServerExe -ArgumentList $arguments -WorkingDirectory (Split-Path -Parent $ServerExe) -PassThru -WindowStyle Hidden
    Write-Host "Dedicated server PID $($serverProcess.Id); profile $OutputDirectory"
    $deadline = (Get-Date).AddSeconds($RunTimeoutSeconds)
    $reported = 0
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        $latestLog = Get-ChildItem -LiteralPath $logsDir -Filter console.log -Recurse | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($latestLog) {
            $consoleLog = $latestLog.FullName
            try { $logText = Get-Content -LiteralPath $consoleLog -Raw } catch { continue }
            $markers = @([regex]::Matches($logText, '(?m)^.*VDEP_BATCH_BENCH .*$', 'Multiline'))
            for ($index = $reported; $index -lt $markers.Count; $index++) { Write-Host $markers[$index].Value }
            $reported = $markers.Count
            if ($logText -match 'VDEP_BATCH_BENCH event=complete schema=1 result=complete') {
                $complete = $true
                break
            }
            if ($logText -match 'VDEP_BATCH_BENCH event=complete schema=1 result=invalid') {
                throw "Benchmark reported invalid results. Inspect $consoleLog"
            }
        }
        if ($serverProcess.HasExited) { throw "Server exited before benchmark completion. Inspect $logsDir" }
    }
    if (-not $complete) { throw "Run deadline reached; partial data must not be compared. Inspect $logsDir" }
    Write-Host "Completed measurement matrix. Summarize this log: $consoleLog"
} finally {
    if ($serverProcess -and -not $serverProcess.HasExited) {
        $serverProcess.Kill()
        $null = $serverProcess.WaitForExit(5000)
    }
}
