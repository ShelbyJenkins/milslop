[CmdletBinding()]
param(
    [string]$LauncherPath,
    [string]$ServerDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger Server',
    [string]$WorkshopDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons'),
    [ValidateRange(120, 7200)][int]$TimeoutSeconds = 420
)

$runner = Join-Path $PSScriptRoot 'Run-BB_Suite.ps1'
$paths = @('-ServerDirectory', $ServerDirectory, '-WorkshopDirectory', $WorkshopDirectory)
if ($PSBoundParameters.ContainsKey('LauncherPath')) { $paths += @('-LauncherPath', $LauncherPath) }
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner -Suite Swing -TimeoutSeconds $TimeoutSeconds @paths
exit $LASTEXITCODE
