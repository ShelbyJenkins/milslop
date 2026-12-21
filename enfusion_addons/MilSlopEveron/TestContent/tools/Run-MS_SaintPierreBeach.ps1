# Runs MS_SaintPierreBeach once per landing on a local dedicated server and prints what physics costs at each.
[CmdletBinding()]
param(
    [int]$Port = 22139,
    [string]$SessionDirectory,
    [string]$ServerDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
if (!$ServerDirectory) { $ServerDirectory = (Get-ReforgerInstallation server).install_dir }
$repository = Get-EnfusionWorkspaceRoot
$project = Join-Path $PSScriptRoot '../MilSlopTestContent.gproj'
$workshop = Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'
$roots = (Get-RepositoryAddonSearchRoots $repository) -join ','
$graph = Get-EnfusionProjectGraph $project (($roots -split ',') + @($workshop))
$world = '$MilSlopTestContent:Worlds/Testing/MS_SaintPierreBeach/MS_SaintPierreBeach.ent'
$layer = Join-Path $PSScriptRoot '../Worlds/Testing/MS_SaintPierreBeach/MS_SaintPierreBeach_Layers/default.layer'
$names = @([regex]::Matches((Get-Content -LiteralPath $layer -Raw), 'MS_SaintPierreLanding "[^"]+" \{\s*m_sName "([^"]*)"') | ForEach-Object { $_.Groups[1].Value })
if (!$names.Count) { throw "No landings in $layer." }
if (!$SessionDirectory) { $SessionDirectory = Join-Path ([IO.Path]::GetTempPath()) ('ms-saint-pierre-beach-' + [Guid]::NewGuid().ToString('N')) }
$session = [IO.Path]::GetFullPath($SessionDirectory)
$report = 'MS_BEACH landing=\d+ state=(\w+) since_placed_s=([\d.]+) physics_ms_step=([\d.]+) .*drift_m=([\d.]+)'
. (Join-Path $PSScriptRoot '../../../MilSlopCore/tools/MS-TestEngine.ps1')
$rows = for ($landing = 1; $landing -le $names.Count; $landing++) {
    $serverProfile = Join-Path $session "landing$landing"
    New-Item -ItemType Directory -Force -Path $serverProfile | Out-Null
    $arguments = @('-gproj', (Quote-Argument $project), '-addons', ($graph.LoadedGuids -join ','),
        '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-maxFPS', '120', '-logsDir', 'beach', '-noSound',
        '-addonsDir', (Quote-Argument "$ServerDirectory/addons,$roots,$workshop"),
        '-server', $world, '-addr', "127.0.0.1:$Port", '-profile', (Quote-Argument $serverProfile), '-msBeachLanding', "$landing")
    $server = $null
    $samples = @()
    try {
        $server = Start-MSTestEngine (Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe') $serverProfile $arguments Hidden
        # The unfocused server otherwise lands on the efficiency cores and its timings wander.
        try { $server.ProcessorAffinity = [IntPtr]0xFFF } catch { Write-Warning "Could not pin the server: $($_.Exception.Message)" }
        $deadline = (Get-Date).AddSeconds(240)
        do {
            Start-Sleep -Seconds 2
            $server.Refresh()
            if ($server.HasExited) { throw "The server exited at landing $landing; see $serverProfile." }
            if ((Get-Date) -gt $deadline) { throw "Landing $landing did not finish; see $serverProfile." }
            $log = Get-ChildItem -LiteralPath $serverProfile -Recurse -Filter console.log | Select-Object -First 1
            if (!$log) { continue }
            $failed = Select-String -LiteralPath $log.FullName -Pattern 'MS_BEACH event=failed.*|Can''t compile.*' | Select-Object -First 1
            if ($failed) { throw "Landing ${landing}: $($failed.Matches[0].Value)" }
            $samples = @(Select-String -LiteralPath $log.FullName -Pattern $report | ForEach-Object {
                $groups = $_.Matches[0].Groups
                [pscustomobject]@{ State = $groups[1].Value; Since = [double]$groups[2].Value; Cost = [double]$groups[3].Value; Drift = $groups[4].Value }
            })
            # Ten seconds held, or 75 seconds without a hold, is enough to read both costs.
            $held = @($samples | Where-Object State -eq 'held').Count
        } while ($held -lt 5 -and (!$samples.Count -or $samples[-1].Since -lt 75))
    }
    finally {
        Stop-OwnedProcess $server $session
        Remove-MSTestEngines
    }
    $previous = 0.0
    $spans = foreach ($sample in $samples) {
        [pscustomobject]@{ State = $sample.State; Seconds = $sample.Since - $previous; Cost = $sample.Cost }
        $previous = $sample.Since
    }
    $awake = @($spans | Where-Object State -eq 'awake')
    $rest = @($spans | Where-Object State -eq 'held')
    $heldAfter = 'not held'
    if ($rest.Count) { $heldAfter = '{0:n0} s' -f @($samples | Where-Object State -eq 'awake')[-1].Since }
    $heldCost = ''
    if ($rest.Count) { $heldCost = '{0:n1}' -f (($rest | ForEach-Object { $_.Cost * $_.Seconds } | Measure-Object -Sum).Sum / ($rest | Measure-Object Seconds -Sum).Sum) }
    [pscustomobject]@{
        Landing = "$landing $($names[$landing - 1])"
        'Awake ms/step' = '{0:n1}' -f (($awake | ForEach-Object { $_.Cost * $_.Seconds } | Measure-Object -Sum).Sum / ($awake | Measure-Object Seconds -Sum).Sum)
        'Worst 2 s' = '{0:n1}' -f ($awake | Measure-Object Cost -Maximum).Maximum
        'Held ms/step' = $heldCost
        'Held after' = $heldAfter
        'Moved m' = $samples[-1].Drift
    }
}
$rows | Format-Table -AutoSize
Write-Output "Logs: $session"
