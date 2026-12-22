$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$case = @{
    Name = 'BoostRegression'
    Project = Join-Path $project 'LiftBoostRaceTestContent.gproj'
    Target = $project
    World = '$LiftBoostRaceTestContent:Worlds/Testing/LBR_BoostRegression/LBR_BoostRegression.ent'
    LogMarkers = 'LBR_BOOST_REGRESSION'
    ClientPass = 'LBR_BOOST_REGRESSION result=PASS'
}
& (Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests/Invoke-MooringRegression.ps1') -Case $case -ServerHost linux-test
