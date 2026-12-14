<#
.SYNOPSIS
Runs the real Everon host and a local client through three content lifetimes.
.DESCRIPTION
Uses temporary world copies outside the repository. Rotates Vanilla, Pils,
Vanilla and retains unused areas' props.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$SessionDirectory,
    [ValidateRange(180,1800)][int]$DurationSeconds = 420,
    [switch]$PrepareOnly,
    [switch]$ShowClient = $true
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$repo = Get-EnfusionWorkspaceRoot
$prepare = Join-Path $repo 'milslop/enfusion_addons/MilSlopCore/tools/Invoke-ALSpawnBenchmark.ps1'
& $prepare -PrepareOnly -LocalTestIdentity -WarmupSeconds 35 -LiveSeconds 30 -OutputDirectory $SessionDirectory
if (-not $?) { throw 'Could not prepare the native session.' }
$SessionDirectory = [IO.Path]::GetFullPath($SessionDirectory)
$utf8 = New-Object System.Text.UTF8Encoding($false)

function Get-EntityBlock([string]$Text, [int]$Start) {
    $depth = 0
    $quoted = $false
    $opened = $false
    for ($index = $Start; $index -lt $Text.Length; $index++) {
        $character = $Text[$index]
        if ($character -eq '"' -and ($index -eq 0 -or $Text[$index-1] -ne '\')) { $quoted = -not $quoted }
        if ($quoted) { continue }
        if ($character -eq '{') { $depth++; $opened = $true }
        elseif ($character -eq '}') {
            $depth--
            if ($opened -and $depth -eq 0) { return $Text.Substring($Start, $index - $Start + 1) }
        }
    }
    throw 'Unbalanced fixture entity.'
}

foreach ($peer in @('server','client')) {
    $layers = Join-Path $SessionDirectory "$peer/profile/ALSpawnBenchmark/MS_EveronBenchmark_Layers"
    foreach ($file in Get-ChildItem -LiteralPath $layers -Filter '*.layer' -Recurse) {
        $path = $file.FullName
        $name = $file.BaseName
        $layer = Get-Content -LiteralPath $path -Raw -Encoding UTF8
        $layer = [regex]::Replace($layer, '(?m)^[ \t]*m_iMatchesBetweenReloads[^\r\n]*\r?\n', '')
        $layer = [regex]::Replace($layer, '(?m)^([ \t]*MS_ScenarioWorldRootEntity\b[^\r\n]*\{)', ('$1' + "`r`n m_iMatchesBetweenReloads 4"))
        $layer = [regex]::Replace($layer, '(?m)^[ \t]*m_eActivation[ \t]+(?:ENABLED|DISABLED|[01])[ \t]*\r?\n', '')
        $layer = [regex]::Replace($layer, '(?m)^([ \t]*m_eWeatherOverride)[ \t]+[^\r\n]+', '$1 INHERIT')
        foreach ($sea in @([regex]::Matches($layer, '(?m)^[ \t]*m_Sea MS_MatchSeaSpec\b') | Sort-Object Index -Descending)) {
            $block = Get-EntityBlock $layer $sea.Index
            $inherited = [regex]::Replace($block, '(?m)^([ \t]*m_eBehavior)[ \t]+[^\r\n]+', '$1 0')
            $layer = $layer.Remove($sea.Index, $block.Length).Insert($sea.Index, $inherited)
        }
        if ($name -in @('Vanilla','Pils')) {
            $id = $name.ToLowerInvariant() + '-ttdm'
            $pattern = '(?m)^([ \t]*)(m_sMatchupId "' + $id + '")[ \t]*\r?$'
            if ([regex]::Matches($layer, $pattern).Count -ne 1) { throw "Missing or duplicate fixture matchup $id." }
            $layer = [regex]::Replace($layer, $pattern, ('$1$2' + "`r`n" + '$1m_eActivation ENABLED'))
        }
        [IO.File]::WriteAllText($path, $layer, $utf8)
    }
}
$manifestPath = Join-Path $SessionDirectory 'manifest.json'
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$manifest | Add-Member -NotePropertyName arenaIsolation -NotePropertyValue @{
    arenas = @('vanilla','pils','vanilla')
    warmupAreas = @(1,1,1)
} -Force
[IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 8), $utf8)
if ($PrepareOnly) { return }

if (Get-NetUDPEndpoint -LocalPort 2001 -ErrorAction SilentlyContinue) { throw 'Port 2001 belongs to another session.' }
$serverExe = 'D:/SteamLibrary/steamapps/common/Arma Reforger Server/ArmaReforgerServerDiag.exe'
$clientExe = 'D:/SteamLibrary/steamapps/common/Arma Reforger/ArmaReforgerSteamDiag.exe'
$style = 'Hidden'
if ($ShowClient) { $style = 'Normal' }
$arguments = ' -noSound -noPause -msValidateMatchOwnership -msValidateArenaIsolation'
$started = New-Object System.Collections.Generic.List[object]
$serverLog = Join-Path $SessionDirectory 'server/logs/console.log'
$clientLog = Join-Path $SessionDirectory 'client/logs/console.log'
try {
    $server = Start-Process -FilePath $serverExe -ArgumentList ($manifest.serverArguments + $arguments) -WorkingDirectory (Split-Path -Parent $serverExe) -WindowStyle Hidden -PassThru
    $started.Add([pscustomobject]@{ Id=$server.Id; Name=$server.ProcessName; Start=$server.StartTime })
    $deadline = (Get-Date).AddSeconds($DurationSeconds)
    $client = $null
    $reported = 0
    $complete = $false
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if ($server.HasExited) { throw "Server exited; see $serverLog" }
        if (-not (Test-Path -LiteralPath $serverLog)) { continue }
        $log = Get-Content -LiteralPath $serverLog -Raw -Encoding UTF8
        if ($log -match 'MS_ISOLATION event=failed|MS_HOST event=configuration_failed') { throw "Server regression; see $serverLog" }
        if (-not $client -and $log -match 'MS_HOST event=started') {
            $client = Start-Process -FilePath $clientExe -ArgumentList ($manifest.clientArguments + $arguments) -WorkingDirectory (Split-Path -Parent $clientExe) -WindowStyle $style -PassThru
            $started.Add([pscustomobject]@{ Id=$client.Id; Name=$client.ProcessName; Start=$client.StartTime })
        }
        if ($client -and $client.HasExited) { throw "Client exited; see $clientLog" }
        $clientText = ''
        if (Test-Path -LiteralPath $clientLog) {
            $clientText = Get-Content -LiteralPath $clientLog -Raw -Encoding UTF8
            if ($clientText -match 'MS_ISOLATION event=failed') { throw "Client regression; see $clientLog" }
        }
        $events = @([regex]::Matches($log, '(?m)^.*(?:MS_ISOLATION event=build|MS_MATCH_ROOT event=verify|MS_SNAPSHOT_PAIRING_TEST event=complete).*$'))
        for ($index=$reported; $index -lt $events.Count; $index++) { Write-Output $events[$index].Value }
        $reported = $events.Count
        if ($log -match 'MS_MATCH_ROOT event=verify matchSequence=3 succeeded=1' -and
            $clientText -match 'MS_OWNERSHIP_VALIDATION event=client_cleanup generation=3 present=0 previouslySeen=[1-9]\d* unrelated=1') {
            $complete = $true
            break
        }
    }
    if (-not $complete) { throw 'Timed out before three authority/client retirements.' }
} finally {
    for ($index=$started.Count-1; $index -ge 0; $index--) {
        $entry = $started[$index]
        $process = Get-Process -Id $entry.Id -ErrorAction SilentlyContinue
        if ($process -and $process.ProcessName -eq $entry.Name -and $process.StartTime -eq $entry.Start) { Stop-Process -Id $entry.Id }
    }
}
& (Join-Path $PSScriptRoot 'Read-MSArenaIsolationValidation.ps1') -SessionDirectory $SessionDirectory
