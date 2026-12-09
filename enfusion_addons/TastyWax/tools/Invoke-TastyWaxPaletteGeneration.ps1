<#
.SYNOPSIS
Generates smoke palettes using the native Tasty Wax Workbench plugin.
.EXAMPLE
./tools/Invoke-TastyWaxPaletteGeneration.ps1 -Master ./addon/Particles/Smoke/Grenades/M18/TW_Smoke_M18_Near.ptc
#>
[CmdletBinding(DefaultParameterSetName = 'Master')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'Master')]
    [string]$Master,

    [Parameter(Mandatory = $true, ParameterSetName = 'Prefab')]
    [string]$Prefab,

    [Parameter(Mandatory = $true, ParameterSetName = 'All')]
    [switch]$All,

    [Parameter(ParameterSetName = 'Master')]
    [string]$Palette,

    [switch]$Create,

    [string]$ProjectPath,

    [int]$TimeoutSeconds = 600
)

$ErrorActionPreference = 'Stop'
$launcherDirectory = Join-Path $PSScriptRoot '../../tools'
. (Join-Path $launcherDirectory 'Enfusion-Projects.ps1')

function Get-ResourceName {
    param([Parameter(Mandatory = $true)][string]$Path)

    $metaPath = "$Path.meta"
    if (-not (Test-Path -LiteralPath $metaPath -PathType Leaf)) {
        throw "No .meta beside $Path; register the resource in Workbench first."
    }
    $match = Select-String -LiteralPath $metaPath -Pattern 'Name "(\{[0-9A-Fa-f]{16}\}[^"]+)"' |
        Select-Object -First 1
    if (-not $match) {
        throw "No resource name in $metaPath"
    }
    return $match.Matches[0].Groups[1].Value
}

function Read-SharedText {
    param([Parameter(Mandatory = $true)][string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return ''
    }
    # Workbench keeps console.log open for writing.
    $stream = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite')
    try {
        return (New-Object IO.StreamReader($stream)).ReadToEnd()
    }
    finally {
        $stream.Dispose()
    }
}

$engineArgs = @('-wbModule=ResourceManager', '-plugin=TW_StaticSmokePaletteGeneratorPlugin')
if (Get-Command Restore-WorktreeResources -CommandType Function -ErrorAction SilentlyContinue) {
    Restore-WorktreeResources (Get-EnfusionWorkspaceRoot)
}
$target = $null
switch ($PSCmdlet.ParameterSetName) {
    'Master' {
        $target = (Resolve-Path -LiteralPath $Master).ProviderPath
        $engineArgs += "-master=$(Get-ResourceName $target)"
        if ($Palette) {
            $engineArgs += "-palette=$(Get-ResourceName ((Resolve-Path -LiteralPath $Palette).ProviderPath))"
        }
    }
    'Prefab' {
        $target = (Resolve-Path -LiteralPath $Prefab).ProviderPath
        # The plugin resolves the prefab through Workbench's file system.
        $prefabResource = Get-ResourceName $target
        $engineArgs += "-prefab=$($prefabResource.Substring($prefabResource.IndexOf('}') + 1))"
    }
    'All' {
        if (-not $ProjectPath) {
            throw '-All needs -ProjectPath.'
        }
        $engineArgs += '-all=1'
    }
}
if ($Create) {
    $engineArgs += '-create=1'
}
if ($ProjectPath) {
    $ProjectPath = (Resolve-Path -LiteralPath $ProjectPath).ProviderPath
}
else {
    $ProjectPath = Find-OwningProject (Split-Path -Parent $target) ([IO.Path]::GetPathRoot($target))
}

$logsDirectory = Join-Path ([IO.Path]::GetTempPath()) (
    'tw-palette-generation\' + ([guid]::NewGuid().ToString('N')))
$logPath = Join-Path $logsDirectory 'console.log'
$engineArgs += @('-autoclose=1', '-logsDir', $logsDirectory)

$workbench = & (Join-Path $launcherDirectory 'Open-EnfusionWorld.ps1') -ProjectPath $ProjectPath -EngineArgs $engineArgs -Hidden -PassThru 6>$null

$failurePattern = "Can't compile|ENGINE +\(F\)|Crashed|Can't write config file"
$reason = $null
$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
try {
    while (!$workbench.WaitForExit(1000)) {
        $failure = [regex]::Match((Read-SharedText $logPath), ".*(?:$failurePattern).*")
        if ($failure.Success) {
            $reason = 'log_failure line="' + $failure.Value.Trim() + '"'
            break
        }
        if ((Get-Date) -gt $deadline) {
            $reason = "timeout_after_${TimeoutSeconds}s"
            break
        }
    }
    if (!$reason -and $workbench.ExitCode -ne 0) {
        $reason = "workbench_exit_$($workbench.ExitCode)"
    }
}
finally {
    if (!$workbench.HasExited) {
        $workbench.Kill()
        [void]$workbench.WaitForExit(5000)
    }
}

$console = Read-SharedText $logPath
$failure = [regex]::Match($console, ".*(?:$failurePattern).*")
if (!$reason -and $failure.Success) {
    $reason = 'log_failure line="' + $failure.Value.Trim() + '"'
}
$results = [regex]::Matches($console, 'TW_CHROMATIC_SMOKE_GENERATOR result=[^\r\n]*') |
    ForEach-Object { $_.Value }
$results | Write-Output
if (-not $reason) {
    if (-not $results) {
        $reason = 'no_generator_output'
    }
    elseif ($results | Where-Object { $_ -like '*result=fail*' }) {
        $reason = 'generator_failed'
    }
}
if ($reason) {
    Write-Output "TW_PALETTE_GENERATION result=fail reason=$reason log=$logPath"
    exit 1
}
Write-Output "TW_PALETTE_GENERATION result=pass log=$logPath"
exit 0
