[CmdletBinding(SupportsShouldProcess, DefaultParameterSetName = 'World')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'World')][string]$WorldPath,
    [Parameter(Mandatory = $true, ParameterSetName = 'Project')][string]$ProjectPath,
    [string]$WorkbenchPath,
    [string[]]$AdditionalAddonsDir = @(),
    [switch]$PromptForScriptAuthorization,
    [switch]$Hidden,
    [switch]$PassThru,
    [ValidateRange(1, 65535)][int]$NetAPIPort,
    [string[]]$EngineArgs = @()
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'Enfusion-Projects.ps1')
$repositoryRoot = Get-EnfusionWorkspaceRoot
$repositoryAddonRoots = @(Get-RepositoryAddonSearchRoots $repositoryRoot)
$resolvedWorldPath = $null
$resolvedProjectPath = $null
if ($PSCmdlet.ParameterSetName -eq 'World') {
    $resolvedWorldPath = [IO.Path]::GetFullPath($WorldPath)
    if (-not (Test-Path -LiteralPath $resolvedWorldPath -PathType Leaf) -or
        [IO.Path]::GetExtension($resolvedWorldPath) -ine '.ent') {
        throw "World does not exist or is not an .ent file: $resolvedWorldPath"
    }

    $resolvedProjectPath = Find-OwningProject `
        (Split-Path -Parent $resolvedWorldPath) `
        $repositoryRoot
}
else {
    $resolvedProjectPath = [IO.Path]::GetFullPath($ProjectPath)
    if (-not (Test-Path -LiteralPath $resolvedProjectPath -PathType Leaf) -or
        [IO.Path]::GetExtension($resolvedProjectPath) -ine '.gproj') {
        throw "Project does not exist or is not a .gproj file: $resolvedProjectPath"
    }
}

if ([string]::IsNullOrWhiteSpace($WorkbenchPath)) {
    $programFilesX86 = [Environment]::GetFolderPath('ProgramFilesX86')
    $candidates = @(
        (Join-Path $programFilesX86 'Steam\steamapps\common\Arma Reforger Tools\Workbench\ArmaReforgerWorkbenchSteamDiag.exe'),
        'D:\SteamLibrary\steamapps\common\Arma Reforger Tools\Workbench\ArmaReforgerWorkbenchSteamDiag.exe'
    )
    $WorkbenchPath = $candidates |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Select-Object -First 1
}

if ([string]::IsNullOrWhiteSpace($WorkbenchPath) -or
    -not (Test-Path -LiteralPath $WorkbenchPath -PathType Leaf)) {
    throw 'Arma Reforger Workbench was not found. Pass its executable path with -WorkbenchPath.'
}
$WorkbenchPath = [IO.Path]::GetFullPath($WorkbenchPath)

$toolsRoot = Split-Path -Parent (Split-Path -Parent $WorkbenchPath)
$steamCommonRoot = Split-Path -Parent $toolsRoot
$reforgerRoot = Join-Path $steamCommonRoot 'Arma Reforger'
$baseProjectPath = Join-Path $reforgerRoot 'addons\data\ArmaReforger.gproj'
if (-not (Test-Path -LiteralPath $baseProjectPath -PathType Leaf)) {
    throw "Arma Reforger data was not found beside the Tools installation: $baseProjectPath"
}

# Make every repository project discoverable. The selected .gproj still
# controls which dependency GUIDs are loaded; these paths only tell Workbench
# where those projects may be found.
$addonDirectories = New-Object 'System.Collections.Generic.List[string]'
$documentsRoot = Get-EnfusionDocumentsDirectory
$defaultAddonDirectories = @(
    (Join-Path $reforgerRoot 'addons')
) + $repositoryAddonRoots + @(
    (Join-Path $documentsRoot 'My Games\ArmaReforger\addons')
    (Join-Path $documentsRoot 'My Games\ArmaReforgerWorkbench\addons')
)

foreach ($path in $defaultAddonDirectories) {
    if ([string]::IsNullOrWhiteSpace($path)) {
        continue
    }

    $resolvedPath = [IO.Path]::GetFullPath($path)
    if ((Test-Path -LiteralPath $resolvedPath -PathType Container) -and
        -not ($addonDirectories | Where-Object { $_ -ieq $resolvedPath })) {
        [void]$addonDirectories.Add($resolvedPath)
    }
}

