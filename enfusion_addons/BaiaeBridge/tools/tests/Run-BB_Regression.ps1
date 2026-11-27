[CmdletBinding()]
param(
    [string]$LauncherPath,
    [string]$ServerDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger Server',
    [string]$WorkshopDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons')
)

$ErrorActionPreference = 'Stop'
$runner = Join-Path $PSScriptRoot 'Run-BB_Suite.ps1'
$paths = @('-ServerDirectory', $ServerDirectory, '-WorkshopDirectory', $WorkshopDirectory)
if ($PSBoundParameters.ContainsKey('LauncherPath')) { $paths += @('-LauncherPath', $LauncherPath) }
$failed = @()
foreach ($suite in @('BB', 'Sea')) {
    $timeout = 900
    if ($suite -eq 'Sea') { $timeout = 1200 }
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner -Suite $suite -TimeoutSeconds $timeout @paths
    if ($LASTEXITCODE -ne 0) { $failed += $suite }
}
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'Run-BB_PhysicsAB.ps1') @paths
if ($LASTEXITCODE -ne 0) { $failed += 'Benchmark' }
if ($failed.Count) {
    Write-Output ('BB_REGRESSION result=FAIL suites=' + ($failed -join ','))
    exit 1
}
Write-Output 'BB_REGRESSION result=PASS suites=BB,Sea,Benchmark'
