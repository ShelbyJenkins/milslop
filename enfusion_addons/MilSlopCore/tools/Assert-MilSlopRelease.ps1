<#
.SYNOPSIS
Release gate: proves every shipping Mil Slop world starts, so no match can
fail on authored configuration.

.DESCRIPTION
Runs four checks in order:

1. Static data: no test project in a shipping world's dependency closure,
   and nothing in the data a shipping
   world loads that places a test-only class or enables the Survivor test
   evacuation.
2. Workbench script validation of each shipping world's project closure.
3. A dedicated-server boot of every shipping world, found from the shipping
   projects' mission headers. A world passes when the host logs
   MS_HOST event=configuration_accepted, which it does only after every startup
   check in MS_StartupValidator has passed.
4. The server and the Workbench startup plugin must accept the pooled control
   race and reject the deliberately broken race settings.

Prints one MILSLOP_RELEASE line per check and exits 1 when any fails. Server
runs bind loopback ports chosen at random, so another session's server or
Workbench Play is unaffected. Each run stops only the process it started.
Profiles and logs stay in the temporary folder.
#>
[CmdletBinding()]
param(
    [string]$ServerExecutable,
    [string]$WorkbenchExecutable,
    [string]$GameAddonsDir
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
if (!$ServerExecutable) { $ServerExecutable = (Get-ReforgerInstallation server).path }
if (!$WorkbenchExecutable) { $WorkbenchExecutable = (Get-ReforgerInstallation workbench).path }
if (!$GameAddonsDir) { $GameAddonsDir = (Get-ReforgerInstallation game).addons_dir }
$repository = Get-EnfusionWorkspaceRoot

$roots = @(Get-RepositoryAddonSearchRoots $repository)
$documents = Get-EnfusionDocumentsDirectory
$workshop = Join-Path $documents 'My Games/ArmaReforger/addons'
if (!$env:REFORGER_ADDONS) { $env:REFORGER_ADDONS = $workshop }
$wbRoots = ($roots + @($GameAddonsDir, $workshop)) -join ','
$wbLogs = Join-Path $documents 'My Games/ArmaReforgerWorkbench/logs'
& python (Join-Path $PSScriptRoot 'Assert-MilSlopRelease.py') --server $ServerExecutable --workbench $WorkbenchExecutable --workbench-addons $wbRoots --workbench-logs $wbLogs
exit $LASTEXITCODE
