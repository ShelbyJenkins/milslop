[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$repository = Get-EnfusionWorkspaceRoot
if (Get-Command Restore-WorktreeResources -CommandType Function -ErrorAction SilentlyContinue) { Restore-WorktreeResources $repository }
if (!$env:REFORGER_ADDONS) { $env:REFORGER_ADDONS = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons' }
& python (Join-Path $PSScriptRoot 'Run-MS_CoreTests.py')
exit $LASTEXITCODE
