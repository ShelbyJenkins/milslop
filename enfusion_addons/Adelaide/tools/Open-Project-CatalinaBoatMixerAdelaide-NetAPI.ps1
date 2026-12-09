param(
    [ValidateRange(1, 65535)][int]$Port = 5775,
    [switch]$Hidden
)
& (Join-Path $PSScriptRoot '../../tools/Open-EnfusionWorld.ps1') `
    -ProjectPath (Join-Path $PSScriptRoot '../addon/CatalinaBoatMixerAdelaide.gproj') -NetAPIPort $Port -Hidden:$Hidden -PassThru
