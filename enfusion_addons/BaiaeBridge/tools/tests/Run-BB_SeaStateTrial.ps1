[CmdletBinding()]
param(
    [string]$LauncherPath,
    [string]$ServerDirectory,
    [string]$WorkshopDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons'),
    [ValidateRange(120, 7200)][int]$TimeoutSeconds = 1200
)

$runner = Join-Path $PSScriptRoot 'Run-BB_Suite.ps1'
$paths = @('-WorkshopDirectory', $WorkshopDirectory)
if ($PSBoundParameters.ContainsKey('ServerDirectory')) { $paths += @('-ServerDirectory', $ServerDirectory) }
if ($PSBoundParameters.ContainsKey('LauncherPath')) { $paths += @('-LauncherPath', $LauncherPath) }
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner -Suite Sea -TimeoutSeconds $TimeoutSeconds @paths
exit $LASTEXITCODE
