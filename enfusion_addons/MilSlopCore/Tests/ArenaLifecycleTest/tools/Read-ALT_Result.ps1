[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SessionDirectory,
    [ValidateRange(1,2)][int]$Clients = 2
)

& python (Join-Path $PSScriptRoot 'Read-ALT_Result.py') $SessionDirectory --clients $Clients
if ($LASTEXITCODE -ne 0) { throw 'Arena lifecycle telemetry failed.' }
