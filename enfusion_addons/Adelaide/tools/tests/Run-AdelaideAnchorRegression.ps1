[CmdletBinding()]
param(
    [string]$SessionDirectory,
    [int]$TimeoutSeconds,
    [string]$ServerDirectory,
    [string]$LauncherPath,
    [string]$ClientExecutable,
    [int]$ClientMaxFps,
    [int]$ServerPort,
    [string]$WorkshopDirectory
)

$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../TestContent'))
$pm = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../../PhysicsMoorings'))
$case = @{
    Name = 'Boat'
    Project = Join-Path $project 'CatalinaBoatMixerAdelaideTestContent.gproj'
    World = '$CatalinaBoatMixerAdelaideTestContent:Worlds/Testing/CBM_HMASAdelaide_Anchored/CBM_HMASAdelaide_Anchored.ent'
    Addons = 'C915EA898B90F2E3,ADE1A1DE00000002,ADE1A1DE00000001,B2FC35E0102E446D,DFEBE2D19F584025,69156B5B321244C9,5A78300A9F2D7A65'
    # Load the probe with the anchor classes it overrides.
    Target = Join-Path $pm 'addon'
    Source = Join-Path $PSScriptRoot 'PM_BoatReviewProbe.c.fixture'
    LogMarkers = 'PM_REVIEW_BOAT'
    ServerPass = 'PM_REVIEW_BOAT DONE failures=0'
    ClientPass = 'PM_REVIEW_BOAT CLIENT_COMPLETE result=PASS seenMask=15 bowPortDeployment=1 deletedMask=10 deleteFailed=0 serverDone=1 serverFailures=0'
}

& (Join-Path $pm 'tools/tests/Invoke-MooringRegression.ps1') -Case $case @PSBoundParameters
