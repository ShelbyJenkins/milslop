param([Parameter(Mandatory=$true)][string]$SessionDirectory)
& python (Join-Path $PSScriptRoot 'read_session.py') isolation $SessionDirectory
if ($LASTEXITCODE) { throw 'ArenaIsolation telemetry checks failed.' }
