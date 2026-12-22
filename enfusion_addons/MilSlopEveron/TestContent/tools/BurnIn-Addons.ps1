# The caller supplies $ServerHost, $ssh, $scp, $sshOptions and $remoteScript.
function Get-DirectoryFingerprint([string]$Directory) {
    $prefix = $Directory.TrimEnd('\') + '\'
    [string[]]$entries = @(Get-EnfusionProjectFiles $Directory | ForEach-Object {
        '{0}|{1}|{2}' -f $_.FullName.Substring($prefix.Length), $_.Length, $_.LastWriteTimeUtc.Ticks })
    [Array]::Sort($entries, [StringComparer]::Ordinal)
    $hash = [Security.Cryptography.SHA1]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($entries -join "`n"))
    return -join ($hash | ForEach-Object { $_.ToString('x2') })
}

# Ends a call to the server host after two minutes, so a stuck connection cannot keep a run from ending; the
# slowest call, stop, waits up to 75 s for the server to exit. Sets LASTEXITCODE like a native call.
function Invoke-Limited([string]$Program, [string[]]$Arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new($Program, (@($Arguments | ForEach-Object { Quote-Argument $_ }) -join ' '))
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.WorkingDirectory = (Get-Location).ProviderPath
    $process = [Diagnostics.Process]::Start($start)
    try {
        $output = $process.StandardOutput.ReadToEndAsync()
        if (!$process.WaitForExit(120000)) {
            $process.Kill()
            throw "'$(Split-Path -Leaf $Program) $($Arguments -join ' ')' did not finish within two minutes."
        }
        $global:LASTEXITCODE = $process.ExitCode
        return @($output.Result -split '\r?\n' | Where-Object { $_ })
    } finally { $process.Dispose() }
}

function Invoke-Server([string]$Command) {
    $output = Invoke-Limited $ssh (@('-n') + $sshOptions + $ServerHost + $Command)
    if ($LASTEXITCODE -ne 0) { throw "${ServerHost}: '$Command' failed with exit code $LASTEXITCODE." }
    return @($output)
}

function Invoke-BurnIn([string]$Arguments) { return Invoke-Server "bash $remoteScript $Arguments" }

function Read-Values([object[]]$Lines) {
    $values = @{}
    foreach ($line in $Lines) { if ($line -match '^(\w+)=(.*)$') { $values[$Matches[1]] = $Matches[2] } }
    return $values
}

# scp would read a drive letter as a host name, so copy by relative name.
function Send-Directory([string]$Source, [string]$Destination) {
    Push-Location -LiteralPath (Split-Path -Parent $Source)
    try { & $scp @sshOptions -r -q (Split-Path -Leaf $Source) "${ServerHost}:$Destination" }
    finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { throw "Copying $Source to $ServerHost failed." }
}

