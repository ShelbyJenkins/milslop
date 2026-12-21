$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$game = Get-ReforgerInstallation game
$repository = Get-EnfusionWorkspaceRoot
$profile = Join-Path $env:TEMP ('al-arena-geometry-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $profile | Out-Null
$roots = @(Get-RepositoryAddonSearchRoots $repository) + @($game.addons_dir, (Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'))
$arguments = '-gproj "' + [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\MilSlopTestContent.gproj')) + '" -addonsDir "' + ($roots -join ',') + '" -profile "' + $profile + '" -noBackend -noThrow -disableCrashReporter -maxFPS 60 -world "$MilSlopTestContent:Worlds/Testing/AL_ArenaGeometryValidation/AL_ArenaGeometryValidation.ent" -forceUpdate -noFocus'
. (Join-Path $PSScriptRoot '../../../MilSlopCore/tools/MS-TestEngine.ps1')
$process = $null
try {
    $process = Start-MSTestEngine $game.path $profile $arguments Normal
    Write-Output "PROFILE=$profile PID=$($process.Id)"
    $limit = (Get-Date).AddSeconds(180)
    do {
        Start-Sleep -Seconds 2
        $process.Refresh()
        $log = Get-ChildItem -LiteralPath $profile -Recurse -Filter console.log | Select-Object -First 1
        $content = ''
        if ($log) { $content = Get-Content -LiteralPath $log.FullName -Raw }
        if ($content -match 'AL_ARENA_GEOMETRY event=(complete|failed)') { break }
    } while (-not $process.HasExited -and (Get-Date) -lt $limit)
    if ($log) {
        Select-String -LiteralPath $log.FullName -Pattern 'AL_ARENA_GEOMETRY|SCRIPT.*\(E\)' | ForEach-Object { $_.Line }
    }
    if ($content -notmatch 'AL_ARENA_GEOMETRY event=complete result=pass') { throw 'Native observation did not complete successfully.' }
} finally {
    Stop-OwnedProcess $process $profile
    Remove-MSTestEngines
}
