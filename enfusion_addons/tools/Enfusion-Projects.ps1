# Project discovery and launch helpers shared by Workbench and development runners.


function Get-EnfusionDocumentsDirectory {
    $documents = [Environment]::GetFolderPath('MyDocuments')
    if (!(Test-Path -LiteralPath (Join-Path $documents 'My Games/ArmaReforger/addons')) -and $env:OneDrive) {
        $oneDriveDocuments = Join-Path $env:OneDrive 'Documents'
        if (Test-Path -LiteralPath (Join-Path $oneDriveDocuments 'My Games/ArmaReforger/addons')) {
            $documents = $oneDriveDocuments
        }
    }
    return $documents
}

# Where Steam installed the game, server or Workbench, as the enfusion-logistics crate finds it. duct-ops
# prints its report; the first use on a PC installs that program for every checkout to share.
function Get-ReforgerInstallation([ValidateSet('game', 'server', 'workbench')][string]$Product) {
    if (!(Get-Command duct-ops -ErrorAction Ignore)) {
        if (!(Get-Command cargo -ErrorAction Ignore)) {
            throw "Pass the $Product's path, or install Rust from https://rustup.rs to have it found."
        }
        Write-Host 'Installing duct-ops, which finds the game. This takes a minute or two, once per PC.'
        Push-Location (Join-Path $PSScriptRoot '../../enfusion_tools')
        try { & cargo install --quiet --locked --path crates/duct-ops-enfusion --features cli }
        finally { Pop-Location }
        if ($LASTEXITCODE) { throw 'Installing duct-ops failed.' }
    }
    $report = duct-ops status installation | ConvertFrom-Json
    $installation = $report.$Product
    if (!$installation.path) { throw "Could not find the ${Product}: $($report.message)$($installation.message)" }
    return $installation
}

function Get-EnfusionWorkspaceRoot {
    $milSlopRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    $parent = Split-Path -Parent $milSlopRoot
    if ((Split-Path -Leaf $milSlopRoot) -eq 'milslop' -and
        (Test-Path -LiteralPath (Join-Path $parent 'EnfusionMods/tools/Workspace-Projects.ps1') -PathType Leaf)) {
        return $parent
    }
    return $milSlopRoot
}

function Find-BoatConfig([string]$Boat) {
    $directories = @(
        (Join-Path $PSScriptRoot '../CatalinaBoatMixer/tools/boats')
        (Join-Path (Get-EnfusionWorkspaceRoot) 'ArmaAssets/tools/boats')
    )
    $configs = @(foreach ($directory in $directories) {
        $path = Join-Path $directory "$Boat.json"
        if (Test-Path -LiteralPath $path -PathType Leaf) { [IO.Path]::GetFullPath($path) }
    })
    if ($configs.Count -ne 1) { throw "Expected one tools/boats/$Boat.json; found $($configs.Count)." }
    return $configs[0]
}

function Get-EnfusionProjects([string]$Root) {
    $start = [IO.DirectoryInfo][IO.Path]::GetFullPath($Root)
    $pending = New-Object 'System.Collections.Generic.Stack[IO.DirectoryInfo]'
    $pending.Push($start)
    $projects = while ($pending.Count) {
        $directory = $pending.Pop()
        $directory.GetFiles('*.gproj')
        foreach ($child in $directory.GetDirectories()) {
            if ($directory -eq $start -and $child.Name -in @('artifacts', 'tmp')) { continue }
            if ($child.Name -notin @('.git', '.claude', '.codex-build', 'vendor', 'docs', 'tools', 'enfusion_tools') -and
                !($child.Attributes -band [IO.FileAttributes]::ReparsePoint)) { $pending.Push($child) }
        }
    }
    $projects | Sort-Object FullName
}

function Get-RepositoryAddonSearchRoots([string]$RepositoryRoot) {
    if (Get-Command Restore-WorktreeResources -CommandType Function -ErrorAction SilentlyContinue) {
        Restore-WorktreeResources $RepositoryRoot
    }
    # Enfusion discovers projects only in the direct children of each search root.
    Get-EnfusionProjects $RepositoryRoot | ForEach-Object { $_.Directory.Parent.FullName } | Sort-Object -Unique
}

