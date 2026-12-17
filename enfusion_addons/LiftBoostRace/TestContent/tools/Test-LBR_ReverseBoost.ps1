$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$case = @{
    Name = 'ReverseBoost'
    Project = Join-Path $project 'LiftBoostRaceTestContent.gproj'
    Target = $project
    World = '$LiftBoostRace:Worlds/Testing/LBR_OffroadTest/LBR_OffroadTest.ent'
    Source = Join-Path $PSScriptRoot 'LBR_ReverseBoost.c.fixture'
    LogMarkers = 'LBR_REVERSE'
    ServerPass = 'LBR_REVERSE result=PASS client=0'
    ClientPass = 'LBR_REVERSE result=PASS client=1'
}
& (Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests/Invoke-MooringRegression.ps1') -Case $case -ServerHost remote-test