function Get-BurnInAddons($Graph, $RepositoryPrefix, $Workshop) {
    $addons = [ordered]@{}
    $stale = @()
    $incomplete = @()
    foreach ($guid in $graph.LoadedGuids) {
        if (!$graph.RepositoryProjects.ContainsKey($guid)) { throw "Add-on $guid is in neither the repository nor $workshop." }
        $directory = Split-Path -Parent $graph.RepositoryProjects[$guid]
        $name = Split-Path -Leaf ($directory -replace '[\\/]addon$', '')
        if ($name -eq 'TestContent' -and $guid -ne $graph.ProjectGuid) { $name += "-$guid" }
        if ($addons.Contains($name)) { throw "Two add-ons share the directory name $name; the server cache keeps them side by side." }
        $addons[$name] = $directory
        if (!$directory.StartsWith($repositoryPrefix, [StringComparison]::OrdinalIgnoreCase)) { continue }
        $files = @(Get-EnfusionProjectFiles $directory)
        # An incomplete checkout would replace the host's shared copy, which every later run mounts.
        $tracked = @(& git -C $directory -c core.quotePath=false ls-files -- .)
        if ($LASTEXITCODE -ne 0) { throw "Listing the tracked files of $name failed; no add-ons were uploaded." }
        $nested = @($tracked | Where-Object { $_ -match '/[^/]+\.gproj$' } | ForEach-Object { $_.Substring(0, $_.LastIndexOf('/') + 1) })
        $present = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
        foreach ($file in $files) { [void]$present.Add($file.FullName.Substring($directory.Length + 1).Replace('\', '/')) }
        $absent = @($tracked | Where-Object { $path = $_; !$present.Contains($path) -and $path -notmatch '(^|/)(\.git|\.claude|\.codex|\.codex-build|docs|tools)/' -and !@($nested | Where-Object { $path.StartsWith($_) }).Count })
        if ($absent.Count) { $incomplete += "$name lacks $($absent.Count), such as $($absent[0])" }
        $pointers = @($files | Where-Object {
            $_.Length -lt 1024 -and [IO.File]::ReadAllText($_.FullName).StartsWith('version https://git-lfs.github.com/spec/v1')
        })
        if ($pointers.Count) {
            $gitRoot = & git -C $directory rev-parse --show-toplevel
            if ($LASTEXITCODE -ne 0) { throw "Could not find the Git repository for $name." }
            $paths = @($pointers | ForEach-Object { $_.FullName.Substring($gitRoot.Length + 1).Replace('\', '/') })
            & git -C $gitRoot lfs checkout -- @paths | Write-Host
            if ($LASTEXITCODE -ne 0) { throw "Git LFS checkout failed for $name; no add-ons were uploaded." }
            foreach ($pointer in $pointers) {
                $pointer.Refresh()
                if ($pointer.Length -lt 1024 -and [IO.File]::ReadAllText($pointer.FullName).StartsWith('version https://git-lfs.github.com/spec/v1')) {
                    throw "Git LFS content is missing from the local cache for $($pointer.FullName); no add-ons were uploaded."
                }
            }
        }
        # A dedicated server does not scan .meta files; resources missing from the cache break replication.
        $database = Join-Path $directory 'resourceDatabase.rdb'
        if (!(Test-Path -LiteralPath $database -PathType Leaf)) { $stale += "$name has no resourceDatabase.rdb"; continue }
        $missing = @(Get-MissingDatabaseResources $database $files)
        if ($missing.Count) { $stale += "$name lacks $($missing.Count), such as $($missing[0].FullName.Substring($directory.Length + 1))" }
    }
    if ($incomplete.Count) { throw "Tracked files are missing from this checkout; restore them before a burn-in. No add-ons were uploaded: $($incomplete -join '; ')." }
    if ($stale.Count) { throw "Open $([IO.Path]::GetFileNameWithoutExtension($graph.RepositoryProjects[$graph.ProjectGuid])) in Workbench so it refreshes the resource databases: $($stale -join '; ')." }
    return $addons
}

function Sync-BurnInAddons($Addons, $Staging) {
    $remoteFingerprints = @{}
    foreach ($line in (Invoke-BurnIn 'fingerprints')) {
        $parts = "$line" -split ' ', 2
        if ($parts.Count -eq 2) { $remoteFingerprints[$parts[0]] = $parts[1] }
    }
    foreach ($name in $addons.Keys) {
        $fingerprint = Get-DirectoryFingerprint $addons[$name]
        if ($remoteFingerprints[$name] -eq $fingerprint) { continue }
        Write-Output "Copying $name to $ServerHost."
        Invoke-BurnIn "receive $name" | Out-Null
        $uploadDirectory = Join-Path $Staging $name
        $sourcePrefix = $addons[$name].TrimEnd('\') + '\'
        foreach ($file in Get-EnfusionProjectFiles $addons[$name]) {
            $destination = Join-Path $uploadDirectory $file.FullName.Substring($sourcePrefix.Length)
            [IO.Directory]::CreateDirectory((Split-Path -Parent $destination)) | Out-Null
            Copy-Item -LiteralPath $file.FullName -Destination $destination
        }
        Send-Directory $uploadDirectory 'reforger/burnin/addons/.incoming/'
        Invoke-BurnIn "commit $name $fingerprint" | Out-Null
    }
    Invoke-BurnIn ('prune ' + (@($addons.Keys) -join ' '))
}
