[CmdletBinding()]
param([Parameter(Mandatory)][string]$SessionDirectory)

& python (Join-Path $PSScriptRoot 'measure_rope_drive.py') $SessionDirectory
if ($LASTEXITCODE) { throw "Rope drive measurements failed (exit $LASTEXITCODE)." }
