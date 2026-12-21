# Builds a live CLI suite and runs it on a Windows desktop of its own, so the
# Workbench it starts never reaches the user's screen. Prints the suite's result and log folder.
param(
    # Run only the tests whose names contain this text.
    [string]$Filter = '',
    [string]$Skip = '',
    [switch]$NonInteractiveStation,
    # Set by this script when it starts itself on the hidden desktop.
    [string]$TestExe = '',
    [string]$Logs = '',
    [string]$Package = 'enfusion-workbench-client',
    [string]$Features = 'cli,test-fixtures',
    [string]$TestTarget = 'live_cli'
)
$ErrorActionPreference = 'Stop'

if ($TestExe) {
    $env:DUCT_TALE_RUN_LIVE_WORKBENCH = '1'
    $arguments = @('--ignored', '--nocapture', '--test-threads=1')
    if ($Filter) { $arguments = @($Filter) + $arguments }
    if ($Skip) { $arguments += @('--skip', $Skip) }
    $run = Start-Process -FilePath $TestExe -ArgumentList $arguments -NoNewWindow -PassThru `
        -RedirectStandardOutput (Join-Path $Logs 'suite.log') `
        -RedirectStandardError (Join-Path $Logs 'suite-errors.log')
    [void]$run.Handle
    $verdict = Join-Path $Logs 'exit.txt'
    if ($run.WaitForExit(20 * 60 * 1000)) {
        Set-Content -LiteralPath $verdict -Value $run.ExitCode -Encoding ascii
        exit $run.ExitCode
    }
    # The suite overran. End the Workbench it started and no other.
    try {
        Get-CimInstance Win32_Process -Filter ('ParentProcessId = ' + $run.Id) |
            Where-Object { $_.Name -ceq 'ArmaReforgerWorkbenchSteamDiag.exe' -and $_.CreationDate -gt $run.StartTime } |
            ForEach-Object { Stop-Process -Id $_.ProcessId -Force -Confirm:$false }
    }
    finally {
        if (!$run.HasExited) {
            $run.Kill()
            $null = $run.WaitForExit(5000)
        }
        Set-Content -LiteralPath $verdict -Value 'deadline exceeded' -Encoding ascii
    }
    exit 1
}

