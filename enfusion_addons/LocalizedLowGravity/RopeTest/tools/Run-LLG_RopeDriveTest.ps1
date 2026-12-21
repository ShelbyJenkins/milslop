[CmdletBinding()]
param(
    [string]$GameDirectory,
    [string]$ServerDirectory,
    [string]$WorkshopAddonsDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games/ArmaReforger/addons'),
    [ValidateRange(10,180)][int]$ServerFPS = 120,
    [ValidateRange(10,120)][int]$ClientFPS = 60,
    [ValidateRange(60,240)][int]$DurationSeconds = 200,
    [switch]$NoRopeForce,
    [switch]$StepTrace,
    [switch]$ShowClient = $true
)

# Starts only a disposable diagnostic session. Does not stop other sessions,
# alter Workbench, change gameplay prefabs, or configure a published server.
# Bare -server mode listens on 0.0.0.0:2001; keep other servers stopped.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$llgRepository = Get-EnfusionWorkspaceRoot
$llgAddonRoots = @(Get-RepositoryAddonSearchRoots $llgRepository)
$llgProject = Join-Path $PSScriptRoot '../LocalizedLowGravityRopeTest.gproj'
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
if (!$GameDirectory) { $GameDirectory = (Get-ReforgerInstallation game).install_dir }
$llgServerExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$llgClientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
foreach ($llgRequired in @($llgProject, $llgServerExe, $llgClientExe, $WorkshopAddonsDirectory)) {
    if (!(Test-Path -LiteralPath $llgRequired)) { throw "Required path not found: $llgRequired" }
}
$llgPortUsers = @(Get-NetUDPEndpoint -LocalPort 2001 -ErrorAction SilentlyContinue)
if ($llgPortUsers.Count) { throw 'UDP port 2001 is already occupied. Stop the other server yourself before running this test.' }

function Quote-LLGArgument([string]$Value) {
    $llgEscaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $llgEscaped = [regex]::Replace($llgEscaped, '(\\+)$', '$1$1')
    return '"' + $llgEscaped + '"'
}
function Stop-LLGOwnedProcess($Process) {
    if (!$Process) { return }
    $Process.Refresh()
    if ($Process.HasExited) { return }
    $llgCurrent = Get-Process -Id $Process.Id -ErrorAction SilentlyContinue
    if ($llgCurrent -and $llgCurrent.ProcessName -eq $Process.ProcessName -and $llgCurrent.StartTime -eq $Process.StartTime) {
        Stop-Process -Id $Process.Id
    }
}

$llgSessionName = 'llg-rope-drive-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8)
$llgSession = Join-Path ([IO.Path]::GetTempPath()) $llgSessionName
[void](New-Item -ItemType Directory -Path $llgSession)
$llgServerProfile = Join-Path $llgSession 'server'
$llgClientProfile = Join-Path $llgSession 'client'
$llgClientLog = Join-Path $llgClientProfile 'logs/run/script.log'
$llgShared = @('-gproj', (Quote-LLGArgument $llgProject), '-addons', 'A7F69D58217C41B3', '-llgRopeDriveTest', '-logsDir', 'run', '-noThrow', '-disableCrashReporter')
if ($NoRopeForce) { $llgShared += '-llgRopeNoForce' }
if ($StepTrace) { $llgShared += '-llgRopeStepTrace' }
$llgClientRoots = (@("$GameDirectory/addons") + $llgAddonRoots + @($WorkshopAddonsDirectory)) -join ','
$llgServerRoots = "$ServerDirectory/addons,$llgClientRoots"
$llgServerArgs = $llgShared + @('-addonsDir', (Quote-LLGArgument $llgServerRoots), '-server', '$LocalizedLowGravityRopeTest:Worlds/Testing/LLG_VehicleHandoffTest/LLG_VehicleHandoffTest.ent', '-profile', (Quote-LLGArgument $llgServerProfile), '-maxFPS', $ServerFPS)
# GameMode_Plain's auto spawn logic deploys the client, which is not given -autodeployFaction: a
# diagnostics client answers each death with a diagnostics-only spawn request that the server,
# built without diagnostics, cannot decode, and the server crashes.
$llgClientArgs = $llgShared + @('-addonsDir', (Quote-LLGArgument $llgClientRoots), '-client', '127.0.0.1', '-profile', (Quote-LLGArgument $llgClientProfile), '-maxFPS', $ClientFPS)
$llgServerProcess = $null
$llgClientProcess = $null
$llgResult = $null
Write-Output "Rope-only scripted driving test. Logs: $llgSession"
Write-Output 'This controls only the fresh diagnostic client, including driver-seat entry/exit. Native gravity, damage and prediction remain enabled.'
Write-Output "Force-off control: $NoRopeForce. Detailed per-step trace: $StepTrace."
try {
    $llgServerProcess = Start-Process -FilePath $llgServerExe -ArgumentList $llgServerArgs -WorkingDirectory $llgRepository -WindowStyle Hidden -PassThru
    Start-Sleep -Seconds 7
    $llgServerProcess.Refresh()
    if ($llgServerProcess.HasExited) { throw "Diagnostic server exited before client launch. Inspect $llgServerProfile/logs/run/console.log" }
    $llgWindowStyle = 'Hidden'
    if ($ShowClient) { $llgWindowStyle = 'Normal' }
    $llgClientProcess = Start-Process -FilePath $llgClientExe -ArgumentList $llgClientArgs -WorkingDirectory $GameDirectory -WindowStyle $llgWindowStyle -PassThru
    $llgDeadline = (Get-Date).AddSeconds($DurationSeconds)
    while ((Get-Date) -lt $llgDeadline) {
        Start-Sleep -Seconds 2
        $llgClientProcess.Refresh()
        $llgServerProcess.Refresh()
        if ($llgClientProcess.HasExited -or $llgServerProcess.HasExited) {
            Write-Output "Client PID=$($llgClientProcess.Id) exited=$($llgClientProcess.HasExited) code=$($llgClientProcess.ExitCode); server PID=$($llgServerProcess.Id) exited=$($llgServerProcess.HasExited) code=$($llgServerProcess.ExitCode)"
            throw "A diagnostic process exited early. Inspect $llgSession"
        }
        if (Test-Path -LiteralPath $llgClientLog) {
            $llgResult = Select-String -LiteralPath $llgClientLog -SimpleMatch '[LLG-DRIVE-RESULT]' | Select-Object -Last 1
            if ($llgResult) {
                Write-Output $llgResult.Line
                Start-Sleep -Seconds 3
                break
            }
        }
    }
    if (!$llgResult) { throw "No terminal driving-test result within $DurationSeconds seconds. Inspect $llgSession" }
}
finally {
    Stop-LLGOwnedProcess $llgClientProcess
    Stop-LLGOwnedProcess $llgServerProcess
    Write-Output "Stopped only this test's diagnostic processes. Logs retained at $llgSession"
}
if ($llgResult.Line -match '\] FAIL') { exit 1 }
if ($llgResult.Line -match '\] INCONCLUSIVE') { exit 2 }
# A completed script is not proof of visually smooth or safe multiplayer driving.
