param([Parameter(Mandatory=$true)][string]$SessionDirectory)
& python (Join-Path $PSScriptRoot 'read_session.py') ownership $SessionDirectory
if ($LASTEXITCODE) { throw 'Ownership telemetry checks failed.' }
