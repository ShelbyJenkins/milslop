[CmdletBinding()]
param(
    [ValidateRange(1,4)][int[]]$ClientCounts = @(1, 2, 4),
    [switch]$Interactions,
    [ValidateRange(0,10)][int]$JoinStagger = 0,
    [ValidateRange(1024,65535)][int]$Port = 22140,
    [string]$ClientSettings,
    [string]$SessionDirectory = (Join-Path ([IO.Path]::GetTempPath()) ('CBM-DeckMultiplayer-' + (Get-Date -Format 'yyyyMMdd-HHmmss')))
)
$ErrorActionPreference = 'Stop'
$runner = Join-Path $PSScriptRoot '../../CatalinaBoatMixer/tools/Run-CBM_Checks.ps1'
if (Test-Path -LiteralPath $SessionDirectory) { throw "Use a new session directory: $SessionDirectory" }
New-Item -ItemType Directory -Path $SessionDirectory | Out-Null
$results = @()
$cases = @($ClientCounts | ForEach-Object {
    $caseArgs = @('-Play', '-PlayUntilMeasured', '-PlayManeuver', 'multiplayer', '-PlayClients', $_, '-MeasureTraffic')
    if ($_ -gt 1) { $caseArgs += @('-PlayClientStagger', $JoinStagger) }
    @{ name = "clients-$_"; args = $caseArgs }
})
if (!$Interactions) {
    $cases = @(@{ name = 'deck-vehicles'; args = @('-Check', 'deck-helicopters', '-PlayClients', 2) }) + $cases
}
if ($Interactions) {
    $cases = @(
        @{ name = 'car-cargo'; args = @('-Check', 'deck-mp') },
        @{ name = 'helicopter'; args = @('-Check', 'deck-helicopters') },
        @{ name = 'fore-stair'; args = @('-Check', 'movement', '-Player', 'fore_stair', '-Markers', 'fore_stair') },
        @{ name = 'aft-stair'; args = @('-Check', 'movement', '-Player', 'aft_stair', '-Markers', 'aft_stair') },
        @{ name = 'respawn'; args = @('-Check', 'spawnpoint', '-Respawn') },
        @{ name = 'captain'; args = @('-Play', '-PlayUntilMeasured', '-PlayManeuver', 'captain') },
        @{ name = 'client-stall'; args = @('-Play', '-PlayUntilMeasured', '-PlayClientFreeze') },
        @{ name = 'late-join'; args = @('-Play', '-PlayUntilMeasured', '-PlayManeuver', 'multiplayer', '-PlayJoinDuringTurn') }
    )
}
foreach ($case in $cases) {
    $arguments = @('-Boat', 'HMAS_Adelaide', '-Port', $Port, '-SessionDirectory', (Join-Path $SessionDirectory $case.name)) + $case.args
    if ($Interactions) { $arguments += @('-PlayClients', 2) }
    if ($ClientSettings) { $arguments += @('-ClientSettings', $ClientSettings) }
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner @arguments
    $results += [pscustomobject]@{ name = $case.name; passed = ($LASTEXITCODE -eq 0) }
    # Stop on failure: adding clients to an already overloaded or broken run gives no useful scale result.
    if ($LASTEXITCODE -ne 0) { break }
}
$results | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $SessionDirectory 'results.json') -Encoding UTF8
if (@($results | Where-Object { !$_.passed }).Count) { exit 1 }
