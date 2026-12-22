<#
.SYNOPSIS
Joins a running Run-MS_BurnIn from any PC with Steam and Arma Reforger installed.

.DESCRIPTION
Downloads the server's add-ons and its temporary world from the share the
burn-in serves on its host, keeping unchanged add-ons from earlier joins, then
starts the diagnostic game client against the server. Needs no repository or
Workbench. Files stay under %LOCALAPPDATA%\MilSlop\burn-in-join.
#>
[CmdletBinding()]
param(
    # The share's copy of this script has the server's address here.
    [string]$ServerHost = 'linux-test',
    [string]$GameDirectory
)
$ErrorActionPreference = 'Stop'

function Quote-Argument([string]$Value) {
    $escaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $escaped = [regex]::Replace($escaped, '(\\+)$', '$1$1')
    return '"' + $escaped + '"'
}

$share = "http://${ServerHost}:2080"
$web = New-Object Net.WebClient
try { $indexText = $web.DownloadString("$share/index.txt") }
catch { throw "No burn-in is being shared at $share ($($_.Exception.Message))." }
$index = @{}
$wanted = [ordered]@{}
foreach ($line in $indexText -split "`r?`n") {
    if ($line -match '^addon=(\S+) ([0-9a-f]{40})$') { $wanted[$Matches[1]] = $Matches[2] }
    elseif ($line -match '^(\w+)=(.*)$') { $index[$Matches[1]] = $Matches[2].Trim() }
}
if (!$index.address -or !$index.gproj -or !$index.addons -or !$wanted.Count) { throw "$share/index.txt is incomplete." }

if (!$GameDirectory) {
    $steam = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if (!$steam) { throw 'Steam is not installed for this Windows user.' }
    $libraries = @($steam) + @([regex]::Matches([IO.File]::ReadAllText((Join-Path $steam 'steamapps\libraryfolders.vdf')), '"path"\s+"([^"]+)"') |
        ForEach-Object { $_.Groups[1].Value.Replace('\\', '\') })
    $GameDirectory = $libraries | ForEach-Object { Join-Path $_ 'steamapps\common\Arma Reforger' } |
        Where-Object { Test-Path -LiteralPath (Join-Path $_ 'ArmaReforgerSteamDiag.exe') -PathType Leaf } | Select-Object -First 1
    if (!$GameDirectory) { throw 'Arma Reforger is not installed in any Steam library on this PC.' }
}
$clientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
$clientVersion = (Get-Item -LiteralPath $clientExe).VersionInfo.FileVersion
if ($index.version -and $index.version -ne $clientVersion) { throw "The server runs $($index.version) but this PC's Arma Reforger is $clientVersion. Update the game in Steam." }

$root = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'MilSlop\burn-in-join'
$addonsRoot = Join-Path $root 'addons'
$fingerprints = Join-Path $addonsRoot '.fingerprints'
$profileDirectory = Join-Path $root 'profile'
$download = Join-Path $root 'download.tar'
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
New-Item -ItemType Directory -Force -Path $fingerprints, (Join-Path $profileDirectory 'profile') | Out-Null

function Expand-Download([string]$Url, [string]$Destination) {
    $web.DownloadFile($Url, $download)
    & $tar -xf $download -C $Destination
    if ($LASTEXITCODE -ne 0) { throw "Extracting $Url failed." }
    Remove-Item -LiteralPath $download
}

foreach ($name in $wanted.Keys) {
    $marker = Join-Path $fingerprints $name
    $directory = Join-Path $addonsRoot $name
    if ((Test-Path -LiteralPath $directory) -and (Test-Path -LiteralPath $marker) -and
        [IO.File]::ReadAllText($marker).Trim() -eq $wanted[$name]) { continue }
    Write-Output "Downloading $name."
    if (Test-Path -LiteralPath $directory) { Remove-Item -LiteralPath $directory -Recurse -Force }
    Expand-Download "$share/addons/$name.$($wanted[$name]).tar" $addonsRoot
    [IO.File]::WriteAllText($marker, $wanted[$name])
}
# A stale copy of a renamed add-on would duplicate its GUID.
foreach ($directory in Get-ChildItem -LiteralPath $addonsRoot -Directory | Where-Object { !$wanted.Contains($_.Name) -and $_.Name -ne '.fingerprints' }) {
    Remove-Item -LiteralPath $directory.FullName -Recurse -Force
    Remove-Item -LiteralPath (Join-Path $fingerprints $directory.Name) -ErrorAction SilentlyContinue
}
$world = Join-Path $profileDirectory 'profile\MSBurnIn'
if (Test-Path -LiteralPath $world) { Remove-Item -LiteralPath $world -Recurse -Force }
Expand-Download "$share/world.tar" (Join-Path $profileDirectory 'profile')

$logs = 'join-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
$clientArgs = @('-gproj', (Quote-Argument (Join-Path $addonsRoot $index.gproj)), '-addons', $index.addons,
    '-addonsDir', (Quote-Argument "$GameDirectory\addons,$addonsRoot"),
    '-client', $index.address, '-profile', (Quote-Argument $profileDirectory), '-logsDir', $logs,
    '-msBurnInPerf', '-noBackend', '-alSpawnBenchmark', '-alSpawnBenchmarkLocalIdentity',
    '-logLevel', 'debug', '-noThrow', '-disableCrashReporter', '-forceUpdate', '-noSplash')
Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory | Out-Null
Write-Output "Joining burn-in $($index.run) at $($index.address). Logs: $(Join-Path $profileDirectory "logs\$logs")"
