[CmdletBinding()]
param(
    [ValidateSet('BB', 'Sea', 'Swing', 'BenchmarkOn', 'BenchmarkOff')][string]$Suite = 'BB',
    [string]$SessionDirectory,
    [int]$TimeoutSeconds,
    [string]$ServerDirectory,
    [string]$LauncherPath,
    [string]$ClientExecutable,
    [int]$ClientMaxFps,
    [int]$ServerPort,
    [string]$WorkshopDirectory
)

$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../addon'))
$pmTests = Join-Path $PSScriptRoot '../../../PhysicsMoorings/tools/tests'
$seaAddons = '2F9D7B2082E0CD14,DFEBE2D19F584025,69156B5B321244C9,B2FC35E0102E446D'
$case = switch ($Suite) {
    'BB' {
        @{
            ExtraDependency = '4EB83A64B83E0A74'
            Source = Join-Path $PSScriptRoot 'Review'
            TimeoutSeconds = 900
            LogMarkers = 'BB_REVIEW'
            ServerPass = 'BB_REVIEW event=ground-motion client=0 result=PASS[\s\S]*BB_REVIEW event=complete passed=\d+ failed=0'
            ClientPass = 'BB_REVIEW event=ground-motion client=1 result=PASS[\s\S]*BB_REVIEW event=screenshot phase=2[^\r\n]*client=1 success=1'
        }
    }
    'Sea' {
        @{
            Addons = $seaAddons
            ExtraDependency = 'B2FC35E0102E446D'
            Source = Join-Path $PSScriptRoot 'Sea'
            Fixtures = Join-Path $PSScriptRoot 'Fixtures/Sea'
            TimeoutSeconds = 1200
            LogMarkers = 'BB_TRIAL|BB_TRIAL_CLIENT|BB_SINGLE'
            ServerPass = 'BB_TRIAL event=complete result=PASS[^\r\n]*flood=PASS rebake=PASS[^\r\n]*singleLine=1'
            ClientPass = 'BB_TRIAL_CLIENT event=complete result=PASS[^\r\n]*materialsApplied=1[^\r\n]*rendered=1 screenshot=1'
            Required = 'BB_SINGLE result=PASS'
            DeferServerFailure = 'BB_TRIAL event=complete result=FAIL*'
            ClientCompletion = 'BB_TRIAL_CLIENT event=complete'
        }
    }
    'Swing' {
        @{
            Addons = $seaAddons
            ExtraDependency = 'B2FC35E0102E446D'
            Source = Join-Path $PSScriptRoot 'Swing'
            Fixtures = Join-Path $PSScriptRoot 'Fixtures/Swing'
            LogMarkers = 'BB_SWING'
            ServerPass = 'BB_SWING result=PASS'
        }
    }
    { $_ -in 'BenchmarkOn', 'BenchmarkOff' } {
        @{
            World = ('$BaiaeBridge:ReviewTests/' + $Suite + '.ent')
            Addons = '2F9D7B2082E0CD14,DFEBE2D19F584025,69156B5B321244C9'
            Source = @("$pmTests/Benchmark", "$pmTests/Common", "$PSScriptRoot/Benchmark")
            Fixtures = Join-Path $PSScriptRoot 'Fixtures/Benchmark'
            ClientMaxFps = 240
            UncappedVideoProfile = $true
            LogMarkers = 'PM_BENCH'
            ServerPass = 'PM_BENCH t=210[^\r\n]*role=server'
            ClientPass = 'PM_BENCH t=210[^\r\n]*role=client'
        }
    }
}
$case.Name = $Suite
$case.Project = Join-Path $project 'BaiaeBridge.gproj'
$case.Target = $project
if (!$case.World) { $case.World = '$BaiaeBridge:Worlds/Testing/BB_MooringDemo/BB_MooringDemo.ent' }

[void]$PSBoundParameters.Remove('Suite')
& (Join-Path $pmTests 'Invoke-MooringRegression.ps1') -Case $case @PSBoundParameters
