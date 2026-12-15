$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$case = @{
    Name = 'SiroccoSync'
    Project = Join-Path $project 'LiftBoostRaceTestContent.gproj'
    Target = $project
    World = '$LiftBoostRaceTestContent:Worlds/Testing/LBR_SiroccoSync/LBR_SiroccoSync.ent'
    Source = Join-Path $PSScriptRoot 'LBR_SiroccoSync.c.fixture'
    LogMarkers = 'LBR_SYNC'
    ServerPass = 'LBR_SYNC result=PASS client=0'
    ClientPass = 'LBR_SYNC result=PASS client=1'
}
& (Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests/Invoke-MooringRegression.ps1') -Case $case
