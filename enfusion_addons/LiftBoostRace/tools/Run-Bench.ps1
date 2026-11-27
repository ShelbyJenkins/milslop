[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$World,
    [Parameter(Mandatory)][int]$Port,
    [string]$Tag = 'LBR_DRIFT_BENCH',
    [int]$FinishSeconds = 300
)

$ErrorActionPreference = 'Stop'
$failurePattern = "$Tag event=failed|Virtual Machine Exception|Can.t compile"
$runner = Join-Path $PSScriptRoot '../../../../EnfusionMods/tools/Run-EnfusionListenSession.ps1'
$lines = & $runner `
    -Project $Project -World $World -Port $Port `
    -ReadyPattern 'Starting RPL server' -HostOnly -NoSound -ShowClient:$false -LowestGraphics `
    -FinishPattern "(?:$Tag event=done|$failurePattern)" -FinishSeconds $FinishSeconds |
    ForEach-Object { Write-Host $_; $_ }
$session = ($lines | Select-String -Pattern 'Logs: (.+)$' | Select-Object -First 1).Matches[0].Groups[1].Value
$log = Get-ChildItem -LiteralPath (Join-Path $session 'host') -Recurse -Filter console.log | Select-Object -First 1
$failure = Select-String -LiteralPath $log.FullName -Pattern $failurePattern | Select-Object -First 1
if ($failure) { throw "The bench failed: $($failure.Line.Trim()). Log: $($log.FullName)" }
$rows = @(Select-String -LiteralPath $log.FullName -Pattern "$Tag row\|(.*)$" | ForEach-Object { , ($_.Matches[0].Groups[1].Value -split '\|') })
if (!$rows) { throw "The bench logged no rows. Log: $($log.FullName)" }
$test = ''
foreach ($row in $rows) {
    if ($row[0] -ne $test) {
        $test = $row[0]
        Write-Output '' $test.ToUpper()
    }
    '  {0,-36} {1,6}   {2,-13} {3}' -f $row[1], $row[2], $row[3], $row[4]
}
$scored = @($rows | Where-Object { $_[4] })
$met = @($scored | Where-Object { $_[4] -eq 'ok' })
if ($scored) { Write-Output '' "$($met.Count) of $($scored.Count) targets met." }
Write-Output "Log: $($log.FullName)"
