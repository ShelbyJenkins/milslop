$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$case = @{
    Name = 'DrivenVehicleView'
    Project = Join-Path $project 'MotorPoolTestContent.gproj'
    Target = $project
    World = '$MotorPoolTestContent:Worlds/Testing/MP_DrivenVehicleView/MP_DrivenVehicleView.ent'
    Source = Join-Path $PSScriptRoot 'MP_DrivenVehicleView.c.fixture'
    LogMarkers = 'MP_DRIVEN_VIEW'
    ServerPass = 'MP_DRIVEN_VIEW result=PASS client=0'
    ClientPass = 'MP_DRIVEN_VIEW result=PASS client=1'
}
& (Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests/Invoke-MooringRegression.ps1') -Case $case
