[CmdletBinding()]
param(
    [string]$Suite,
    [string]$SettingsPath,
    [ValidateRange(0,14400)][int]$TimeoutSeconds = 0,
    [ValidateRange(0,65535)][int]$Port = 0,
    [ValidateRange(30,1000)][int]$MaxFps = 60,
    [string]$SessionDirectory,
    [string]$BaselineFile,
    [switch]$ShowClient = $true,
    [switch]$WhatIf
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'NS-TestRunner.ps1')
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$settings = New-NSTestSettings $SettingsPath $Suite
$Suite = $settings.Suite
$river = $Suite -in @('RiverNetwork', 'RiverMotion', 'RiverSwimmerParity', 'RiverElevation', 'RiverRapidMotion', 'CurrentWetRoster')
$worldName = if ($river) { 'NS_RiverTest' } else { 'NS_OceanTest' }
$worldPath = "Worlds/Testing/$worldName/$worldName.ent"
if ($Suite -eq 'SeaState') {
    $capture = @{ SettingsPath = $SettingsPath; WhatIf = $WhatIf }
    if ($TimeoutSeconds) { $capture.TimeoutSeconds = $TimeoutSeconds }
    if ($SessionDirectory) { $capture.SessionDirectory = $SessionDirectory }
    & (Join-Path $PSScriptRoot 'Run-NS-SeaStateTrial.ps1') @capture
    exit $LASTEXITCODE
}
if ($Suite -in @('CurrentPerformance','CurrentPopulationPerformance','CurrentSpherePerformance')) {
    $benchmark = @{ SettingsPath=$SettingsPath; Suite=$Suite; Port=$Port; ShowClient=$ShowClient; WhatIf=$WhatIf }
    if ($TimeoutSeconds) { $benchmark.TimeoutSeconds=$TimeoutSeconds }
    if ($PSBoundParameters.ContainsKey('MaxFps')) { $benchmark.MaxFps=$MaxFps }
    if ($BaselineFile) { $benchmark.BaselineFile=$BaselineFile }
    if ($SessionDirectory) { $benchmark.SessionDirectory=$SessionDirectory }
    & (Join-Path $PSScriptRoot 'Run-NS-CurrentPerformance.ps1') @benchmark
    exit $LASTEXITCODE
}
if (!$TimeoutSeconds) { $TimeoutSeconds = 300 }
$spec = switch ($Suite) {
    'CurrentIntegration' { @('NS_INTEGRATION event=complete','','') }
    'Transition' { @('NS_TRANSITION event=done result=PASS ','','') }
    'CurrentWetRoster' { @('NS_WET event=complete','','') }
    { $_ -in @('CurrentNetwork','SwimmerParity','RiverNetwork','RiverMotion','RiverSwimmerParity','RiverElevation') } { @('NS_NET event=complete','NS_NET_CLIENT event=complete','NS_NET event=target_ready client=0') }
    'FloatingProps' { @('NS_FLOAT event=complete','NS_FLOAT event=complete client=1','NS_FLOAT event=ready client=0') }
    'RiverRapidMotion' { @('NS_RAPID event=complete client=0','NS_RAPID_CLIENT event=complete','NS_RAPID event=ready client=0') }
    { $_ -like 'WeatherMode*' } { @('NS_MODE event=complete','NS_MODE_CLIENT event=complete','NS_MODE event=server_ready') }
    { $_ -in @('WindCoupling','CurrentOnly') } { @('NS_COUPLING event=complete','NS_COUPLING_CLIENT event=complete','NS_COUPLING event=server_ready') }
    'Multiplayer' { @('NS_MP event=complete','NS_MP_CLIENT event=complete','NS_MP event=ready') }
    'FlashSteps' { @('NS_FLASH event=complete','NS_FLASH_CLIENT event=complete','NS_FLASH event=server_ready') }
    default { throw "No automated completion contract for $Suite" }
}
$connected = [bool]$spec[1]
if ($WhatIf) { [pscustomobject]@{ Suite=$Suite; World=$worldPath; Connected=$connected; Settings=$settings.Text }; return }
$repository = [IO.Path]::GetFullPath((Join-Path $nsAddon '../../..'))
$modsRoot = Split-Path $nsAddon
$project = Join-Path $nsTestContent 'NobodysSeaTestContent.gproj'
$world = '$NobodysSea:' + $worldPath
$ServerDirectory = (Get-ReforgerInstallation server).install_dir
$GameDirectory = (Get-ReforgerInstallation game).install_dir
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe'
$clientExe = Join-Path $GameDirectory 'ArmaReforgerSteamDiag.exe'
$required = @($project, (Join-Path $nsAddon $worldPath), $serverExe, (Join-Path $nsAddon 'resourceDatabase.rdb'), (Join-Path $nsTestContent 'resourceDatabase.rdb'))
if ($connected) { $required += $clientExe }
foreach ($path in $required) { if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing: $path" } }
foreach ($root in @($nsAddon, $nsTestContent)) {
    $cache = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes((Join-Path $root 'resourceDatabase.rdb')))
    foreach ($meta in Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*.meta') {
        $guid = [regex]::Match([IO.File]::ReadAllText($meta.FullName), 'Name "\{([0-9A-Fa-f]{16})\}').Groups[1].Value
        if (!$guid) { continue }
        $bytes = for ($index = 14; $index -ge 0; $index -= 2) { [char][Convert]::ToByte($guid.Substring($index, 2), 16) }
        if (!$cache.Contains(-join $bytes)) { throw "Workbench must refresh resourceDatabase.rdb before testing: $($meta.Name)" }
    }
}
$Port = Get-NSFreePort $Port
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('NSTests/' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,6)) }
$session = [IO.Path]::GetFullPath($SessionDirectory)
if ($session -eq $repository -or $session.StartsWith($repository.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'SessionDirectory must be outside the repository.' }
if (Test-Path -LiteralPath $session) { throw 'SessionDirectory must be new.' }
$serverProfile = Join-Path $session 'server'
$clientProfile = Join-Path $session 'client'
Write-NSProfileSettings $serverProfile $settings.Text
if ($connected) { Write-NSProfileSettings $clientProfile $settings.Text }
$common = @('-gproj', (Quote-NSArgument $project), '-addons', 'CA781211D766934D,B2FC35E0102E446D', '-logsDir', 'ns-test', '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause')
$serverFps = if ($PSBoundParameters.ContainsKey('MaxFps')) { $MaxFps } else { 120 }
$serverArgs = $common + @('-noSound', '-maxFPS', "$serverFps", '-addonsDir', (Quote-NSArgument "$ServerDirectory/addons,$modsRoot"), '-server', $world, '-addr', "127.0.0.1:$Port", '-profile', (Quote-NSArgument $serverProfile))
$clientArgs = $common + @('-maxFPS', "$MaxFps", '-addonsDir', (Quote-NSArgument "$GameDirectory/addons,$modsRoot"), '-client', "127.0.0.1:$Port", '-profile', (Quote-NSArgument $clientProfile), '-forceUpdate', '-noFocus')
if ($Suite -eq 'FlashSteps') {
    # This suite checks that thunder plays, so its client mixes sound at zero volume.
    $silent = Join-Path $session 'silent.conf'
    [IO.File]::WriteAllText($silent, "EngineUserSettings {`n AudioSettings AudioSettings {`n  Volume 0`n  VolumeSfx 0`n  VolumeMusic 0`n  VolumeVoiceChat 0`n  VolumeDialog 0`n }`n}`n")
    $clientArgs += @('-cfg', (Quote-NSArgument $silent))
} else { $clientArgs += '-noSound' }
$fatal = 'NS_\w+ event=(error|play_failed)|NS_SEA .*?(rejected|material write failure|leaving sea as authored|could not write a flash step|could not apply replicated materials)'
$server = $null; $client = $null
$parityFailureAt = $null
$outcome = 'FAILED: timeout'
$begin = Get-Date
Write-Output "session: $session"
try {
    $server = Start-Process -FilePath $serverExe -ArgumentList $serverArgs -WorkingDirectory $repository -WindowStyle Hidden -PassThru
    while ((Get-Date) -lt $begin.AddSeconds($TimeoutSeconds)) {
        $serverText = @(Get-NSLogs $serverProfile) -join "`n"
        $clientText = @(Get-NSLogs $clientProfile) -join "`n"
        if ($serverText -match $fatal -or $clientText -match $fatal) {
            $outcome = 'FAILED: trial error logged'
            $parityError = '(?m)^.*NS_NET event=error client=0 parity=(ocean|river) reason=speeds_differ\s*$'
            $otherServerErrors = $serverText -replace $parityError, ''
            # Preserve the failure, but allow the owner's slightly later measurement to finish.
            $awaitOwner = $Suite -in @('SwimmerParity','RiverSwimmerParity') -and $serverText -match $parityError -and
                $otherServerErrors -notmatch $fatal -and $clientText -notmatch $fatal -and $clientText -notmatch $spec[1]
            if (!$awaitOwner) { break }
            if (!$parityFailureAt) { $parityFailureAt = Get-Date }
            if ((Get-Date) -ge $parityFailureAt.AddSeconds(10)) { break }
        }
        if ($connected -and !$client -and $serverText -match $spec[2]) {
            $style = if ($ShowClient) { 'Normal' } else { 'Hidden' }
            $client = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -WindowStyle $style -PassThru
        }
        $complete = $serverText -match $spec[0] -and (!$connected -or $clientText -match $spec[1])
        if ($Suite -eq 'Transition') {
            $complete = $complete -and $serverText -match 'NS_TRANSITION event=initial code=3 ' -and $serverText -match 'NS_TRANSITION event=auto_cycle from=3 to=4 ' -and $serverText -match 'NS_TRANSITION event=rise_complete code=4 '
        }
        if ($Suite -eq 'Multiplayer' -and $complete) {
            # Both peers pool the same probes over 30 s of a steady sea, at different times.
            $heights = @($serverText, $clientText) | ForEach-Object { [double]::Parse([regex]::Match($_, 'NS_MP\w* event=hs hs_m=([-+0-9.eE]+)').Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture) }
            if ([math]::Abs($heights[1] - $heights[0]) -gt 0.1 * $heights[0]) { $outcome = "FAILED: client wave height $($heights[1]) m differs from the server's $($heights[0]) m"; break }
        }
        if ($complete) { $outcome='COMPLETE'; break }
        foreach ($process in @($server,$client)) {
            if ($process) { $process.Refresh(); if ($process.HasExited) { throw "Engine exited early: $($process.ProcessName) code $($process.ExitCode)" } }
        }
        Start-Sleep -Seconds 1
    }
} catch { $outcome = 'FAILED: ' + $_.Exception.Message }
finally {
    try { Stop-NSOwnedProcess $client @($project,$clientProfile) }
    finally { Stop-NSOwnedProcess $server @($project,$serverProfile,$world) }
}
if ($outcome -eq 'COMPLETE' -and [int](Read-NSSetting $settings.Text 'm_bCouplingCapture' 0) -and $Suite -eq 'WindCoupling') {
    if (@(Get-ChildItem -LiteralPath $clientProfile -Recurse -File -Filter 'phase_*.bmp' | Where-Object Length -GT 0).Count -lt 2) { $outcome='FAILED: fewer than two client screenshots written' }
}
$lines = @("suite: $Suite", "world: $world", "duration_s: $([math]::Round(((Get-Date)-$begin).TotalSeconds,2))", "outcome: $outcome")
$lines += @(Get-NSLogs $serverProfile | ForEach-Object { 'server: ' + $_ })
$lines += @(Get-NSLogs $clientProfile | ForEach-Object { 'client: ' + $_ })
$summary = Join-Path $session 'summary.txt'
$lines | Set-Content -LiteralPath $summary -Encoding UTF8
$lines | Where-Object { $_ -match 'event=(complete|done|error|failed|pass|parity_result)|SCRIPT\s+\(F\)|^outcome:|^duration_s:' } | Write-Output
Write-Output "summary: $summary"
if ($outcome -ne 'COMPLETE') { exit 1 }
