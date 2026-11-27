$metrics.clientFrameP95Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p95' 8)
$metrics.clientFrameP99Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p99' 8)
$pairs = [ordered]@{
    SimulationOff = @(0,7); SimulationOn = @(1,6)
    CollisionOff = @(3,4); CollisionOn = @(2,5)
}
$quality = [ordered]@{
    stable = $true; fixtureValidated = $true; scriptBypassValidated = $true; maxDriftPct = 10
}
$comparison = [ordered]@{}
foreach ($name in $pairs.Keys) {
    $indices = $pairs[$name]
    $frame = ($clientFrame[$indices[0]] + $clientFrame[$indices[1]]) / 2
    $comparison[$name] = [ordered]@{
        clientFrameMs = $frame; clientFps = 1000 / $frame
        clientSimulationMs = ($clientSimulation[$indices[0]] + $clientSimulation[$indices[1]]) / 2
        clientRenderMs = ($clientRender[$indices[0]] + $clientRender[$indices[1]]) / 2
        serverSimulationMs = ($serverSimulation[$indices[0]] + $serverSimulation[$indices[1]]) / 2
    }
    $quality[$name + 'ClientDriftPct'] = [math]::Abs((Get-PercentChange $clientFrame[$indices[0]] $clientFrame[$indices[1]]))
    $quality[$name + 'ServerDriftPct'] = [math]::Abs((Get-PercentChange $serverSimulation[$indices[0]] $serverSimulation[$indices[1]]))
}
Set-DriftStability $quality
$comparison.collisionChangeCurrentOffMs = $comparison.CollisionOff.clientFrameMs - $comparison.SimulationOff.clientFrameMs
$comparison.collisionChangeCurrentOnMs = $comparison.CollisionOn.clientFrameMs - $comparison.SimulationOn.clientFrameMs
$comparison.collisionChangeCurrentOnPct = Get-PercentChange $comparison.SimulationOn.clientFrameMs $comparison.CollisionOn.clientFrameMs
$comparison.simulationCurrentCostMs = $comparison.SimulationOn.clientFrameMs - $comparison.SimulationOff.clientFrameMs
$comparison.collisionCurrentCostMs = $comparison.CollisionOn.clientFrameMs - $comparison.CollisionOff.clientFrameMs
$rows = @(for ($phase = 0; $phase -lt 8; $phase++) {
    $bodyMode = 'Simulation'
    if ($phase -in @(2,3,4,5)) { $bodyMode = 'Collision' }
    [pscustomobject][ordered]@{
        phase = $phase; clientBodyMode = $bodyMode; serverCurrent = $phase -in @(1,2,5,6)
        clientFps = 1000 / $clientFrame[$phase]; clientFrameP50Ms = $clientFrame[$phase]
        clientFrameP95Ms = $metrics.clientFrameP95Ms[$phase]; clientFrameP99Ms = $metrics.clientFrameP99Ms[$phase]
        clientSimulationP50Ms = $clientSimulation[$phase]; clientRenderP50Ms = $clientRender[$phase]
        serverSimulationP50Ms = $serverSimulation[$phase]; serverImpulses = $impulses[$phase]
        clientBodies = $metrics.clientPresent[$phase]; clientSimulated = $metrics.clientSimulated[$phase]
        clientCollisionOnly = $metrics.clientCollisionOnly[$phase]; clientRemoteBodies = $metrics.clientRemote[$phase]
        clientScriptPhysicsCalls = $metrics.clientScript_physics_calls[$phase]
        clientCurrentImpulses = $metrics.clientCurrentImpulses[$phase]
        clientNearTravel = $metrics.clientNearTravel[$phase]; clientFarTravel = $metrics.clientFarTravel[$phase]
        serverNearTravel = $metrics.serverNearTravel[$phase]; serverFarTravel = $metrics.serverFarTravel[$phase]
        serverRemoteTravel = $metrics.serverRemoteTravel[$phase]
    }
})
$analysisFile = Join-Path $session 'native-proxy.json'
$record = [ordered]@{
    schemaVersion = 1; kind = 'NS_CurrentNativeProxyComparison'; createdUtc = (Get-Date).ToUniversalTime().ToString('o')
    summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources; runOptions = $runOptions
    warmupSeconds = 10; sampleSeconds = 15
    policy = '999 server simulated heavy spheres; 333 streamed client bodies; zero client current callbacks or impulses; native body mode changes only at phase boundaries'
    metrics = $metrics; quality = $quality; comparison = $comparison; rows = $rows
}
[IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
$rows | Export-Csv -LiteralPath (Join-Path $session 'native-proxy.csv') -NoTypeInformation -Encoding UTF8
$analysisLines += "measurement_file: $analysisFile"
$analysisLines += "measurement_stable: $($quality.stable)"
foreach ($name in $pairs.Keys) {
    $value = $comparison[$name]
    $analysisLines += "compare $name client_fps=$([math]::Round($value.clientFps,2)) client_frame_ms=$([math]::Round($value.clientFrameMs,4)) client_drift_pct=$([math]::Round($quality[$name + 'ClientDriftPct'],2)) server_simulation_drift_pct=$([math]::Round($quality[$name + 'ServerDriftPct'],2))"
}
foreach ($bodyMode in @('Simulation','Collision')) {
    $indices = @(0,1,6,7)
    if ($bodyMode -eq 'Collision') { $indices = @(3,2,5,4) }
    $baselineIdentity = [ordered]@{}
    foreach ($key in $identity.Keys) { $baselineIdentity[$key] = $identity[$key] }
    $baselineIdentity.clientPhysicsMode = $bodyMode
    $baselineQuality = [ordered]@{ stable = $true; maxDriftPct = 10; fixtureValidated = $true; scriptBypassValidated = $true }
    foreach ($key in $quality.Keys) {
        if ($key.StartsWith($bodyMode) -and $key.EndsWith('DriftPct')) {
            $baselineQuality[$key] = $quality[$key]
            if ($quality[$key] -gt 10) { $baselineQuality.stable = $false }
        }
    }
    $baseline = [ordered]@{
        schemaVersion = 1; kind = 'NS_CurrentPerformanceBaseline'; createdUtc = $record.createdUtc
        summaryFile = $summaryFile; identity = $baselineIdentity; scriptSources = $scriptSources
        sourceSweep = $analysisFile; sourcePhases = $indices; warmupSeconds = 10; sampleSeconds = 15
        policy = "Heavy sphere client $bodyMode; client current bypassed; all current applied by the server"
        metrics = (Select-PhaseMetrics $metrics $indices); quality = $baselineQuality
    }
    $suffix = ''
    if (!$baselineQuality.stable) { $suffix = '-candidate' }
    $savedBaseline = Join-Path $session ('baseline-' + $bodyMode.ToLowerInvariant() + $suffix + '.json')
    [IO.File]::WriteAllText($savedBaseline, ($baseline | ConvertTo-Json -Depth 8), $utf8)
    $analysisLines += "baseline_file: $savedBaseline"
    Write-TuneCommand $bodyMode.ToLowerInvariant() (Get-ModeSettings 'Tune' $bodyMode $ClientPopulation) $savedBaseline $TimeoutSeconds
}
if (!$quality.stable) { $outcome = 'FAILED: native body-mode repeated samples drifted more than 10 percent; comparison is inconclusive' }
