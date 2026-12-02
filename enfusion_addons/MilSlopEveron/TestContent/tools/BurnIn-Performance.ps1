function Get-BurnInEngineTimeMs([string]$Line) {
    if ($Line -match '\b(\d{2}:\d{2}:\d{2}\.\d{3})\s') {
        return [int][TimeSpan]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture).TotalMilliseconds
    }
    return -1
}

function Write-BurnInPerformanceReport([string]$Session, $ServerLog, $ClientLogs) {
    $report = $null
    try {
        $report = [IO.StreamWriter]::new((Join-Path $Session 'slowdowns.log'), $false, [Text.UTF8Encoding]::new($false))
        $sources = [ordered]@{ server = $ServerLog }
        if (!$ServerLog -and (Test-Path -LiteralPath (Join-Path $Session 'server-feed.log'))) {
            $sources.server = Get-Item -LiteralPath (Join-Path $Session 'server-feed.log')
        }
        foreach ($log in ($ClientLogs | Sort-Object CreationTime)) { $sources["client/$($log.Directory.Name)"] = $log }
        if (!$ClientLogs) { $sources.client = $null }
        $matchups = @{}
        $coverage = foreach ($source in $sources.GetEnumerator()) {
            $report.WriteLine("[$($source.Key)]")
            $windows = 0
            $slow = 0
            $hitches = 0
            $worstLiveMs = 0
            $worstLive = ''
            $timings = [Collections.Generic.List[object]]::new()
            $closedWindow = $null
            if ($source.Value) {
                foreach ($line in [IO.File]::ReadLines($source.Value.FullName)) {
                    if ($line -notmatch 'MS_BURNIN_PERF |MS_HOST event=phase |VDEP_SPAWN event=slow_candidate_build |RV_CURTAIN_SMOKE event=wall_layout_resolved ') { continue }
                    if ($line -match 'MS_HOST event=phase .*?sequence=(\d+) .*?entry=(\S+)') {
                        $matchups[$Matches[1]] = $Matches[2]
                    } elseif ($line -match '(VDEP_SPAWN event=slow_candidate_build|RV_CURTAIN_SMOKE event=wall_layout_resolved) .*?(?:actualMs|resolveMs)=([\d.]+)') {
                        $duration = [double]$Matches[2]
                        $operation = if ($Matches[1].StartsWith('VDEP')) { 'spawn_candidate_build' } else { 'smoke_layout' }
                        $end = Get-BurnInEngineTimeMs $line
                        if ($duration -gt 0 -and $end -ge 0) {
                            $timings.Add([pscustomobject]@{ Name = $operation; End = $end; Duration = $duration })
                        }
                    } elseif ($line -match 'MS_BURNIN_PERF event=(\w+) seq=(\d+) .*?phase=(\w+) .*?sample=(mean|peak) .*?lead=(\w+) frame_ms=([\d.]+)') {
                        $kind, $sequence, $phase, $sample, $lead, $frameMs = $Matches[1], $Matches[2], $Matches[3], $Matches[4], $Matches[5], [double]$Matches[6]
                        if ($sample -eq 'mean') {
                            $windows++
                            if ($kind -eq 'slow') { $slow++ }
                            if ($kind -eq 'hitch') { $hitches++ }
                            $closedWindow = $timings
                            $timings = [Collections.Generic.List[object]]::new()
                        } elseif ($closedWindow -and $line -match '\bago_ms=(\d+)') {
                            $ago = [int]$Matches[1]
                            $end = Get-BurnInEngineTimeMs $line
                            $largest = 0
                            foreach ($timing in $closedWindow) {
                                # Ages run backwards from this peer's engine timestamp, including across midnight.
                                $age = ($end - $timing.End + 86400000) % 86400000
                                $overlap = [Math]::Min($ago + $frameMs, $age + $timing.Duration) - [Math]::Max($ago, $age)
                                if ($end -ge 0 -and $overlap -gt $largest -and $overlap -ge 0.5 * $frameMs) {
                                    $largest = $overlap
                                    $lead = $timing.Name
                                }
                            }
                            if ($largest) { $line += " timed_op=$lead overlap_ms=$largest" }
                        }
                        $match = $matchups[$sequence]
                        if ($match) { $line += " match=$match" } else { $match = "sequence $sequence" }
                        if ($phase -eq 'MS_MATCH_PHASE_LIVE' -and $sample -eq 'peak' -and $frameMs -gt $worstLiveMs) {
                            $worstLiveMs = $frameMs
                            $worstLive = ", worst flagged live frame $frameMs ms in $match ($lead)"
                        }
                    }
                    $report.WriteLine($line)
                }
            }
            if ($windows) { "$($source.Key) $slow slow, $hitches hitch-only in $windows windows$worstLive" }
            else { "$($source.Key) no timing windows recorded" }
        }
        $report.Flush()
        "Slowdown diagnostics in slowdowns.log ($($coverage -join ', '))"
    } catch {
        "Slowdown report incomplete ($($_.Exception.Message)). Frame timings are in the peer logs."
    } finally {
        if ($report) { $report.Dispose() }
    }
}
