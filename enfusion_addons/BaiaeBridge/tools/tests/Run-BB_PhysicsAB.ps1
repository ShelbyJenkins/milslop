[CmdletBinding()]
param(
    [string]$LauncherPath,
    [string]$ServerDirectory,
    [string]$WorkshopDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons'),
    [string]$SessionDirectory
)

$ErrorActionPreference = 'Stop'
if (!$SessionDirectory) {
    $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('bb-physics-ab-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
}
$SessionDirectory = [IO.Path]::GetFullPath($SessionDirectory)
if (Test-Path -LiteralPath $SessionDirectory) { throw "Use a new session directory: $SessionDirectory" }
[void](New-Item -ItemType Directory -Path $SessionDirectory)
$runner = Join-Path $PSScriptRoot 'Run-BB_Suite.ps1'
$paths = @('-WorkshopDirectory', $WorkshopDirectory)
if ($PSBoundParameters.ContainsKey('ServerDirectory')) { $paths += @('-ServerDirectory', $ServerDirectory) }
if ($PSBoundParameters.ContainsKey('LauncherPath')) { $paths += @('-LauncherPath', $LauncherPath) }
$logs = @{}
foreach ($mode in @('On', 'Off')) {
    $session = Join-Path $SessionDirectory $mode
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner -Suite ('Benchmark' + $mode) -SessionDirectory $session -TimeoutSeconds 420 @paths
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $logs[$mode] = @{}
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $session 'summary.txt'))) {
        $pair = $line -split '=', 2
        if ($pair.Count -eq 2 -and $pair[0] -in @('serverLog', 'clientLog')) { $logs[$mode][$pair[0]] = $pair[1] }
    }
    if ($logs[$mode].Count -ne 2) { throw "Missing completed log paths in $session/summary.txt" }
}
$compare = Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests/Compare-PhysicsBenchmark.ps1'
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $compare -ServerOnLog $logs.On.serverLog -ServerOffLog $logs.Off.serverLog -ClientOnLog $logs.On.clientLog -ClientOffLog $logs.Off.clientLog
exit $LASTEXITCODE
