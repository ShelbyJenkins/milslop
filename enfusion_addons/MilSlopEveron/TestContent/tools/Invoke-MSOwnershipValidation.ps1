param([Parameter(Mandatory=$true)][string]$SessionDirectory, [ValidateRange(120,1800)][int]$DurationSeconds = 480, [switch]$ShowClient = $true, [switch]$ArenaContent)
$ErrorActionPreference = 'Stop'
$manifest = Get-Content -LiteralPath (Join-Path $SessionDirectory 'manifest.json') -Raw | ConvertFrom-Json
$serverPort = 2001
$endpoint = [regex]::Match($manifest.serverArguments, '(?:^|\s)-addr\s+"?[^"\s]*:(?<port>\d+)"?(?:\s|$)')
if ($endpoint.Success) { $serverPort = [int]$endpoint.Groups['port'].Value }
if (Get-NetUDPEndpoint -LocalPort $serverPort -ErrorAction SilentlyContinue) { throw "Port $serverPort belongs to another session." }
$serverExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger Server\ArmaReforgerServerDiag.exe'
$clientExe = 'D:\SteamLibrary\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe'
$clientStyle = 'Hidden'
if ($ShowClient) { $clientStyle = 'Normal' }
$started = New-Object System.Collections.Generic.List[object]
$console = Join-Path $SessionDirectory 'server/logs/console.log'
$clientConsole = Join-Path $SessionDirectory 'client/logs/console.log'
if ((Test-Path -LiteralPath $console) -or (Test-Path -LiteralPath $clientConsole)) { throw 'Use a freshly prepared session directory; existing peer logs cannot validate a new run.' }
$validationArguments = ' -noSound -noPause -msValidateMatchOwnership -msBurnInWaitForClient'
if ($ArenaContent) { $validationArguments += ' -msValidateArenaContent' }
try {
    $server = Start-Process -FilePath $serverExe -ArgumentList ($manifest.serverArguments + $validationArguments) -WorkingDirectory (Split-Path -Parent $serverExe) -WindowStyle Hidden -PassThru
    $started.Add([pscustomobject]@{ Id=$server.Id; Name=$server.ProcessName; Start=$server.StartTime })
    Write-Output "Dedicated server PID $($server.Id)"
    $deadline = (Get-Date).AddSeconds($DurationSeconds)
    $joined = $false
    $reported = 0
    $finishAt = $null
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if ($server.HasExited) { throw "Server exited. See $console" }
        if (-not (Test-Path -LiteralPath $console)) { continue }
        $log = Get-Content -LiteralPath $console -Raw -Encoding UTF8
        if ($log -match 'MS_HOST event=configuration_failed|MS_PREFAB_CENSUS event=survivor') { throw "Server error. See $console" }
        if (-not $joined -and $log -match 'MS_HOST event=started') {
            $client = Start-Process -FilePath $clientExe -ArgumentList ($manifest.clientArguments + $validationArguments) -WorkingDirectory (Split-Path -Parent $clientExe) -WindowStyle $clientStyle -PassThru
            $started.Add([pscustomobject]@{ Id=$client.Id; Name=$client.ProcessName; Start=$client.StartTime })
            $joined = $true
            Write-Output "Single client PID $($client.Id)"
        }
        if ($joined -and $client.HasExited) { throw "Client exited. See $clientConsole" }
        if (Test-Path -LiteralPath $clientConsole) {
            $clientLog = Get-Content -LiteralPath $clientConsole -Raw -Encoding UTF8
        }
        $events = @([regex]::Matches($log, '(?m)^.*(?:MS_MATCH_ROOT|MS_OWNERSHIP_VALIDATION|MS_HOST event=phase).*$'))
        for ($index=$reported; $index -lt $events.Count; $index++) { Write-Output $events[$index].Value }
        $reported = $events.Count
        if (-not $finishAt -and $log -match 'MS_OWNERSHIP_VALIDATION event=forced_preparation remaining=0 closed=1 unrelated=1' -and $log -match 'MS_OWNERSHIP_VALIDATION event=late_completion generation=4 spawned=1 accepted=0 alive=0 unrelated=1' -and $clientLog -match 'MS_OWNERSHIP_VALIDATION event=client_cleanup generation=4 present=0 previouslySeen=[1-9]\d* unrelated=1') { $finishAt = (Get-Date).AddSeconds(2) }
        if ($finishAt -and (Get-Date) -gt $finishAt) { break }
    }
    if (-not $finishAt) { throw 'Did not observe all normal disposals and partial-build cleanup on both peers.' }
} finally {
    for ($index=$started.Count-1; $index -ge 0; $index--) {
        $entry=$started[$index]
        $process=Get-Process -Id $entry.Id -ErrorAction SilentlyContinue
        if ($process -and $process.ProcessName -eq $entry.Name -and $process.StartTime -eq $entry.Start) {
            Stop-Process -Id $entry.Id
            Write-Output "Stopped owned process $($entry.Id)"
        }
    }
}
& (Join-Path $PSScriptRoot 'Read-MSOwnershipValidation.ps1') -SessionDirectory $SessionDirectory
if ($ArenaContent) { & (Join-Path $PSScriptRoot 'Read-MSArenaContentValidation.ps1') -SessionDirectory $SessionDirectory }
