[CmdletBinding()]
param(
    [string]$SettingsPath,
    [ValidateRange(30,1800)][int]$StartupTimeoutSeconds = 120,
    [ValidateRange(0,14400)][int]$TimeoutSeconds = 0,
    [string]$SessionDirectory,
    [string]$WorkbenchPath,
    [switch]$WhatIf
)

$ErrorActionPreference = 'Stop'
$nativeClock = [Diagnostics.Stopwatch]::StartNew()
. (Join-Path $PSScriptRoot 'NS-SeaStateTuning.ps1')
. (Join-Path $PSScriptRoot 'NS-TestRunner.ps1')
$authored = (New-NSTestSettings $SettingsPath 'SeaState').Text
$From = [int](Read-NSSetting $authored 'm_iSeaFirst' -1)
$To = [int](Read-NSSetting $authored 'm_iSeaLast' -1)
if ($From -lt 0 -and $To -lt 0) {
    $fixture = [IO.File]::ReadAllText((Join-Path $nsTestContent 'Prefabs/Testing/Fixtures/NS_SeaState.et'))
    $controller = [IO.File]::ReadAllText((Join-Path $nsAddon 'Prefabs/NS_SeaStateController.et'))
    $From = $To = [int](Read-NSSetting $fixture 'm_iInitialCode' (Read-NSSetting $controller 'm_iInitialCode' 3))
}
if ($From -lt 0) { $From = 0 }
if ($To -lt 0) { $To = 9 }
$MeasureSeconds = [int](Read-NSSetting $authored 'm_fSeaSampleSeconds' 30)
$ScatteringQuick = [bool][int](Read-NSSetting $authored 'm_bSeaVisualOnly' 0)
$PeriodSweep = [bool][int](Read-NSSetting $authored 'm_bSeaPeriodSweep' 0)
$QuickHeight = Read-NSSetting $authored 'm_bSeaQuickHeight' $null
$QuickHeight = if ($null -ne $QuickHeight) { [bool][int]$QuickHeight } else { $From -eq $To -and !$ScatteringQuick -and !$PeriodSweep -and $MeasureSeconds -le 30 }
$CameraHeight = [double](Read-NSSetting $authored 'm_fSeaCameraHeight' 25)
$Hour = [double](Read-NSSetting $authored 'm_fSeaHour' 12)
$Weather = Read-NSSetting $authored 'm_sSeaWeather' 'Clear'
$SurfaceParam = Read-NSSetting $authored 'm_sSeaSurfaceParam' $null
$SurfaceValue = [double](Read-NSSetting $authored 'm_fSeaSurfaceValue' 0)
$SimParam = Read-NSSetting $authored 'm_sSeaSimParam' $null
$SimValue = [double](Read-NSSetting $authored 'm_fSeaSimValue' 0)
if ($From -gt $To) { throw 'Sea First must be no greater than Sea Last.' }
if ($SimParam -eq 'OceanGridSize') { throw 'Edit OceanGridSize in the simulation .emat before Play; it cannot be changed safely at runtime.' }
if ($QuickHeight -and $ScatteringQuick) {
    throw 'Sea Quick Height is a fixed 20-second hold with a 15-second screening sample; do not combine it with Sea Visual Only.'
}
if ($PeriodSweep -and ($ScatteringQuick -or $QuickHeight)) {
    throw 'Sea Period Sweep is a fixed 60-second hold with 5 seconds settling and 50 seconds of sampling; do not combine it with other timing modes.'
}
$holdSeconds = if ($PeriodSweep) { 60 } elseif ($ScatteringQuick -or $QuickHeight) { 20 } else { $MeasureSeconds + 45 }
$sampleSeconds = if ($PeriodSweep) { 50 } elseif ($QuickHeight) { 15 } else { $MeasureSeconds }
if ($From -eq $To -and $sampleSeconds -le 60) {
    $StartupTimeoutSeconds = [Math]::Min($StartupTimeoutSeconds, 70)
    $TimeoutSeconds = if ($TimeoutSeconds) { [Math]::Min($TimeoutSeconds, 100) } else { 100 }
} elseif (!$TimeoutSeconds) {
    # The rendered world can advance below real time, especially in rough seas.
    $wallClockFactor = if ($PeriodSweep) { 3 } else { 1 }
    $TimeoutSeconds = $StartupTimeoutSeconds + ($To - $From + 1) * $holdSeconds * $wallClockFactor + 60
}
$addon = $nsAddon
$repository = [IO.Path]::GetFullPath((Join-Path $addon '..\..\..'))
$project = Join-Path $nsTestContent 'NobodysSeaTestContent.gproj'
$prefab = Join-Path $addon 'Prefabs\NS_SeaStateController.et'
$world = Join-Path $addon 'Worlds\Testing\NS_OceanTest\NS_OceanTest.ent'
$launcher = Join-Path $PSScriptRoot '../../tools/Open-EnfusionWorld.ps1'
foreach ($path in @($project, $world, $prefab, $launcher)) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required file not found: $path" }
}
$templates = @(Get-NSSeaTemplates $prefab)
if ($WhatIf) {
    [pscustomobject]@{ From=$From; To=$To; MeasureSeconds=$sampleSeconds; HoldSeconds=$holdSeconds; QuickHeight=[bool]$QuickHeight; StartupTimeoutSeconds=$StartupTimeoutSeconds; TimeoutSeconds=$TimeoutSeconds; CameraHeight=$CameraHeight; Hour=$Hour; Weather=$Weather }
    return
}
$prefabHash = (Get-FileHash -LiteralPath $prefab -Algorithm SHA256).Hash
$runId = Read-NSSetting $authored 'm_sRunId' ''
if (!$runId) { $runId = 'ns-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + ([guid]::NewGuid().ToString('N').Substring(0, 8)) }
if ($runId -notmatch '^[A-Za-z0-9-]+$') { throw 'Capture run IDs must use letters, digits and hyphens.' }
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) "NobodysSeaTrials\$runId" }
$session = [IO.Path]::GetFullPath($SessionDirectory).TrimEnd('\')
if ($session -ieq $repository -or $session.StartsWith($repository.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'SessionDirectory must be outside the repository so trial captures are not committed.'
}
if (Test-Path -LiteralPath $session) { throw 'SessionDirectory must be new; previous captures must not be mistaken for this run.' }
$logs = Join-Path $session 'logs'
New-Item -ItemType Directory -Path $logs -Force | Out-Null
$utf8 = New-Object Text.UTF8Encoding($false)
Copy-Item -LiteralPath $prefab -Destination (Join-Path $session 'templates.et')
$manifest = [ordered]@{
    Run = $runId; Project = $project; World = $world; First = $From; Last = $To
    MeasureSeconds = $(if ($ScatteringQuick) { $null } else { $sampleSeconds })
    SettleSeconds = $(if ($PeriodSweep) { 5 } elseif ($ScatteringQuick) { 6 } elseif ($QuickHeight) { 2 } else { 30 }); HoldSeconds = $holdSeconds
    ScatteringQuick = [bool]$ScatteringQuick
    QuickHeight = [bool]$QuickHeight
    PeriodSweep = [bool]$PeriodSweep
    Station = @(1930,2,6900)
    CameraHeight = $CameraHeight; Hour = $Hour; Weather = $Weather
    SurfaceParam = $SurfaceParam; SurfaceValue = $SurfaceValue
    SimParam = $SimParam; SimValue = $SimValue; PrefabSHA256 = $prefabHash
    Templates = @($templates | Where-Object { $_.Code -ge $From -and $_.Code -le $To })
}
[IO.File]::WriteAllText((Join-Path $session 'settings.json'), ($manifest | ConvertTo-Json -Depth 5), $utf8)
$logPattern = 'NS_TEST|NS_TRIAL|NS_WAVE|NS_BUOY|NS_SEA|SCRIPT\s+\(F\)|Can.t compile|Virtual Machine Exception|Assertion failed|ENGINE\s+\(F\)|SteamAPI_Init failed|Could not initialize platform|Application hangs'
$invariant = [Globalization.CultureInfo]::InvariantCulture
$workbenchProfile = Join-Path $session 'workbench'
$overrides = @{
    m_iSeaFirst=$From; m_iSeaLast=$To; m_fSeaSampleSeconds=$sampleSeconds; m_sRunId=$runId
    m_bSeaQuickHeight=[bool]$QuickHeight
}
$testSettings = New-NSTestSettings $SettingsPath 'SeaState' $overrides
Write-NSProfileSettings $workbenchProfile $testSettings.Text
$engineArgs = @('-addons', 'CA781211D766934D,B2FC35E0102E446D', '-wbModule=WorldEditor', '-run', '-load', $world,
    '-profile', $workbenchProfile, '-logsDir', $logs, '-plugin=NS_PlayOnLoadPlugin', '-noPause', '-forceUpdate')
$launcherArgs = @{ ProjectPath = $project; EngineArgs = $engineArgs; PassThru = $true; Hidden = $true }
if ($WorkbenchPath) { $launcherArgs.WorkbenchPath = $WorkbenchPath }

Write-Output "Nobody's Sea trial: $session"
Write-Output "States $From-$To; $holdSeconds simulated seconds per state. Startup limit: $StartupTimeoutSeconds s."
$started = $null
$trialLock = $null
$outcome = $null
$seen = New-Object 'System.Collections.Generic.HashSet[string]'
try {
    # Workbench shares its user profile; do not run two automatic captures at once.
    $lockPath = Join-Path ([IO.Path]::GetTempPath()) 'NobodysSea-SeaStateTrial.lock'
    $trialLock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    if ($nativeClock.Elapsed.TotalSeconds -ge $TimeoutSeconds) { throw 'Setup exhausted the native time budget before launch.' }
    $started = & $launcher @launcherArgs 6> $null
    if (!$started) { throw 'Workbench launcher returned no process.' }
    Write-Output "Workbench PID=$($started.Id)"
    $launchedAt = Get-Date
    while (!$outcome -and $nativeClock.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        $lines = @(Get-NSLogs $logs $logPattern)
        foreach ($line in $lines) {
            if ($line -match 'NS_(TRIAL|WAVE|BUOY)|SCRIPT\s+\(F\)' -and $seen.Add($line)) { Write-Output $line }
        }
        $logText = $lines -join "`n"
        if ($logText -match 'NS_TEST event=error|NS_TRIAL event=(play_failed|error)|NS_TRIAL state=\d+ applied=0|NS_TRIAL_(SIM|SURFACE) .*applied=(0|false)|NS_(WAVE|BUOY) event=error|NS_SEA .*?(rejected|material write failure|leaving sea as authored|could not write a flash step|could not apply replicated materials)') {
            $outcome = 'FAILED: trial log reports an error'
            break
        }
        $complete = $logText -match 'NS_TRIAL event=project_loaded id=NobodysSeaTestContent' -and
            $logText -match 'NS_TRIAL event=play_started world=' -and
            $logText -match "NS_TRIAL event=config first=$From last=$To "
        for ($code = $From; $code -le $To; $code++) {
            if ($logText -notmatch "NS_TRIAL state=$code applied=1") { $complete = $false }
            if (!$ScatteringQuick) {
                if ($logText -notmatch "NS_WAVE event=hs code=$code .* hs_m=[0-9.Ee+-]+ samples=\d+ sampled_s=") { $complete = $false }
                if ($logText -notmatch "NS_WAVE event=series code=$code path=\S+/waves_$code\.csv samples=\d+") { $complete = $false }
                if ($logText -notmatch "NS_BUOY event=hs code=$code buoy_hs_m=[0-9.Ee+-]+ local_water_hs_m=[0-9.Ee+-]+ samples=\d+") { $complete = $false }
                if ($logText -notmatch "NS_BUOY event=series code=$code path=\S+/buoy_$code\.csv samples=\d+") { $complete = $false }
            }
        }
        if ($logText -notmatch 'NS_TRIAL event=finished') { $complete = $false }
        if ($complete) { $outcome = "COMPLETE: states $From-$To"; break }
        if ($logText -notmatch 'NS_TRIAL state=\d+ applied=1' -and (Get-Date) -gt $launchedAt.AddSeconds($StartupTimeoutSeconds)) {
            $outcome = 'FAILED: startup deadline reached before the camera and sea were ready'
            break
        }
        $started.Refresh()
        if ($started.HasExited) { $outcome = "FAILED: Workbench exited with code $($started.ExitCode)"; break }
        Start-Sleep -Seconds 2
    }
    if (!$outcome) { $outcome = "FAILED: trial incomplete after $TimeoutSeconds seconds" }
}
catch { $outcome = "FAILED: $($_.Exception.Message)" }
finally {
    try {
        $waitSeconds = if ($From -eq $To -and $sampleSeconds -le 60) { [Math]::Max(0, [Math]::Min(20, 120 - $nativeClock.Elapsed.TotalSeconds)) } else { 20 }
        Stop-NSOwnedProcess $started @() $waitSeconds
    }
    catch { $outcome = "FAILED: could not stop owned Workbench PID $($started.Id): $($_.Exception.Message)" }
    finally {
        if ($trialLock) { $trialLock.Dispose() }
        $nativeClock.Stop()
    }
}
if ($From -eq $To -and $sampleSeconds -le 60 -and $nativeClock.Elapsed.TotalSeconds -gt 120) { $outcome = 'FAILED: native setup, capture and cleanup exceeded two minutes' }
[IO.File]::WriteAllText((Join-Path $session 'native-runtime.json'), ([ordered]@{ DurationSeconds=$nativeClock.Elapsed.TotalSeconds; CaptureBudgetSeconds=$TimeoutSeconds; StartupBudgetSeconds=$StartupTimeoutSeconds; CleanupReserveSeconds=20; First=$From; Last=$To } | ConvertTo-Json), $utf8)
Write-Output ('Native setup, capture and cleanup: {0:N1} s' -f $nativeClock.Elapsed.TotalSeconds)

$lines = @(Get-NSLogs $logs $logPattern)
$summary = @("project: $project", "world: $world", "logs: $logs", "settings: $(Join-Path $session 'settings.json')") + $lines
$profileRoot = Join-Path $workbenchProfile 'profile'
foreach ($code in $From..$To) {
    foreach ($csv in @("waves_$code.csv", "buoy_$code.csv")) {
        $candidate = Join-Path $profileRoot "NobodysSea\SeaStateTrial\$runId\$csv"
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { Copy-Item -LiteralPath $candidate -Destination (Join-Path $session $csv) }
    }
}
if ((Get-FileHash -LiteralPath $prefab -Algorithm SHA256).Hash -ne $prefabHash) {
    $outcome = 'FAILED: template prefab changed during capture; settings and images cannot be associated reliably'
}

$results = @(for ($code = $From; $code -le $To; $code++) {
    $template = $templates | Where-Object Code -eq $code
    $band = Get-NSSeaBand $code
    $height = $null; $samples = $null; $sampledSeconds = $null
    foreach ($line in $lines) {
        if ($line -match "NS_WAVE event=hs code=$code .* hs_m=([0-9.Ee+-]+) samples=(\d+) sampled_s=([0-9.Ee+-]+)") {
            $height = [double]::Parse($Matches[1], $invariant)
            $samples = [int]$Matches[2]
            $sampledSeconds = [double]::Parse($Matches[3], $invariant)
        }
    }
    $measurement = $null
    $series = Join-Path $session "waves_$code.csv"
    if (Test-Path -LiteralPath $series) {
        try {
            $measurement = Measure-NSWaveSeries -Path $series -RequestedState $code
            if ($null -eq $height -or $measurement.Samples -ne $samples -or
                [Math]::Abs($measurement.HsMetres - $height) -gt [Math]::Max(0.000001, $height * 0.005)) {
                throw 'Raw series does not reproduce the logged Hs/sample count.'
            }
            if ($measurement.SampledSeconds -lt $sampleSeconds - 0.25) { throw 'Raw measurement interval is incomplete.' }
            $height = $measurement.HsMetres
        }
        catch { $outcome = "FAILED: state $code measurement: $($_.Exception.Message)"; $measurement = $null }
    }
    elseif (!$ScatteringQuick -and $outcome -like 'COMPLETE:*') { $outcome = "FAILED: missing raw measurement for state $code" }
    $heightResult = if ($ScatteringQuick) { 'NOT MEASURED' } else { 'MISSING' }
    $measuredState = $null
    $heightValidation = $heightResult
    if ($null -ne $height) { $heightResult = Get-NSSeaHeightResult $code $height }
    if ($measurement) { $measuredState = $measurement.MeasuredState; $heightValidation = $measurement.HeightValidation }
    $buoyHs = $null; $localWaterHs = $null; $maxBuoyDrift = $null; $buoySamples = $null
    $buoySeries = Join-Path $session "buoy_$code.csv"
    if (Test-Path -LiteralPath $buoySeries) {
        try {
            $buoyRows = @(Import-Csv -LiteralPath $buoySeries)
            $buoyStats = Get-NSWaveVariance @($buoyRows | ForEach-Object { [pscustomobject]@{ Height = [double]::Parse($_.height_m, $invariant) } })
            $localStats = Get-NSWaveVariance @($buoyRows | ForEach-Object { [pscustomobject]@{ Height = [double]::Parse($_.water_m, $invariant) } })
            $maxBuoyDrift = ($buoyRows | ForEach-Object { [double]::Parse($_.drift_m, $invariant) } | Measure-Object -Maximum).Maximum
            $buoySamples = $buoyRows.Count
            $buoyHs = $buoyStats.Hs; $localWaterHs = $localStats.Hs
            $buoyLog = @($lines | Where-Object { $_ -match "NS_BUOY event=hs code=$code " } | Select-Object -Last 1)
            if ($buoyLog.Count -ne 1 -or $buoyLog[0] -notmatch 'buoy_hs_m=([0-9.Ee+-]+) local_water_hs_m=([0-9.Ee+-]+) samples=(\d+) max_drift_m=([0-9.Ee+-]+)' -or
                [int]$Matches[3] -ne $buoySamples -or
                [Math]::Abs($buoyHs - [double]::Parse($Matches[1], $invariant)) -gt 0.01 -or
                [Math]::Abs($localWaterHs - [double]::Parse($Matches[2], $invariant)) -gt 0.01) {
                throw 'Raw buoy series does not reproduce the logged height estimates.'
            }
        }
        catch { $outcome = "FAILED: state $code buoy measurement: $($_.Exception.Message)" }
    }
    elseif (!$ScatteringQuick -and $outcome -like 'COMPLETE:*') { $outcome = "FAILED: missing raw buoy series for state $code" }
    [pscustomobject][ordered]@{
        State = $code; Name = $band.Name; Wind = $template.Wind; Amplitude = $template.Amplitude
        Choppiness = $template.Choppiness; Foam = $template.Foam; Scattering = $template.Scattering; HsMetres = $height
        MeasuredState = $measuredState; HeightValidation = $heightValidation
        HeightResult = $heightResult; Samples = $samples; SampledSeconds = $sampledSeconds
        H13Metres = $measurement.H13Metres; LargestWaveMetres = $measurement.LargestWaveMetres
        BuoyHsMetres = $buoyHs; WaterAtBuoyHsMetres = $localWaterHs; BuoyMaxDriftMetres = $maxBuoyDrift; BuoySamples = $buoySamples; BuoySeries = $buoySeries
        CompleteWaves = $measurement.CompleteWaves; MeanCrossingPeriodSeconds = $measurement.MeanCrossingPeriodSeconds
        FirstHalfHs = $measurement.FirstHalfHs; SecondHalfHs = $measurement.SecondHalfHs
        HalfDifferencePercent = $measurement.HalfDifferencePercent; MaxGapSeconds = $measurement.MaxGapSeconds
        Series = $series
    }
})
$results | Export-Csv -LiteralPath (Join-Path $session 'results.csv') -NoTypeInformation -Encoding UTF8
[IO.File]::WriteAllText((Join-Path $session 'results.json'), (ConvertTo-Json -InputObject $results -Depth 4), $utf8)
$summary += "outcome: $outcome"
[IO.File]::WriteAllLines((Join-Path $session 'summary.txt'), [string[]]$summary, $utf8)

function Escape-Html($value) { return [Net.WebUtility]::HtmlEncode([string]$value) }
$html = New-Object Text.StringBuilder
[void]$html.AppendLine('<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Nobody''s Sea tuning review</title><style>body{font:16px system-ui;margin:32px;background:#111b27;color:#e7eef6;max-width:1600px}h1,h2{font-weight:600}section{margin:32px 0;padding:20px;background:#1b2939;border-radius:10px}a{color:#9dd5ff}code{color:#9dd5ff}strong{color:#ffd291}</style><h1>Nobody''s Sea &mdash; tuning review</h1>')
[void]$html.AppendLine('<p><strong>' + (Escape-Html $outcome) + '</strong></p>')
$timingDescription = if ($ScatteringQuick) { '20 s visual hold; wave height not measured' } elseif ($QuickHeight) { '20 s hold; 2 s settle; 15 s wave-height screening sample' } else { "settle 30 s; requested sample $MeasureSeconds s" }
[void]$html.AppendLine("<p>Run <code>$(Escape-Html $runId)</code>, states $From-$To. Camera $CameraHeight m above mean sea level &middot; hour $Hour &middot; $(Escape-Html $Weather) &middot; $timingDescription. Same camera for every state.</p>")
if (!$ScatteringQuick) {
    [void]$html.AppendLine('<p>Hs is 4 &times; standard deviation of water elevation at the fixed station (1930, 2, 6900). The CSV reproduces the engine estimate independently. Measured state comes from Hs, regardless of the template label. A short sample is a screening estimate.</p><p>SUPPORTED AT STATION requires at least 180 seconds, adequate sampling, at least 20 complete waves (except glassy state 0), first/second half Hs within 15%, and the same requested WMO band in both halves and the full sample. These are game-calibration gates, not WMO certification. Visual review remains separate.</p>')
}
[void]$html.AppendLine('<p><a href="settings.json">Exact settings</a> &middot; <a href="results.csv">Results table</a> &middot; <a href="summary.txt">Log summary</a></p>')
foreach ($result in $results) {
    $band = Get-NSSeaBand $result.State
    $range = if ($result.State -eq 0) { '0 m' } elseif ($result.State -eq 9) { 'greater than 14 m' } else { "greater than $($band.Lower), up to $($band.Upper) m" }
    [void]$html.AppendLine("<section><h2>State $($result.State) &mdash; $(Escape-Html $result.Name)</h2><p>Target Hs: $range.</p>")
    if ($ScatteringQuick) {
        [void]$html.AppendLine('<p>Wave height not measured in this scattering capture.</p>')
    } else {
        [void]$html.AppendLine("<p>Measured: <strong>$($result.HsMetres) m &mdash; $($result.HeightResult)</strong> ($($result.SampledSeconds) s, $($result.Samples) samples). Measured WMO state: <strong>$($result.MeasuredState)</strong>. Height validation: <strong>$($result.HeightValidation)</strong>.</p><p>H1/3: $($result.H13Metres) m; largest complete wave: $($result.LargestWaveMetres) m; $($result.CompleteWaves) complete waves; mean crossing period: $($result.MeanCrossingPeriodSeconds) s.</p><p>First half Hs: $($result.FirstHalfHs) m; second half: $($result.SecondHalfHs) m; difference: $($result.HalfDifferencePercent)%. <a href='waves_$($result.State).csv'>Raw water-height samples</a></p><p>Buoyant float motion Hs: $($result.BuoyHsMetres) m; animated water at float Hs: $($result.WaterAtBuoyHsMetres) m; maximum float drift: $($result.BuoyMaxDriftMetres) m. <a href='buoy_$($result.State).csv'>Raw float and local-water samples</a>. Float motion is an uncalibrated cross-check, not the WMO classifier.</p>")
    }
    $materialValues = foreach ($name in @('Wind','Amplitude','Choppiness','Foam','Scattering')) {
        $value = $result.$name
        if ($null -eq $value) { $value = 'engine default' }
        "$name=$value"
    }
    [void]$html.AppendLine("<p><code>$($materialValues -join ' ')</code></p></section>")
}
[void]$html.AppendLine('</html>')
[IO.File]::WriteAllText((Join-Path $session 'review.html'), $html.ToString(), $utf8)
if ($ScatteringQuick) { $results | Format-Table State,Name,Wind,Amplitude,Choppiness,Foam,Scattering }
else { $results | Format-Table State,HsMetres,MeasuredState,HeightResult,HeightValidation }
Write-Output $outcome
Write-Output "Review: $(Join-Path $session 'review.html')"
Write-Output "Results: $(Join-Path $session 'results.json')"
Write-Output "Summary: $(Join-Path $session 'summary.txt')"
if ($outcome -notlike 'COMPLETE:*') { exit 1 }
