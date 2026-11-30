function Get-PopulationForPhase([int]$Phase) {
    if ($Mode -eq 'Streaming') { return 333 }
    if ($Mode -ne 'Population') { return $ClientPopulation }
    if ($Phase -lt 2 -or $Phase -ge 10) { return 0 }
    if ($Phase -lt 4 -or $Phase -ge 8) { return 111 }
    return 333
}
function Test-PopulationCurrent([int]$Phase) {
    if ($Mode -eq 'Streaming') { return $true }
    if ($Mode -eq 'Population') { return $Phase -in @(1,3,5,6,8,10) }
    return $Phase -eq 1 -or ($Mode -eq 'Baseline' -and $Phase -eq 2)
}
foreach ($role in @('server','client')) {
    $lines = $serverLines
    if ($role -eq 'client') { $lines = $clientLines }
    foreach ($field in @('expected','present','min_present','max_present','offset_m','touched','impulses','untracked','contacts')) {
        $metrics[$role + 'Population_' + $field] = @(Get-MetricSeries $lines 'population_state' $field $phaseCount)
    }
    foreach ($field in @('min_dx','mean_dx','nearest_m','furthest_m','observer_x','observer_z','max_tilt_deg','max_angular_rps')) {
        $metrics[$role + 'Population_' + $field] = @(for ($phase = 0; $phase -lt $phaseCount; $phase++) {
            Get-PhaseMetric $lines 'population_motion' $phase $field -AllowNegative
        })
    }
    for ($phase = 0; $phase -lt $phaseCount; $phase++) {
        $expected = 999
        if ($role -eq 'client') { $expected = Get-PopulationForPhase $phase }
        $actual = $metrics[$role + 'Population_present'][$phase]
        if ($Mode -ne 'Streaming' -or $role -eq 'server') {
            if ($actual -ne $expected -or $metrics[$role + 'Population_min_present'][$phase] -ne $expected -or $metrics[$role + 'Population_max_present'][$phase] -ne $expected) {
                throw "Phase $phase $role did not retain the required population $expected."
            }
        } elseif ($actual -gt 333) { throw "Streaming phase $phase loaded remote groups." }
        if ($metrics[$role + 'Population_contacts'][$phase] -ne 0 -or
            $metrics[$role + 'Population_max_tilt_deg'][$phase] -gt 20 -or
            $metrics[$role + 'Population_max_angular_rps'][$phase] -gt 1) {
            throw "Phase $phase $role failed physical stability gates."
        }
        if ($Mode -ne 'Streaming' -and $metrics[$role + 'Population_untracked'][$phase]) { throw "Untracked $role bodies in phase $phase." }
        $touched = 0
        if ($role -eq 'server' -and (Test-PopulationCurrent $phase)) { $touched = 999 }
        if ($metrics[$role + 'Population_touched'][$phase] -ne $touched) { throw "Phase $phase $role current did not reach exactly $touched bodies." }
        if (!$touched -and $metrics[$role + 'Population_impulses'][$phase]) { throw "Unexpected $role impulses in phase $phase." }
    }
}
$analysisLines += 'fixture_validated: 999 server authorities; requested client population through native streaming; native collision-only client bodies; zero client current callbacks and impulses'
$metrics.clientFrameP95Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p95' $phaseCount)
$metrics.clientFrameP99Ms = @(Get-MetricSeries $clientLines 'client_timing' 'frame_p99' $phaseCount)
$rows = @(for ($phase = 0; $phase -lt $phaseCount; $phase++) {
    [pscustomobject][ordered]@{
        phase = $phase; population = Get-PopulationForPhase $phase; current = Test-PopulationCurrent $phase
        offsetMetres = $metrics.clientPopulation_offset_m[$phase]
        clientPresent = $metrics.clientPopulation_present[$phase]
        minimumClientPresent = $metrics.clientPopulation_min_present[$phase]
        maximumClientPresent = $metrics.clientPopulation_max_present[$phase]
        clientFrameMs = $clientFrame[$phase]; clientFps = 1000 / $clientFrame[$phase]
        clientFrameP95Ms = $metrics.clientFrameP95Ms[$phase]; clientFrameP99Ms = $metrics.clientFrameP99Ms[$phase]
        clientSimulationMs = $clientSimulation[$phase]; clientRenderMs = $clientRender[$phase]
        serverSimulationMs = $serverSimulation[$phase]
        clientMinTravel = $metrics.clientPopulation_min_dx[$phase]
        serverMinTravel = $metrics.serverPopulation_min_dx[$phase]
        nearestClientMetres = $metrics.clientPopulation_nearest_m[$phase]
        furthestClientMetres = $metrics.clientPopulation_furthest_m[$phase]
        observerX = $metrics.clientPopulation_observer_x[$phase]; observerZ = $metrics.clientPopulation_observer_z[$phase]
    }
})
if ($Mode -eq 'Population' -or $Mode -eq 'Baseline') {
    $plans = @(@{count=0; indices=@(0,1,10,11)}, @{count=111; indices=@(2,3,8,9)}, @{count=333; indices=@(4,5,6,7)})
    if ($Mode -eq 'Baseline') { $plans = @(@{count=$ClientPopulation; indices=@(0,1,2,3)}) }
    $quality = [ordered]@{stable=$true; fixtureValidated=$true; scriptBypassValidated=$true; maxDriftPct=10}
    $conditions = @()
    foreach ($plan in $plans) {
        $indices = $plan.indices
        $modeQuality = [ordered]@{
            stable=$true; fixtureValidated=$true; scriptBypassValidated=$true; maxDriftPct=10
            clientOffDriftPct=[math]::Abs((Get-PercentChange $clientFrame[$indices[0]] $clientFrame[$indices[3]]))
            clientOnDriftPct=[math]::Abs((Get-PercentChange $clientFrame[$indices[1]] $clientFrame[$indices[2]]))
            serverOffDriftPct=[math]::Abs((Get-PercentChange $serverSimulation[$indices[0]] $serverSimulation[$indices[3]]))
            serverOnDriftPct=[math]::Abs((Get-PercentChange $serverSimulation[$indices[1]] $serverSimulation[$indices[2]]))
        }
        Set-DriftStability $modeQuality
        if (!$modeQuality.stable) { $quality.stable=$false }
        $off = ($clientFrame[$indices[0]] + $clientFrame[$indices[3]]) / 2
        $on = ($clientFrame[$indices[1]] + $clientFrame[$indices[2]]) / 2
        $conditions += [pscustomobject][ordered]@{
            clientBodies=$plan.count; offFrameMs=$off; onFrameMs=$on; offFps=1000/$off; onFps=1000/$on
            currentCostMs=$on-$off; currentCostPct=Get-PercentChange $off $on
            serverOffSimulationMs=($serverSimulation[$indices[0]]+$serverSimulation[$indices[3]])/2
            serverOnSimulationMs=($serverSimulation[$indices[1]]+$serverSimulation[$indices[2]])/2
            quality=$modeQuality
        }
        $baselineIdentity=[ordered]@{}
        foreach ($key in $identity.Keys) { $baselineIdentity[$key]=$identity[$key] }
        $baselineIdentity.clientPopulation=$plan.count
        $baseline=[ordered]@{
            schemaVersion=1; kind='NS_CurrentPerformanceBaseline'; createdUtc=(Get-Date).ToUniversalTime().ToString('o')
            summaryFile=$summaryFile; identity=$baselineIdentity; scriptSources=$scriptSources
            sourcePhases=$indices; warmupSeconds=10; sampleSeconds=15
            metrics=(Select-PhaseMetrics $metrics $indices); quality=$modeQuality
        }
        $suffix=''
        if (!$modeQuality.stable) { $suffix='-candidate' }
        $savedBaseline=Join-Path $session ("baseline-population-$($plan.count)$suffix.json")
        [IO.File]::WriteAllText($savedBaseline, ($baseline | ConvertTo-Json -Depth 8), $utf8)
        $analysisLines += "baseline_file: $savedBaseline"
        Write-TuneCommand "population-$($plan.count)" (Get-ModeSettings 'Tune' $SphereClientPhysics $plan.count) $savedBaseline 360
    }
    $analysisFile=Join-Path $session 'population.json'
    $record=[ordered]@{
        schemaVersion=1; kind='NS_CurrentPopulationComparison'; createdUtc=(Get-Date).ToUniversalTime().ToString('o')
        summaryFile=$summaryFile; identity=$identity; scriptSources=$scriptSources; runOptions=$runOptions
        metrics=$metrics; quality=$quality; conditions=$conditions; rows=$rows
    }
    [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 9), $utf8)
    $rows | Export-Csv -LiteralPath (Join-Path $session 'population.csv') -NoTypeInformation -Encoding UTF8
    $analysisLines += "measurement_file: $analysisFile"
    $analysisLines += "measurement_stable: $($quality.stable)"
    foreach ($condition in $conditions) {
        $analysisLines += "compare population=$($condition.clientBodies) off_fps=$([math]::Round($condition.offFps,2)) on_fps=$([math]::Round($condition.onFps,2)) current_cost_ms=$([math]::Round($condition.currentCostMs,4)) stable=$($condition.quality.stable)"
    }
    if (!$quality.stable) { $outcome='FAILED: population controls drifted more than 10 percent; unstable conditions remain inconclusive' }
} elseif ($Mode -eq 'Streaming') {
    $half=[int]($StreamingStartMetres/$StreamingStepMetres)
    if ($rows[0].clientPresent -ne 0 -or $rows[-1].clientPresent -ne 0) { throw 'The streaming route did not start and end with all buoys absent.' }
    if (($rows | Measure-Object clientPresent -Maximum).Maximum -ne 333) { throw 'The streaming route never loaded all 333 local buoys.' }
    $analysisFile=Join-Path $session 'streaming.json'
    $record=[ordered]@{
        schemaVersion=1; kind='NS_CurrentStreamingRoute'; createdUtc=(Get-Date).ToUniversalTime().ToString('o')
        summaryFile=$summaryFile; identity=$identity; scriptSources=$scriptSources; runOptions=$runOptions
        policy='100 percent server current; client and camera move south-to-centre and back; per-phase offsets are relative to the initial group centre; CSV distances use each moving body'
        stepMetres=$StreamingStepMetres; turnPhase=$half; warmupSeconds=3; sampleSeconds=2
        metrics=$metrics; rows=$rows
    }
    [IO.File]::WriteAllText($analysisFile, ($record | ConvertTo-Json -Depth 8), $utf8)
    $rows | Export-Csv -LiteralPath (Join-Path $session 'streaming.csv') -NoTypeInformation -Encoding UTF8
    $analysisLines += "measurement_file: $analysisFile"
    $analysisLines += 'measurement_note: route timings describe streaming transitions; population controls provide the paired FPS comparison'
}
