<#
.SYNOPSIS
Rejects failed or incomplete Everon shared-runtime and match-start validation.

.DESCRIPTION
Read one complete authority console.log or script.log from a fresh Play or
hosted session of MS_EveronRuntimeValidation, the TestContent world that adds
the loaded-world checks to Everon. Requires the loaded-world curtain lookup, one shared
runtime startup, and ordered host phases through teardown into another LIVE
arena. A world load, component startup, partial log or missing check cannot pass.
Does not launch, save, modify or stop a world. Exit code is nonzero on failure.

.PARAMETER RequiredLiveMatches
Minimum LIVE entries, with every preceding match completing and tearing down.
Use 4 for a three-entry playlist plus wraparound. Default 2.

.PARAMETER RequiredArenas
Minimum distinct arenas reaching LIVE. No arena names are hard-coded.

.PARAMETER RequiredArenaNames
Arena IDs that must each reach LIVE, for checks that name the arenas whose
captured content has to load. Default none.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$LogPath,
    [ValidateRange(2, 1000)]
    [int]$RequiredLiveMatches = 2,
    [ValidateRange(1, 1000)]
    [int]$RequiredArenas = 2,
    [string[]]$RequiredArenaNames = @()
)

$arguments = @($LogPath, '--required-live-matches', $RequiredLiveMatches, '--required-arenas', $RequiredArenas)
if ($RequiredArenaNames) { $arguments += '--required-arena-names'; $arguments += $RequiredArenaNames }
& python (Join-Path $PSScriptRoot 'Assert-EveronRuntime.py') @arguments
if ($LASTEXITCODE) { throw 'Everon runtime checks failed.' }
