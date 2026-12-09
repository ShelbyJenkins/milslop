[CmdletBinding()]
param(
    [int]$Port = 22124,
    [int]$ValidationSeconds = 0,
    [string]$SessionDirectory,
    [string]$GameDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger',
    [string]$ServerDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger Server'
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$repository = Get-EnfusionWorkspaceRoot
$project = Join-Path $PSScriptRoot '../addon/MilSlopEveron.gproj'
$workshop = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$roots = (Get-RepositoryAddonSearchRoots $repository) -join ','
$graph = Get-EnfusionProjectGraph $project (($roots -split ',') + @($workshop))
foreach ($guid in @('69BAEE0D439966FE', '69A8A34027DA65C5')) {
    if (!$graph.RepositoryProjects.ContainsKey($guid)) { throw "Required Cessna add-on $guid is missing from $workshop." }
}
$name = 'MS_CessnaDeck'
$world = '$MilSlopEveron:Worlds/Testing/' + $name + '/' + $name + '.ent'
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('ms-cessna-deck-' + [Guid]::NewGuid().ToString('N')) }
$session = [IO.Path]::GetFullPath($SessionDirectory)
$serverProfile = Join-Path $session 'server'
$clientProfile = Join-Path $session 'client'
New-Item -ItemType Directory -Force -Path $serverProfile, $clientProfile | Out-Null
$common = @('-gproj', (Quote-Argument $project), '-addons', ($graph.LoadedGuids -join ','),
    '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-maxFPS', '60', '-logsDir', 'flight')
$serverArgs = $common + @('-addonsDir', (Quote-Argument "$ServerDirectory/addons,$roots,$workshop"),
    '-server', $world, '-addr', "127.0.0.1:$Port", '-profile', (Quote-Argument $serverProfile), '-noSound')
$clientArgs = $common + @('-addonsDir', (Quote-Argument "$GameDirectory/addons,$roots,$workshop"),
    '-client', "127.0.0.1:$Port", '-profile', (Quote-Argument $clientProfile), '-forceUpdate')
if ($ValidationSeconds -gt 0) { $clientArgs += '-noFocus' }
$server = $null
$client = $null
try {
    $server = Start-Process -FilePath (Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe') -ArgumentList $serverArgs -WorkingDirectory $repository -WindowStyle Hidden -PassThru
    $deadline = (Get-Date).AddSeconds(90)
    do {
        Start-Sleep -Seconds 1
        $server.Refresh()
        if ($server.HasExited) { throw "Flight server exited; see $serverProfile." }
        if ((Get-Date) -gt $deadline) { throw "Flight server did not listen; see $serverProfile." }
        $log = Get-ChildItem -LiteralPath $serverProfile -Recurse -Filter console.log | Select-Object -First 1
        $listening = $log -and (Select-String -LiteralPath $log.FullName -Pattern 'Starting RPL server, listening' -Quiet)
    } while (!$listening)
    $client = Start-Process -FilePath (Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe') -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -WindowStyle Normal -PassThru
    Write-Output "Cessna flight deck. Close the game to stop its server. Logs: $session"
    if ($ValidationSeconds -gt 0) { $client.WaitForExit($ValidationSeconds * 1000) | Out-Null }
    else { $client.WaitForExit() }
}
finally {
    Stop-OwnedProcess $client $session
    Stop-OwnedProcess $server $session
}
