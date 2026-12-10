[CmdletBinding()]
param([Parameter(Mandatory)][string]$ProjectPath)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$project = (Resolve-Path -LiteralPath $ProjectPath).Path
$root = Split-Path $project -Parent
$id = [regex]::Match((Get-Content -LiteralPath $project -Raw), '\bID "([^"]+)"').Groups[1].Value
$output = Join-Path ([IO.Path]::GetTempPath()) ($id + '-Build-' + [Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($output)
$logs = Join-Path $output 'logs'
[void][IO.Directory]::CreateDirectory($logs)
$process = & (Join-Path $PSScriptRoot '../../tools/Open-EnfusionWorld.ps1') -ProjectPath $project -Hidden -PassThru -EngineArgs @('-wbModule=ResourceManager', '-builddata', 'PC', $output, $id, '-metaFiles', '-logsDir', $logs)
try {
    if (!$process.WaitForExit(600000)) { throw "Data build timed out. See $output" }
    if ($process.ExitCode -ne 0) { throw "Data build failed ($($process.ExitCode)). See $output" }
    # A successful process exit alone does not prove that Workbench ran a build.
    if (!(Test-Path -LiteralPath (Join-Path $output 'resourceDatabase.rdb'))) { throw "Data build produced no resource database. See $output" }
    $cache = Join-Path $root ('Prefabs/Generated/' + $id)
    foreach ($file in Get-ChildItem -LiteralPath $cache -Filter '*.et' -Recurse -ErrorAction Ignore) {
        $relative = $file.FullName.Substring($root.Length + 1)
        if (!(Test-Path -LiteralPath (Join-Path $output $relative))) { throw "Generated resource absent from build: $relative" }
    }
    Write-Output "Built and checked snapshot resources: $output"
}
finally { Stop-OwnedProcess $process $output }
