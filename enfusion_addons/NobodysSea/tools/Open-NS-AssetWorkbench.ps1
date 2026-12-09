[CmdletBinding()]
param([ValidateRange(1024,65535)][int]$Port = 5864, [switch]$Close, [string]$WorldPath)

$ErrorActionPreference = 'Stop'
$sharedTools = Join-Path $PSScriptRoot '../../tools'
. (Join-Path $sharedTools 'Enfusion-Projects.ps1')
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../addon/NobodysSea.gproj'))
$sessionRoot = Join-Path (Get-EnfusionWorkspaceRoot) '.codex-build/ns-floating-props'
$record = Join-Path $sessionRoot 'workbench-session.json'
if ($Close) {
    $owned = Get-Content -LiteralPath $record -Raw | ConvertFrom-Json
    $process = Get-CimInstance Win32_Process -Filter "ProcessId = $($owned.pid)"
    if (!$process) { Write-Output 'Asset Workbench is already closed.'; return }
    if ($process.Name -ne 'ArmaReforgerWorkbenchSteamDiag.exe' -or
        !$process.CommandLine.Contains($project) -or !$process.CommandLine.Contains($owned.session)) {
        throw 'Recorded process is not this asset Workbench; leaving it alone.'
    }
    # Hidden windows have no Process.MainWindowHandle. Close the verified
    # project window normally, allowing Workbench to flush resourceDatabase.rdb.
    Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class NSAssetWorkbenchWindow {
 public delegate bool Callback(IntPtr window, IntPtr parameter);
 [DllImport("user32.dll")] public static extern bool EnumWindows(Callback callback, IntPtr parameter);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window, StringBuilder text, int length);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wp, IntPtr lp);
}
'@
    $windows = [Collections.Generic.List[IntPtr]]::new()
    [NSAssetWorkbenchWindow]::EnumWindows({ param($window, $parameter)
        $windowPid = [uint32]0
        [void][NSAssetWorkbenchWindow]::GetWindowThreadProcessId($window, [ref]$windowPid)
        if ($windowPid -eq $owned.pid) {
            $title = [Text.StringBuilder]::new(1024)
            [void][NSAssetWorkbenchWindow]::GetWindowText($window, $title, 1024)
            if ($title.ToString() -eq "Enfusion Workbench - Nobody's Sea") { $windows.Add($window) }
        }
        return $true
    }, [IntPtr]::Zero) | Out-Null
    if ($windows.Count -ne 1) { throw 'Could not identify the project window; leaving Workbench open.' }
    [void][NSAssetWorkbenchWindow]::PostMessage($windows[0], 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Wait-Process -Id $owned.pid -Timeout 15 -ErrorAction Stop
    Write-Output 'Asset Workbench closed; resource database saved.'
    return
}
$listeners = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()
if ($Port -in @($listeners | ForEach-Object Port)) { throw "Port $Port is occupied." }
$session = Join-Path $sessionRoot ('workbench-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
[IO.Directory]::CreateDirectory($session) | Out-Null
$settings = Join-Path $session 'settings.ini'
[IO.File]::WriteAllText($settings, "[General]`r`n[Workbench]`r`nlegacyOptionsLoaded=true`r`nAutoRebuildScripts=0`r`nNetAPI_Enabled=1`r`nNetAPI_Port=$Port`r`nLSP_Enabled=0`r`n")
$engineArgs = @('-forceSettings', $settings, '-profile', $session, '-logsDir', (Join-Path $session 'logs'), '-noBackend', '-noPause', '-VMErrorMode', 'log_only')
if ($WorldPath) {
    $resolvedWorld = (Resolve-Path -LiteralPath $WorldPath -ErrorAction Stop).Path
    $engineArgs += @('-wbModule=WorldEditor', '-run', '-load', $resolvedWorld)
}
$process = & (Join-Path $sharedTools 'Open-EnfusionWorld.ps1') `
    -ProjectPath $project -Hidden -PassThru `
    -EngineArgs $engineArgs
@{ port = $Port; pid = $process.Id; session = $session } | ConvertTo-Json |
    Set-Content -LiteralPath $record
Write-Output "Nobody's Sea asset Workbench: port $Port, PID $($process.Id), $session"
