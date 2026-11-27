$rangeClientLines = @($clientLines | ForEach-Object { $_ -replace 'event=(range_state|range_motion) client=[01] phase=', 'event=$1 phase=' })
$rangeServerLines = @($serverLines | ForEach-Object { $_ -replace 'event=(range_state|range_motion) client=[01] phase=', 'event=$1 phase=' })
$stateFields = [ordered]@{
    Present = 'present'; Near = 'near'; Far = 'far'; Remote = 'remote'; Simulated = 'simulated'; CollisionOnly = 'collision_only'
    CurrentImpulses = 'client_impulses'; Responsive = 'client_responsive'; NearCurrentTouched = 'client_near_touched'; FarCurrentTouched = 'client_far_touched'
}
$motionFields = [ordered]@{
    NearTravel = 'near_dx'; FarTravel = 'far_dx'; RemoteTravel = 'remote_dx'
    Contacts = 'contacts'; BadGeometry = 'bad_geometry'; UnexpectedState = 'unexpected_state'; Untracked = 'untracked'
    MaxTiltDegrees = 'max_tilt_deg'; MaxAngularRadiansPerSecond = 'max_angular_rps'
}
$roles = @('server')
if (!$ServerOnly) { $roles += 'client' }
foreach ($role in $roles) {
    $roleLines = $rangeServerLines
    if ($role -eq 'client') { $roleLines = $rangeClientLines }
    foreach ($key in $stateFields.Keys) {
        $metrics[$role + $key] = @(Get-MetricSeries $roleLines 'range_state' $stateFields[$key] $phaseCount)
    }
    foreach ($key in $motionFields.Keys) {
        $metrics[$role + $key] = @(for ($phase = 0; $phase -lt $phaseCount; $phase++) {
            Get-PhaseMetric $roleLines 'range_motion' $phase $motionFields[$key] -AllowNegative:($key.EndsWith('Travel'))
        })
    }
}
for ($phase = 0; $phase -lt $phaseCount; $phase++) {
    $clientCurrentOn = $false
    if ($Mode -eq 'Range') { $clientCurrentOn = $phase -eq 2 -or $phase -eq 3 }
    elseif ($ClientCurrentRadius) { $clientCurrentOn = $phase -eq 1 }
    foreach ($role in $roles) {
        $expectedPresent = 999
        $expectedRemote = 666
        if ($role -eq 'client') { $expectedPresent = 333; $expectedRemote = 0 }
        $expectedCollision = 0
        if ($role -eq 'client' -and (($Mode -eq 'NativeProxy' -and $phase -in @(2,3,4,5)) -or $SphereClientPhysics -eq 'Collision')) { $expectedCollision = 333 }
        if ($metrics[$role + 'Present'][$phase] -ne $expectedPresent -or
            $metrics[$role + 'Near'][$phase] -ne 111 -or $metrics[$role + 'Far'][$phase] -ne 222 -or
            $metrics[$role + 'Remote'][$phase] -ne $expectedRemote -or
            $metrics[$role + 'Simulated'][$phase] -ne ($expectedPresent - $expectedCollision) -or
            $metrics[$role + 'CollisionOnly'][$phase] -ne $expectedCollision) {
            throw "Phase $phase $role population or native physics state does not match the three-group fixture. Inspect range_state in the logs."
        }
        foreach ($key in @('Contacts','BadGeometry','UnexpectedState','Untracked','FarCurrentTouched')) {
            if ($metrics[$role + $key][$phase] -ne 0) { throw "Phase $phase $role has nonzero $key; the sample is invalid." }
        }
        if ($metrics[$role + 'MaxAngularRadiansPerSecond'][$phase] -gt 1) {
            throw "Phase $phase $role exceeded the 1 radian per second spin limit."
        }
        $expectedTouched = 0
        if ($role -eq 'client' -and $clientCurrentOn) { $expectedTouched = 111 }
        if ($metrics[$role + 'NearCurrentTouched'][$phase] -ne $expectedTouched -or $metrics[$role + 'Responsive'][$phase] -ne $expectedTouched) {
            throw "Phase $phase $role current reached an unexpected number of near buoys."
        }
        $roleImpulses = $metrics[$role + 'CurrentImpulses'][$phase]
        if (($expectedTouched -eq 111 -and $roleImpulses -le 0) -or ($expectedTouched -eq 0 -and $roleImpulses -ne 0)) {
            throw "Phase $phase $role recorded an unexpected client-current impulse count."
        }
    }
}
if ($ServerOnly) {
    $analysisLines += 'fixture_validated: server 999 simulated in three groups of 333; no client was launched'
} else {
    $analysisLines += 'fixture_validated: server 999 simulated; client 333 streamed with requested native body state; 666 remote absent; client-current recipients verified per phase'
}

