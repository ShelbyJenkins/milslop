$script:nsSeaBands = $null

function Read-NSCalibration {
    $json = & python (Join-Path $PSScriptRoot 'sea_state_tuning.py') @args
    if ($LASTEXITCODE) { throw 'Sea-state calibration failed.' }
    return ($json | ConvertFrom-Json)
}

function Get-NSSeaTemplates {
    param([Parameter(Mandatory = $true)][string]$Path)
    Read-NSCalibration templates $Path
}

function Get-NSSeaBand {
    param([ValidateRange(0,9)][int]$Code)
    if (!$script:nsSeaBands) {
        $script:nsSeaBands = @(Read-NSCalibration bands)
        $script:nsSeaBands[9].Upper = [double]::PositiveInfinity
    }
    return $script:nsSeaBands[$Code]
}

function Get-NSSeaHeightResult {
    param([int]$Code, [double]$Height)
    $band = Get-NSSeaBand $Code
    # WMO assigns an exact shared boundary to the lower code.
    if ($Code -gt 0 -and $Height -le $band.Lower) { return 'BELOW' }
    if ($Height -gt $band.Upper) { return 'ABOVE' }
    return 'IN BAND'
}

function Get-NSMeasuredSeaState {
    param([double]$Height)
    if ([double]::IsNaN($Height) -or [double]::IsInfinity($Height) -or $Height -lt 0) { throw 'Invalid measured wave height.' }
    foreach ($code in 0..9) { if ($Height -le (Get-NSSeaBand $code).Upper) { return $code } }
}

function Get-NSWaveVariance {
    param([object[]]$Samples)
    if ($Samples.Count -lt 2) { throw 'At least two water-height samples are required.' }
    $mean = 0.0; $m2 = 0.0; $count = 0
    foreach ($sample in $Samples) {
        $count++
        $delta = $sample.Height - $mean
        $mean += $delta / $count
        $m2 += $delta * ($sample.Height - $mean)
    }
    [pscustomobject]@{ Mean = $mean; Hs = 4 * [Math]::Sqrt([Math]::Max(0.0, $m2 / $count)) }
}

function Measure-NSWaveSeries {
    param([string]$Path, [int]$RequestedState)
    Read-NSCalibration waves $Path $RequestedState
}
