[CmdletBinding()]
param(
    [string]$GameDirectory,
    [string]$ServerDirectory,
    [ValidateRange(1,2)][int]$Clients = 2,
    [ValidateRange(60,300)][int]$DurationSeconds = 190,
    [string]$SessionDirectory,
    [switch]$ShowClient = $true
)

$ErrorActionPreference = 'Stop'
$altProject = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../ArenaLifecycleTest.gproj'))
. (Join-Path $PSScriptRoot '../../../../tools/Enfusion-Projects.ps1')
. (Join-Path $PSScriptRoot '../../../tools/MS-TestEngine.ps1')
$altRepository = Get-EnfusionWorkspaceRoot
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
if (!$GameDirectory) { $GameDirectory = (Get-ReforgerInstallation game).install_dir }
$altServerExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$altClientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
$Port = 2001
foreach ($altRequired in @($altProject, $altServerExe, $altClientExe)) {
    if (!(Test-Path -LiteralPath $altRequired)) { throw "Required path not found: $altRequired" }
}
if (@(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue).Count) {
    throw "UDP $Port is occupied; this runner will not stop an existing server."
}

function Quote-ALTArgument([string]$Value) {
    $altEscaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $altEscaped = [regex]::Replace($altEscaped, '(\\+)$', '$1$1')
    return '"' + $altEscaped + '"'
}
function Stop-ALTOwnedProcess($Process) {
    if (!$Process) { return }
    $Process.Refresh()
    if ($Process.HasExited) { return }
    $altCurrent = Get-Process -Id $Process.Id -ErrorAction SilentlyContinue
    if ($altCurrent -and $altCurrent.ProcessName -eq $Process.ProcessName -and $altCurrent.StartTime -eq $Process.StartTime) {
        Stop-Process -Id $Process.Id
    }
}

if (!$SessionDirectory) {
    $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('alt-lifecycle-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8))
}
$SessionDirectory = [IO.Path]::GetFullPath($SessionDirectory)
if (Test-Path -LiteralPath $SessionDirectory) { throw "Session directory already exists: $SessionDirectory" }
[void](New-Item -ItemType Directory -Path $SessionDirectory)
$altRoots = (@("$GameDirectory/addons") + @(Get-RepositoryAddonSearchRoots $altRepository)) -join ','
$altShared = @('-gproj', (Quote-ALTArgument $altProject), '-altLifecycleTest', '-logsDir', 'run', '-noThrow', '-disableCrashReporter', '-noPause', '-noBackend', '-noSound')
$altServerProfile = Join-Path $SessionDirectory 'server'
$altServerArgs = $altShared + @('-maxFPS', '120', '-addons', 'B93719D4C02E68AF', '-addonsDir', (Quote-ALTArgument "$ServerDirectory/addons,$altRoots"), '-server', '$ArenaLifecycleTest:Worlds/ALT_Lifecycle.ent', '-profile', (Quote-ALTArgument $altServerProfile))
$altProcesses = New-Object 'System.Collections.Generic.List[object]'
$altServerLog = Join-Path $altServerProfile 'logs/run/script.log'
$altResult = $null
$altClientCount = 0
$altJoinAt = $null
Write-Output "Arena lifecycle diagnostic session: $SessionDirectory"
try {
    $altServer = Start-MSTestEngine $altServerExe $altServerProfile $altServerArgs Hidden
    $altProcesses.Add($altServer)
    Write-Output "Server PID=$($altServer.Id)"
    Start-Sleep -Seconds 5
    $altDeadline = (Get-Date).AddSeconds($DurationSeconds)
    while ((Get-Date) -lt $altDeadline) {
        foreach ($altProcess in $altProcesses) {
            $altProcess.Refresh()
            if ($altProcess.HasExited) { throw "Diagnostic process $($altProcess.Id) exited with code $($altProcess.ExitCode). Inspect $SessionDirectory" }
        }
        if ($altClientCount -eq 0 -or ($Clients -eq 2 -and $altClientCount -eq 1 -and $altJoinAt -and (Get-Date) -ge $altJoinAt)) {
            $altClientCount++
            $altClientProfile = Join-Path $SessionDirectory "client$altClientCount"
            # GameMode_Plain's auto spawn logic deploys the client, which is not given -autodeployFaction: a
            # diagnostics client answers each death with a diagnostics-only spawn request that the server,
            # built without diagnostics, cannot decode, and the server crashes.
            $altClientArgs = $altShared + @('-maxFPS', '30', '-addons', 'B93719D4C02E68AF', '-addonsDir', (Quote-ALTArgument $altRoots), '-client', "127.0.0.1:$Port", '-profile', (Quote-ALTArgument $altClientProfile))
            $altWindowStyle = 'Hidden'
            if ($ShowClient) { $altWindowStyle = 'Normal' }
            $altClient = Start-MSTestEngine $altClientExe $altClientProfile $altClientArgs $altWindowStyle
            $altProcesses.Add($altClient)
            Write-Output "Client $altClientCount PID=$($altClient.Id)"
        }
        if (Test-Path -LiteralPath $altServerLog) {
            if (!$altJoinAt -and (Select-String -LiteralPath $altServerLog -SimpleMatch '[ALT-PHASE] cycle=1 phase=1' -Quiet)) {
                $altJoinAt = (Get-Date).AddSeconds(12)
            }
            $altResult = Select-String -LiteralPath $altServerLog -SimpleMatch '[ALT-RESULT]' | Select-Object -Last 1
            if ($altResult) {
                Write-Output $altResult.Line
                Start-Sleep -Seconds 5
                break
            }
        }
        Start-Sleep -Seconds 2
    }
    if (!$altResult) { throw "No terminal lifecycle result within $DurationSeconds seconds. Inspect $SessionDirectory" }
}
finally {
    for ($altIndex = $altProcesses.Count - 1; $altIndex -ge 0; $altIndex--) { Stop-ALTOwnedProcess $altProcesses[$altIndex] }
    Remove-MSTestEngines
    Write-Output "Stopped only this run's processes. Logs: $SessionDirectory"
}
& (Join-Path $PSScriptRoot 'Read-ALT_Result.ps1') -SessionDirectory $SessionDirectory -Clients $Clients
