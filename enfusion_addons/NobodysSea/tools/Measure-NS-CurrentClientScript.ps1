foreach ($role in @('server','client')) {
    $scriptLines = $serverLines
    if ($role -eq 'client') { $scriptLines = $clientLines }
    foreach ($field in @('bypass','subscribed','registered','physics_calls','roster','indexed')) {
        $metrics[$role + 'Script_' + $field] = @(Get-MetricSeries $scriptLines 'current_script' $field $phaseCount)
    }
    for ($phase = 0; $phase -lt $phaseCount; $phase++) {
        $expectBypass = $role -eq 'client' -and ($BypassClientCurrent -or ($Mode -eq 'ClientScript' -and $phase -in @(2,3)))
        $expectedRoster = 999
        if ($role -eq 'client') { $expectedRoster = 333 }
        if ($expectBypass) { $expectedRoster = 0 }
        if ($metrics[$role + 'Script_bypass'][$phase] -ne [int]$expectBypass -or
            $metrics[$role + 'Script_subscribed'][$phase] -ne [int](!$expectBypass) -or
            $metrics[$role + 'Script_registered'][$phase] -ne [int](!$expectBypass) -or
            $metrics[$role + 'Script_roster'][$phase] -ne $expectedRoster -or
            $metrics[$role + 'Script_indexed'][$phase] -ne $expectedRoster) {
            throw "Phase $phase $role current-script registration or roster did not match the requested bypass."
        }
        $calls = $metrics[$role + 'Script_physics_calls'][$phase]
        if (($expectBypass -and $calls -ne 0) -or (!$expectBypass -and $calls -le 0)) {
            throw "Phase $phase $role current-script callback did not match the requested bypass."
        }
    }
}
$analysisLines += 'client_script_verified: bypass removes our physics callback and current rosters; native bodies and replicated movement pass the shared fixture gates'

