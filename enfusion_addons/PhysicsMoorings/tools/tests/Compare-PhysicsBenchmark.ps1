[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ServerOnLog,
    [Parameter(Mandatory)][string]$ServerOffLog,
    [Parameter(Mandatory)][string]$ClientOnLog,
    [Parameter(Mandatory)][string]$ClientOffLog,
    [ValidateRange(0, 3600)][double]$FromSeconds = 60,
    [ValidateRange(1, 3600)][double]$ToSeconds = 210,
    [ValidateRange(1, 300)][double]$PeriodSeconds = 30,
    [ValidateRange(0.1, 100)][double]$ServerBudgetMs = 2,
    [ValidateRange(0.1, 100)][double]$ClientBudgetMs = 4
)

$ErrorActionPreference = 'Stop'
& python (Join-Path $PSScriptRoot 'compare_physics_benchmark.py') --server-on $ServerOnLog --server-off $ServerOffLog --client-on $ClientOnLog --client-off $ClientOffLog --from-seconds $FromSeconds --to-seconds $ToSeconds --period-seconds $PeriodSeconds --server-budget-ms $ServerBudgetMs --client-budget-ms $ClientBudgetMs
if ($LASTEXITCODE) { throw "Benchmark comparison failed (exit $LASTEXITCODE)." }