foreach ($path in $AdditionalAddonsDir) {
    if ([string]::IsNullOrWhiteSpace($path)) {
        continue
    }

    $resolvedPath = [IO.Path]::GetFullPath($path)
    if (-not (Test-Path -LiteralPath $resolvedPath -PathType Container)) {
        throw "Additional add-on directory does not exist: $resolvedPath"
    }
    if (-not ($addonDirectories | Where-Object { $_ -ieq $resolvedPath })) {
        [void]$addonDirectories.Add($resolvedPath)
    }
}

$arguments = @(
    '-gproj', (Quote-Argument $resolvedProjectPath),
    '-addonsDir', (Quote-Argument ($addonDirectories -join ','))
)
if ($PSCmdlet.ParameterSetName -eq 'World') {
    $worldAddons = @(Get-WorldAddonGuids $resolvedWorldPath | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
    if ($worldAddons.Count) {
        $ownerGuid = [regex]::Match((Get-Content -LiteralPath $resolvedProjectPath -Raw), 'GUID "([0-9A-F]{16})"').Groups[1].Value
        $arguments += @('-addons', (($worldAddons + @($ownerGuid)) -join ','))
    }
    $arguments += @(
        '-wbModule=WorldEditor',
        '-run',
        '-load', (Quote-Argument $resolvedWorldPath)
    )
}

# Launch the selected project with dependencies required by the selected world.
# Avoid interrupting every graphical Play session
# for trusted engine/editor container operations. Authors can pass
# -PromptForScriptAuthorization to restore Workbench's per-call prompts.
if (-not $PromptForScriptAuthorization) {
    $arguments += '-scriptAuthorizeAll'
}

if ($NetAPIPort) {
    $listeners = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()
    if ($NetAPIPort -in $listeners.Port) { throw "Workbench Net API port $NetAPIPort is already in use." }
    $session = Join-Path $env:TEMP ('Enfusion-NetAPI-' + [Guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($session) | Out-Null
    $settings = Join-Path $session 'workbench-settings.ini'
    [IO.File]::WriteAllText($settings,
        "[General]`r`n[Workbench]`r`nlegacyOptionsLoaded=true`r`nAutoRebuildScripts=0`r`nNetAPI_Enabled=1`r`nNetAPI_Port=$NetAPIPort`r`nLSP_Enabled=0`r`n")
    $EngineArgs += @('-forceSettings', $settings, '-logsDir', $session)
    Write-Host "Workbench Net API port: $NetAPIPort; session: $session"
}

foreach ($engineArg in $EngineArgs) {
    if (-not [string]::IsNullOrWhiteSpace($engineArg)) {
        # Each entry is one logical argument, not a pre-quoted command fragment.
        $arguments += Quote-Argument $engineArg
    }
}

if ($PSCmdlet.ParameterSetName -eq 'World') {
    $launchTarget = $resolvedWorldPath
    $launchAction = 'Open the world in Arma Reforger Workbench'
}
else {
    $launchTarget = $resolvedProjectPath
    $launchAction = 'Open the project in Arma Reforger Workbench'
}

if ($PSCmdlet.ShouldProcess($launchTarget, $launchAction)) {
    $process = Start-Process `
        -FilePath $WorkbenchPath `
        -ArgumentList $arguments `
        -WorkingDirectory $reforgerRoot `
        -WindowStyle $(if ($Hidden) { 'Hidden' } else { 'Normal' }) `
        -PassThru

    if ($PSCmdlet.ParameterSetName -eq 'World') {
        Write-Host "World opened in Arma Reforger Workbench (PID $($process.Id))."
    }
    else {
        Write-Host "Project opened in Arma Reforger Workbench (PID $($process.Id))."
    }
    Write-Host "Project: $resolvedProjectPath"
    if ($PSCmdlet.ParameterSetName -eq 'World') {
        Write-Host "World:   $resolvedWorldPath"
    }
    Write-Host "Addons:  $($addonDirectories -join ',')"
    if ($PromptForScriptAuthorization) {
        Write-Host 'Script authorization: prompt'
    }
    else {
        Write-Host 'Script authorization: automatic for this Workbench process'
    }
    if ($PassThru) { Write-Output $process }
}