if ([IntPtr]::Size -ne 8) { throw 'Run this script in 64-bit PowerShell.' }
$Logs = Join-Path ([IO.Path]::GetTempPath()) ('enfusion-live-cli-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $Logs | Out-Null
$buildLog = Join-Path $Logs 'build.log'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    # cmd redirects the compiler's messages: Windows PowerShell turns a native program's stderr into errors.
    $built = cmd /c "cargo test --locked -p $Package --features $Features --test $TestTarget --no-run --message-format=json-render-diagnostics 2> `"$buildLog`""
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $buildLog -Tail 40
        throw 'The live CLI suite did not build.'
    }
}
finally { Pop-Location }
$TestExe = $built |
    Where-Object { $_ -like '{*' } |
    ForEach-Object { $_ | ConvertFrom-Json } |
    Where-Object { $_.reason -eq 'compiler-artifact' -and $_.target.name -eq $TestTarget -and $_.executable } |
    ForEach-Object { $_.executable } |
    Select-Object -Last 1
if (!$TestExe) { throw "cargo reported no $TestTarget test program." }

# Reflection.Emit instead of Add-Type: Add-Type runs csc.exe, which opens a console window.
$M = [Runtime.InteropServices.Marshal]
$assembly = [AppDomain]::CurrentDomain.DefineDynamicAssembly(
    (New-Object Reflection.AssemblyName 'LiveSuiteDesktop'), [Reflection.Emit.AssemblyBuilderAccess]::Run)
$typeBuilder = $assembly.DefineDynamicModule('LiveSuiteDesktop').DefineType(
    'LiveSuiteDesktop.Api', [Reflection.TypeAttributes]'Public,Class')
function Add-Native([string]$Name, [string]$Dll, [Type]$Return, [Type[]]$Parameters) {
    $method = $typeBuilder.DefinePInvokeMethod($Name, $Dll,
        [Reflection.MethodAttributes]'Public,Static,PinvokeImpl',
        [Reflection.CallingConventions]::Standard, $Return, $Parameters,
        [Runtime.InteropServices.CallingConvention]::Winapi,
        [Runtime.InteropServices.CharSet]::Unicode)
    $method.SetImplementationFlags($method.GetMethodImplementationFlags() -bor [Reflection.MethodImplAttributes]::PreserveSig)
}
$P = [IntPtr]
Add-Native 'CreateDesktopW' 'user32.dll' $P @($P, $P, $P, [int], [int], $P)
Add-Native 'CreateProcessW' 'kernel32.dll' ([int]) @($P, $P, $P, $P, [int], [int], $P, $P, $P, $P)
Add-Native 'WaitForSingleObject' 'kernel32.dll' ([int]) @($P, [int])
if ($NonInteractiveStation) {
    Add-Native 'CreateWindowStationW' 'user32.dll' $P @($P, [int], [int], $P)
    Add-Native 'GetProcessWindowStation' 'user32.dll' $P @()
    Add-Native 'SetProcessWindowStation' 'user32.dll' ([int]) @($P)
    Add-Native 'GetUserObjectInformationW' 'user32.dll' ([int]) @($P, [int], $P, [int], $P)
}
$api = $typeBuilder.CreateType()

$desktop = 'HiddenTests'
$station = 'WinSta0'
if ($NonInteractiveStation) {
    $original = $api::GetProcessWindowStation()
    $handle = $api::CreateWindowStationW($P::Zero, 0, 0x37F, $P::Zero)
    if ($handle -eq $P::Zero) { throw 'CreateWindowStationW failed.' }
    $name = $M::AllocHGlobal(512)
    if (!$api::GetUserObjectInformationW($handle, 2, $name, 512, $M::AllocHGlobal(4))) { throw 'Could not read station name.' }
    $station = $M::PtrToStringUni($name)
    if ($station -notlike 'Service-*' -or !$api::SetProcessWindowStation($handle)) { throw 'Could not select service station.' }
}
# 0x10000000 = GENERIC_ALL
try {
    if ($api::CreateDesktopW($M::StringToHGlobalUni($desktop), $P::Zero, $P::Zero, 0, 0x10000000, $P::Zero) -eq $P::Zero) {
        throw 'CreateDesktopW failed.'
    }
} finally {
    if ($NonInteractiveStation -and !$api::SetProcessWindowStation($original)) { throw 'Could not restore window station.' }
}
$commandLine = '"{0}\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{1}" -TestExe "{2}" -Logs "{3}"' -f
    $env:SystemRoot, $PSCommandPath, $TestExe, $Logs
if ($Filter) { $commandLine += ' -Filter "{0}"' -f $Filter }
if ($Skip) { $commandLine += ' -Skip "{0}"' -f $Skip }
# STARTUPINFOW on x64 is 104 bytes: cb at 0, lpDesktop at 16.
$startup = $M::AllocHGlobal(104)
for ($i = 0; $i -lt 104; $i += 8) { $M::WriteInt64($startup, $i, [long]0) }
$M::WriteInt32($startup, 0, 104)
$M::WriteIntPtr($startup, 16, $M::StringToHGlobalUni("$station\$desktop"))
# PROCESS_INFORMATION is 24 bytes: hProcess at 0.
$process = $M::AllocHGlobal(24)
for ($i = 0; $i -lt 24; $i += 8) { $M::WriteInt64($process, $i, [long]0) }
# 0x08000000 = CREATE_NO_WINDOW
if ($api::CreateProcessW($P::Zero, $M::StringToHGlobalUni($commandLine), $P::Zero, $P::Zero, 0, 0x08000000, $P::Zero, $P::Zero, $startup, $process) -eq 0) {
    throw 'CreateProcessW failed.'
}
# The desktop closes with its last handle, so hold it until the suite ends.
[void]$api::WaitForSingleObject($M::ReadIntPtr($process, 0), -1)

$verdict = Get-Content -LiteralPath (Join-Path $Logs 'exit.txt') -ErrorAction SilentlyContinue
Get-Content -LiteralPath (Join-Path $Logs 'suite.log') -ErrorAction SilentlyContinue
if ($verdict -ne '0') {
    Get-Content -LiteralPath (Join-Path $Logs 'suite-errors.log') -Tail 30 -ErrorAction SilentlyContinue
}
"Exit: $verdict"
"Logs: $Logs"
if ($verdict -ne '0') { exit 1 }