if ($Mode -eq 'Range') {
    $metrics.clientFrameP95Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p95' 6)
    $metrics.clientFrameP99Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p99' 6)
    $quality = [ordered]@{
        stable = $true
        fixtureValidated = $true
        maxDriftPct = 10
        clientOffDriftPct = [math]::Abs((Get-PercentChange $clientFrame[0] $clientFrame[5]))
        clientServerCurrentDriftPct = [math]::Abs((Get-PercentChange $clientFrame[1] $clientFrame[4]))
        clientLocalCurrentDriftPct = [math]::Abs((Get-PercentChange $clientFrame[2] $clientFrame[3]))
        serverOffDriftPct = [math]::Abs((Get-PercentChange $serverFrame[0] $serverFrame[5]))
        serverCurrentDriftPct = [math]::Abs((Get-PercentChange $serverFrame[1] $serverFrame[4]))
    }
    Set-DriftStability $quality
    $serverCurrentFrame = ($clientFrame[1] + $clientFrame[4]) / 2
    $localCurrentFrame = ($clientFrame[2] + $clientFrame[3]) / 2
    $offFrame = ($clientFrame[0] + $clientFrame[5]) / 2
    $comparison = [ordered]@{
        observedGroupRadiusMetres = $LayoutRadius
        serverBodies = 999; clientStreamedBodies = 333; clientCurrentBodies = 111; clientServerCurrentOnlyBodies = 222
        offMedianFps = 1000 / $offFrame
        serverCurrentOnlyMedianFps = 1000 / $serverCurrentFrame
        serverAndClientCurrentMedianFps = 1000 / $localCurrentFrame
        serverCurrentOnlyFrameMs = $serverCurrentFrame
        serverAndClientCurrentFrameMs = $localCurrentFrame
        clientCurrentFrameTimeChangePct = Get-PercentChange $serverCurrentFrame $localCurrentFrame
        serverCurrentOnlySimulationMs = ($clientSimulation[1] + $clientSimulation[4]) / 2
        serverAndClientCurrentSimulationMs = ($clientSimulation[2] + $clientSimulation[3]) / 2
        serverCurrentOnlyRenderMs = ($clientRender[1] + $clientRender[4]) / 2
        serverAndClientCurrentRenderMs = ($clientRender[2] + $clientRender[3]) / 2
    }
    $rows = @(for ($phase = 0; $phase -lt 6; $phase++) {
        $radius = 0
        $label = 'current off'
        if ($phase -eq 1 -or $phase -eq 4) { $label = 'server current only' }
        if ($phase -eq 2 -or $phase -eq 3) { $label = 'server current plus client current on 111'; $radius = $LayoutRadius }
        [pscustomobject][ordered]@{
            phase = $phase; label = $label; clientCurrentRadiusMetres = $radius
            clientMedianFps = 1000 / $clientFrame[$phase]
            clientFrameP50Ms = $clientFrame[$phase]
            clientFrameP95Ms = $metrics.clientFrameP95Ms[$phase]
            clientFrameP99Ms = $metrics.clientFrameP99Ms[$phase]
            clientSimulationP50Ms = $clientSimulation[$phase]
            clientRenderP50Ms = $clientRender[$phase]
            serverSimulationP50Ms = $serverSimulation[$phase]
            serverImpulses = $impulses[$phase]
            clientCurrentImpulses = $metrics.clientCurrentImpulses[$phase]
            clientCurrentRecipients = $metrics.clientNearCurrentTouched[$phase]
            clientCurrentResponsive = $metrics.clientResponsive[$phase]
            clientPresent = $metrics.clientPresent[$phase]
            clientNear = $metrics.clientNear[$phase]; clientFar = $metrics.clientFar[$phase]; clientRemote = $metrics.clientRemote[$phase]
            clientSimulated = $metrics.clientSimulated[$phase]
            serverPresent = $metrics.serverPresent[$phase]; serverRemote = $metrics.serverRemote[$phase]
            clientNearTravel = $metrics.clientNearTravel[$phase]; clientFarTravel = $metrics.clientFarTravel[$phase]
            serverNearTravel = $metrics.serverNearTravel[$phase]; serverFarTravel = $metrics.serverFarTravel[$phase]; serverRemoteTravel = $metrics.serverRemoteTravel[$phase]
            clientMaxTiltDegrees = $metrics.clientMaxTiltDegrees[$phase]; serverMaxTiltDegrees = $metrics.serverMaxTiltDegrees[$phase]
            clientMaxAngularRadiansPerSecond = $metrics.clientMaxAngularRadiansPerSecond[$phase]
            serverMaxAngularRadiansPerSecond = $metrics.serverMaxAngularRadiansPerSecond[$phase]
        }
    })
    $analysisFile = Join-Path $session 'range.json'
    $record = [ordered]@{
        schemaVersion = 2; kind = 'NS_CurrentRangeComparison'; createdUtc = (Get-Date).ToUniversalTime().ToString('o')
        summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources
        runOptions = $runOptions
        warmupSeconds = 10; sampleSeconds = 15
        policy = 'Server current reaches all 999 buoys; 333 stream to the client and keep native physics; selected phases add client current to the near 111 only; 666 remain server-side outside streaming range'
        metrics = $metrics; quality = $quality; comparison = $comparison; rows = $rows
    }
    [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
    $rows | Export-Csv -LiteralPath (Join-Path $session 'range.csv') -NoTypeInformation -Encoding UTF8
    $baseline = [ordered]@{
        schemaVersion = 1; kind = 'NS_CurrentPerformanceBaseline'; createdUtc = $record.createdUtc
        summaryFile = $summaryFile; identity = $identity; scriptSources = $scriptSources
        sourceSweep = $analysisFile; sourcePhases = @(0,1,4,5); warmupSeconds = 10; sampleSeconds = 15
        policy = 'Server current only; all 333 streamed client bodies retain native physics'
        metrics = (Select-PhaseMetrics $metrics @(0,1,4,5)); quality = $quality
    }
    $baselineName = 'baseline-candidate.json'
    if ($quality.stable) { $baselineName = 'baseline.json' }
    $savedBaseline = Join-Path $session $baselineName
    [IO.File]::WriteAllText($savedBaseline, ($baseline | ConvertTo-Json -Depth 8), $utf8)
    $analysisLines += "measurement_file: $analysisFile"
    $analysisLines += "measurement_stable: $($quality.stable); off_drift_pct: $($quality.clientOffDriftPct); server_current_drift_pct: $($quality.clientServerCurrentDriftPct); local_current_drift_pct: $($quality.clientLocalCurrentDriftPct)"
    $analysisLines += "baseline_file: $savedBaseline"
    $analysisLines += "compare client_current_radius_m=$LayoutRadius server_current_only_fps=$([math]::Round($comparison.serverCurrentOnlyMedianFps,2)) server_and_client_current_fps=$([math]::Round($comparison.serverAndClientCurrentMedianFps,2)) frame_change_pct=$([math]::Round($comparison.clientCurrentFrameTimeChangePct,2))"
    if (!$quality.stable) { $outcome = 'FAILED: current controls or repeated samples drifted more than 10 percent; comparison is inconclusive' }
}
