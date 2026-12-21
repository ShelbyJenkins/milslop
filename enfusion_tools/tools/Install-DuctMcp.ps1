#Requires -Version 5.1
param(
    [string]$Destination = (Join-Path ([Environment]::GetFolderPath('UserProfile')) '.duct-tale-enfusion\mcp')
)
$ErrorActionPreference = 'Stop'
$Destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
$programs = 'duct-tale-enfusion-host', 'duct-tale-enfusion-mcp-proxy'
$installedFiles = foreach ($program in $programs) { Join-Path $Destination "$program.exe" }

function Assert-InstallIdle {
    $filter = ($programs | ForEach-Object { "Name = '$_.exe'" }) -join ' OR '
    $running = @(Get-CimInstance Win32_Process -Filter $filter | Where-Object { $_.ExecutablePath -in $installedFiles })
    if (!$running.Count) { return }

    foreach ($process in $running) {
        # A process that started after its child only reuses the parent's ID.
        $parent = Get-CimInstance Win32_Process -Filter "ProcessId = $($process.ParentProcessId)" |
            Where-Object { $_.CreationDate -le $process.CreationDate }
        $parentName = if ($parent) { $parent.Name } else { '<exited>' }
        Write-Host ('{0} PID {1}, started {2:o}, parent {3} PID {4}' -f
            $process.Name, $process.ProcessId, $process.CreationDate, $parentName, $process.ParentProcessId)
    }
    throw 'Close those agent sessions before running Install-DuctMcp.cmd again.'
}

Assert-InstallIdle
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $artifacts = @{}
    cargo build --locked --release -p duct-mcp-enfusion --bin $programs[0] --bin $programs[1] --message-format=json-render-diagnostics |
        ForEach-Object {
            $record = $_ | ConvertFrom-Json
            if ($record.reason -eq 'compiler-artifact' -and $record.executable -and $record.target.name -in $programs) {
                $artifacts[$record.target.name] = $record.executable
            }
        }
    if ($LASTEXITCODE -ne 0) { throw "Cargo build failed with exit code $LASTEXITCODE." }
    if ($artifacts.Count -ne $programs.Count) { throw 'Cargo did not report both release executables.' }
}
finally { Pop-Location }

[void][IO.Directory]::CreateDirectory($Destination)
$installed = @()
try {
    # Windows refuses these unshared handles while either program runs, and refuses to start
    # either program until both hold the new build.
    foreach ($file in $installedFiles) { $installed += [IO.File]::Open($file, 'OpenOrCreate', 'Write', 'None') }
    foreach ($index in 0..1) {
        $built = [IO.File]::OpenRead($artifacts[$programs[$index]])
        try {
            $built.CopyTo($installed[$index])
            $installed[$index].SetLength($built.Length)
        }
        finally { $built.Dispose() }
    }
}
catch {
    Assert-InstallIdle
    throw
}
finally { foreach ($stream in $installed) { $stream.Dispose() } }
Write-Host "Installed Duct MCP in $Destination"