function Get-EnfusionProjectFiles([string]$Directory) {
    $pending = New-Object 'System.Collections.Generic.Stack[IO.DirectoryInfo]'
    $pending.Push([IO.DirectoryInfo][IO.Path]::GetFullPath($Directory))
    while ($pending.Count) {
        $current = $pending.Pop()
        $current.GetFiles()
        foreach ($child in $current.GetDirectories()) {
            # Nested projects and authoring tools have their own distribution boundary.
            if ($child.Name -notin @('.git', '.claude', '.codex', '.codex-build', 'docs', 'tools') -and
                !($child.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
                !$child.GetFiles('*.gproj').Count) { $pending.Push($child) }
        }
    }
}

function Find-OwningProject([string]$StartDirectory, [string]$StopDirectory = (Get-EnfusionWorkspaceRoot)) {
    $current = [IO.DirectoryInfo][IO.Path]::GetFullPath($StartDirectory)
    $stop = [IO.Path]::GetFullPath($StopDirectory).TrimEnd('\')
    while ($current -and ($current.FullName -eq $stop -or $current.FullName.StartsWith($stop + '\', [StringComparison]::OrdinalIgnoreCase))) {
        $projects = @($current.GetFiles('*.gproj'))
        if ($projects.Count -eq 1) { return $projects[0].FullName }
        if ($projects.Count -gt 1) { throw "More than one .gproj in $($current.FullName)." }
        $current = $current.Parent
    }
    throw "No owning project found for $StartDirectory."
}

function Find-WorldProject([string]$Resource, [string]$WorkspaceRoot) {
    $worldPath = $Resource -replace '^\{[0-9A-Fa-f]{16}\}', ''
    $owners = @(Get-EnfusionProjects $WorkspaceRoot | Where-Object {
        Test-Path -LiteralPath (Join-Path $_.DirectoryName $worldPath) -PathType Leaf })
    if ($owners.Count -ne 1) { throw "$worldPath lies in $($owners.Count) projects instead of one." }
    return $owners[0].FullName
}

function Get-WorldAddonGuids([string]$WorldPath) {
    $workspace = Get-EnfusionWorkspaceRoot
    $project = Find-OwningProject (Split-Path -Parent $WorldPath) $workspace
    $projectName = [IO.Path]::GetFileNameWithoutExtension($project)
    $directory = Split-Path -Parent $project
    while ($directory -and $directory -ne $workspace) {
        $directory = Split-Path -Parent $directory
        $manifest = Join-Path $directory "tools/world-addons/$projectName.json"
        if (Test-Path -LiteralPath $manifest -PathType Leaf) {
            $worlds = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
            return $worlds.([IO.Path]::GetFileNameWithoutExtension($WorldPath)) |
                Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
        }
    }
}

function Get-EnfusionProjectGraph([string]$Project, [string[]]$SearchRoots, [string[]]$AdditionalGuids = @()) {
    $repositoryProjects = @{}
    foreach ($searchRoot in $SearchRoots) {
        if (!(Test-Path -LiteralPath $searchRoot -PathType Container)) { continue }
        foreach ($candidate in @(Get-ChildItem -LiteralPath $searchRoot -Directory | ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -File -Filter '*.gproj' -ErrorAction SilentlyContinue })) {
            $candidateGuid = [regex]::Match((Get-Content -LiteralPath $candidate.FullName -Raw), 'GUID "([0-9A-F]{16})"').Groups[1].Value
            if (!$repositoryProjects.ContainsKey($candidateGuid)) { $repositoryProjects[$candidateGuid] = $candidate.FullName }
        }
    }
    $ProjectGuid = [regex]::Match((Get-Content -LiteralPath $Project -Raw), 'GUID "([0-9A-F]{16})"').Groups[1].Value
    $repositoryProjects[$ProjectGuid] = $Project
    $loadedGuids = New-Object 'System.Collections.Generic.List[string]'
    $loadedGuids.Add($ProjectGuid)
    foreach ($guid in $AdditionalGuids) { if (!$loadedGuids.Contains($guid)) { $loadedGuids.Add($guid) } }
    for ($index = 0; $index -lt $loadedGuids.Count; $index++) {
        if (!$repositoryProjects.ContainsKey($loadedGuids[$index])) { continue }
        $dependencies = [regex]::Match((Get-Content -LiteralPath $repositoryProjects[$loadedGuids[$index]] -Raw), '(?s)Dependencies \{(.*?)\}').Groups[1].Value
        foreach ($dependency in [regex]::Matches($dependencies, '"([0-9A-F]{16})"')) {
            $dependencyGuid = $dependency.Groups[1].Value
            if ($dependencyGuid -ne '58D0FB3206B6F859' -and !$loadedGuids.Contains($dependencyGuid)) { $loadedGuids.Add($dependencyGuid) }
        }
    }
    return [pscustomobject]@{ ProjectGuid = $ProjectGuid; RepositoryProjects = $repositoryProjects; LoadedGuids = $loadedGuids }
}

function Quote-Argument([string]$Value) {
    $escaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $escaped = [regex]::Replace($escaped, '(\\+)$', '$1$1')
    return '"' + $escaped + '"'
}
# Stops a process this runner started, if it still is that process: the same id, name and start
# time, and, given a mark, a command line that holds it.
function Stop-OwnedProcess($Process, [string]$CommandLineMark) {
    if (!$Process) { return }
    $Process.Refresh()
    if ($Process.HasExited) { return }
    $current = Get-Process -Id $Process.Id -ErrorAction SilentlyContinue
    if (!$current -or $current.ProcessName -ne $Process.ProcessName -or $current.StartTime -ne $Process.StartTime) { return }
    if ($CommandLineMark) {
        $commandLine = (Get-CimInstance Win32_Process -Filter "ProcessId = $($Process.Id)").CommandLine
        if ($commandLine -notlike "*$CommandLineMark*") { return }
    }
    Stop-Process -Id $Process.Id
}

$workspaceProjects = Join-Path (Get-EnfusionWorkspaceRoot) 'EnfusionMods/tools/Workspace-Projects.ps1'
if (Test-Path -LiteralPath $workspaceProjects -PathType Leaf) { . $workspaceProjects }
