[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$WorldPath,
    [switch]$IfMissing
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$world = (Resolve-Path -LiteralPath $WorldPath).Path
$project = Find-OwningProject (Split-Path $world -Parent)
$projectRoot = Split-Path $project -Parent
$projectId = [regex]::Match((Get-Content -LiteralPath $project -Raw), '\bID "([^"]+)"').Groups[1].Value
$worldAlias = '$' + $projectId + ':' + $world.Substring($projectRoot.Length + 1).Replace('\', '/')

# This is a missing-cache check, not a substitute for refresh after authoring edits.
function Test-CachePresent {
    if (!(Test-Path -LiteralPath (Join-Path $projectRoot 'resourceDatabase.rdb'))) { return $false }
    $roots = @{}
    foreach ($item in Get-EnfusionProjects (Get-EnfusionWorkspaceRoot)) {
        $id = [regex]::Match((Get-Content -LiteralPath $item.FullName -Raw), '\bID "([^"]+)"').Groups[1].Value
        $roots[$id] = $item.DirectoryName
    }
    $pending = New-Object 'System.Collections.Generic.Queue[string]'
    $pending.Enqueue($world)
    $visited = @{}
    $databases = @{}
    $binary = [Text.Encoding]::GetEncoding(28591)
    while ($pending.Count) {
        $file = $pending.Dequeue()
        if ($visited.ContainsKey($file)) { continue }
        $visited[$file] = $true
        $text = Get-Content -LiteralPath $file -Raw
        if ($file.EndsWith('.ent')) {
            $layers = Join-Path (Split-Path $file -Parent) (([IO.Path]::GetFileNameWithoutExtension($file)) + '_Layers')
            if (Test-Path -LiteralPath $layers) {
                foreach ($layer in Get-ChildItem -LiteralPath $layers -Filter '*.layer' -Recurse) { $pending.Enqueue($layer.FullName) }
            }
            foreach ($parent in [regex]::Matches($text, '\bParent "\{[0-9A-F]+\}([^"]+)"')) {
                foreach ($root in $roots.Values) {
                    $path = Join-Path $root $parent.Groups[1].Value
                    if (Test-Path -LiteralPath $path) { $pending.Enqueue($path) }
                }
            }
        }
        if ([regex]::Matches($text, '\bm_sOutputDirectory\b').Count -gt [regex]::Matches($text, '\bm_rSnapshot "\{').Count) { return $false }
        foreach ($reference in [regex]::Matches($text, '"\{([0-9A-F]{16})\}(Prefabs/Generated/([^/]+)/[^"]+)"')) {
            $root = $roots[$reference.Groups[3].Value]
            if (!$root -or !(Test-Path -LiteralPath (Join-Path $root 'resourceDatabase.rdb'))) { return $false }
            if (!$databases.ContainsKey($root)) {
                $databases[$root] = $binary.GetString([IO.File]::ReadAllBytes((Join-Path $root 'resourceDatabase.rdb')))
            }
            # Servers resolve GUIDs through the database, not loose .meta files.
            $guidBytes = [BitConverter]::GetBytes([Convert]::ToUInt64($reference.Groups[1].Value, 16))
            if (!$databases[$root].Contains($binary.GetString($guidBytes))) { return $false }
            $path = Join-Path $root $reference.Groups[2].Value
            if (!(Test-Path -LiteralPath $path) -or !(Test-Path -LiteralPath ($path + '.meta'))) { return $false }
            if (!(Get-Content -LiteralPath ($path + '.meta') -Raw).Contains($reference.Value)) { return $false }
            $pending.Enqueue($path)
        }
    }
    return $true
}
if ($IfMissing -and (Test-CachePresent)) { return }

$launcher = Join-Path ($projectRoot -replace '[\\/]addon$', '') ('tools/Open-World-' + [IO.Path]::GetFileNameWithoutExtension($world) + '.cmd')
if (!(Test-Path -LiteralPath $launcher)) { throw "Missing owning world launcher: $launcher" }
$reservation = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$reservation.Start()
$port = $reservation.LocalEndpoint.Port
$reservation.Stop()
$process = $null
$prepared = $false
try {
    $output = (& $launcher -NetAPIPort $port -PassThru | Out-String)
    Write-Host $output.Trim()
    $match = [regex]::Match($output, 'Workbench \(PID (\d+)\)')
    if (!$match.Success) { throw 'Workbench launcher did not return a process ID.' }
    $process = Get-Process -Id ([int]$match.Groups[1].Value)
    $command = (Get-CimInstance Win32_Process -Filter "ProcessId = $($process.Id)").CommandLine
    if ($command.IndexOf($world, [StringComparison]::OrdinalIgnoreCase) -lt 0) { throw 'Workbench process does not belong to the requested world.' }
    $deadline = (Get-Date).AddMinutes(2)
    do {
        if ($process.HasExited) { throw 'Workbench exited during preparation.' }
        $listener = Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue
        if ($listener) { break }
        Start-Sleep -Milliseconds 500
    } while ((Get-Date) -lt $deadline)
    if (!$listener -or @($listener.OwningProcess | Select-Object -Unique) -ne $process.Id) { throw 'Private Workbench listener ownership could not be verified.' }
    & python (Join-Path $PSScriptRoot 'Refresh-ArenaSnapshot.py') --all --sweep --keep-references --port $port --world $worldAlias --timeout 600
    if ($LASTEXITCODE) { throw 'Snapshot cache preparation failed; the run was not started.' }
    $prepared = $true
}
finally {
    if ($process -and !$process.HasExited) {
        $current = Get-CimInstance Win32_Process -Filter "ProcessId = $($process.Id)"
        if ($current -and $current.CommandLine.IndexOf($world, [StringComparison]::OrdinalIgnoreCase) -ge 0 -and (Get-Process -Id $process.Id).StartTime -eq $process.StartTime) {
            $closeDeadline = (Get-Date).AddSeconds(30)
            # A failed preparation has nothing to persist, and its unsaved world holds the close.
            while ($prepared -and (Get-Date) -lt $closeDeadline) {
                # World Editor and Resource Manager are separate top-level windows.
                [void](Get-Process -Id $process.Id).CloseMainWindow()
                if ($process.WaitForExit(1000)) { break }
            }
            if (!$process.HasExited) {
                Stop-OwnedProcess $process $world
                if ($prepared) { throw 'Workbench did not close normally; resource database persistence is unverified.' }
            }
        }
    }
}
if (!(Test-CachePresent)) { throw 'Prepared snapshot cache or resource database is incomplete.' }