if ($Mode -eq 'ClientScript') {
    $metrics.clientFrameP95Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p95' 6)
    $metrics.clientFrameP99Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p99' 6)
    $quality = [ordered]@{
        stable = $true; fixtureValidated = $true; scriptBypassValidated = $true; maxDriftPct = 10
        clientOffDriftPct = [math]::Abs((Get-PercentChange $clientFrame[0] $clientFrame[5]))
        clientScriptEnabledDriftPct = [math]::Abs((Get-PercentChange $clientFrame[1] $clientFrame[4]))
        clientScriptBypassedDriftPct = [math]::Abs((Get-PercentChange $clientFrame[2] $clientFrame[3]))
        serverOffDriftPct = [math]::Abs((Get-PercentChange $serverSimulation[0] $serverSimulation[5]))
        serverCurrentDriftPct = [math]::Abs((Get-PercentChange $serverSimulation[1] $serverSimulation[4]))
    }
    Set-DriftStability $quality
    $off = ($clientFrame[0] + $clientFrame[5]) / 2
    $enabled = ($clientFrame[1] + $clientFrame[4]) / 2
    $bypassed = ($clientFrame[2] + $clientFrame[3]) / 2
    $comparison = [ordered]@{
        currentOffFrameMs = $off; currentOffFps = 1000 / $off
        clientScriptEnabledFrameMs = $enabled; clientScriptEnabledFps = 1000 / $enabled
        clientScriptBypassedFrameMs = $bypassed; clientScriptBypassedFps = 1000 / $bypassed
        bypassFrameChangeMs = $bypassed - $enabled
        bypassFrameChangePct = Get-PercentChange $enabled $bypassed
        bypassFpsChangePct = Get-PercentChange (1000 / $enabled) (1000 / $bypassed)
        remainingCurrentCostMs = $bypassed - $off
        clientScriptEnabledSimulationMs = ($clientSimulation[1] + $clientSimulation[4]) / 2
        clientScriptBypassedSimulationMs = ($clientSimulation[2] + $clientSimulation[3]) / 2
        clientScriptEnabledRenderMs = ($clientRender[1] + $clientRender[4]) / 2
        clientScriptBypassedRenderMs = ($clientRender[2] + $clientRender[3]) / 2
        serverCurrentScriptEnabledMs = ($serverSimulation[1] + $serverSimulation[4]) / 2
        serverCurrentScriptBypassedMs = ($serverSimulation[2] + $serverSimulation[3]) / 2
    }
    $rows = @(for ($phase = 0; $phase -lt 6; $phase++) {
        $label = 'current off; client script enabled'
        if ($phase -in @(1,4)) { $label = 'server current on; client script enabled; zero client impulses' }
        if ($phase -in @(2,3)) { $label = 'server current on; client current script bypassed' }
        [pscustomobject][ordered]@{
            phase = $phase; label = $label
            clientFps = 1000 / $clientFrame[$phase]; clientFrameP50Ms = $clientFrame[$phase]
            clientFrameP95Ms = $metrics.clientFrameP95Ms[$phase]; clientFrameP99Ms = $metrics.clientFrameP99Ms[$phase]
            clientSimulationP50Ms = $clientSimulation[$phase]; clientRenderP50Ms = $clientRender[$phase]
            serverSimulationP50Ms = $serverSimulation[$phase]; serverImpulses = $impulses[$phase]
            clientScriptBypassed = $metrics.clientScript_bypass[$phase]
            clientScriptPhysicsCalls = $metrics.clientScript_physics_calls[$phase]
            clientScriptRoster = $metrics.clientScript_roster[$phase]
            clientCurrentImpulses = $metrics.clientCurrentImpulses[$phase]
            clientBodies = $metrics.clientPresent[$phase]; serverBodies = $metrics.serverPresent[$phase]
            clientRemoteBodies = $metrics.clientRemote[$phase]
            clientNearTravel = $metrics.clientNearTravel[$phase]; clientFarTravel = $metrics.clientFarTravel[$phase]
            serverNearTravel = $metrics.serverNearTravel[$phase]; serverFarTravel = $metrics.serverFarTravel[$phase]
            serverRemoteTravel = $metrics.serverRemoteTravel[$phase]
        }
    })
    $analysisFile = Join-Path $session 'client-script.json'
    $record = [ordered]@{
        schemaVersion = 1; kind = 'NS_CurrentClientScriptComparison'; createdUtc = (Get-Date).ToUniversalTime().ToString('o')
        summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources; runOptions = $runOptions
        warmupSeconds = 10; sampleSeconds = 15
        policy = 'Native physics unchanged; server current on 999, client has 333 bodies and zero current impulses throughout; paired phases bypass only the client current script'
        metrics = $metrics; quality = $quality; comparison = $comparison; rows = $rows
    }
    [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
    $rows | Export-Csv -LiteralPath (Join-Path $session 'client-script.csv') -NoTypeInformation -Encoding UTF8
    $baseline = [ordered]@{
        schemaVersion = 1; kind = 'NS_CurrentPerformanceBaseline'; createdUtc = $record.createdUtc
        summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources
        sourceSweep = $analysisFile; sourcePhases = @(0,1,4,5); warmupSeconds = 10; sampleSeconds = 15
        policy = 'Server current only; client current script enabled; all 333 streamed client bodies retain native physics'
        metrics = (Select-PhaseMetrics $metrics @(0,1,4,5)); quality = $quality
    }
    $baselineName = 'baseline-candidate.json'
    if ($quality.stable) { $baselineName = 'baseline.json' }
    $savedBaseline = Join-Path $session $baselineName
    [IO.File]::WriteAllText($savedBaseline, ($baseline | ConvertTo-Json -Depth 8), $utf8)
    $analysisLines += "measurement_file: $analysisFile"
    $analysisLines += "measurement_stable: $($quality.stable); off_drift_pct: $($quality.clientOffDriftPct); enabled_drift_pct: $($quality.clientScriptEnabledDriftPct); bypassed_drift_pct: $($quality.clientScriptBypassedDriftPct)"
    $analysisLines += "baseline_file: $savedBaseline"
    $analysisLines += "compare client_script_enabled_fps=$([math]::Round($comparison.clientScriptEnabledFps,2)) client_script_bypassed_fps=$([math]::Round($comparison.clientScriptBypassedFps,2)) frame_change_ms=$([math]::Round($comparison.bypassFrameChangeMs,4)) frame_change_pct=$([math]::Round($comparison.bypassFrameChangePct,2))"
    if (!$quality.stable) { $outcome = 'FAILED: client-script controls or repeated samples drifted more than 10 percent; comparison is inconclusive' }
}
