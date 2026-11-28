param([Parameter(Mandatory=$true)][string]$SessionDirectory)
& python (Join-Path $PSScriptRoot 'read_session.py') content $SessionDirectory
if ($LASTEXITCODE) { throw 'ArenaContent telemetry checks failed.' }
