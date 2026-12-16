# -disableCrashReporter alone can still start the uploader. Run only the
# engine and its runtime dependencies, with stock data supplied by -addonsDir.
. (Join-Path $PSScriptRoot '../../tools/Enfusion-Projects.ps1')
$msTestEngines = @{}

function New-MSTestEngine([string]$Executable, [string]$Profile) {
    $ErrorActionPreference = 'Stop'
    $image = Get-Item -LiteralPath $Executable -ErrorAction Stop
    if ($image.Name -notmatch '^ArmaReforger(Server|Steam)(Diag)?\.exe$') { throw "Unexpected test engine: $Executable" }
    $files = @($image.Name, 'steam_api64.dll', 'steam_appid.txt')
    if ($Matches[1] -eq 'Steam') { $files += 'amd_ags_x64.dll' }
    $directory = Join-Path $Profile ('engine-' + [guid]::NewGuid().ToString('N'))
    $directory = (New-Item -ItemType Directory -Path $directory -ErrorAction Stop).FullName
    $msTestEngines[$directory] = $files
    foreach ($file in $files) {
        [IO.File]::Copy((Join-Path $image.DirectoryName $file), (Join-Path $directory $file))
    }
    if (Test-Path -LiteralPath (Join-Path $directory 'CrashReporter.exe')) { throw 'Unexpected crash reporter in test runtime.' }
    $memory = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue
    [ordered]@{
        image = $image.Name
        version = $image.VersionInfo.FileVersion
        stagedUtc = [DateTime]::UtcNow.ToString('o')
        freePhysicalKB = $memory.FreePhysicalMemory
        freeVirtualKB = $memory.FreeVirtualMemory
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Profile 'engine.json') -Encoding UTF8
    return Join-Path $directory $image.Name
}

function Start-MSTestEngine([string]$Executable, [string]$Profile, [string[]]$ArgumentList, [string]$WindowStyle) {
    $ErrorActionPreference = 'Stop'
    $path = New-MSTestEngine $Executable $Profile
    Start-Process -FilePath $path -ArgumentList $ArgumentList -WorkingDirectory (Split-Path -Parent $path) -WindowStyle $WindowStyle -PassThru
}

function Remove-MSTestEngines {
    foreach ($directory in $msTestEngines.Keys) {
        # Never recursively delete a profile. Keep any logs or dumps written in the working directory.
        try {
            if ([IO.File]::GetAttributes($directory) -band [IO.FileAttributes]::ReparsePoint) { throw "Unexpected link: $directory" }
            $image = Join-Path $directory $msTestEngines[$directory][0]
            # An enclosing private checkout archives crash evidence; a standalone run leaves it in the profile.
            $save = Join-Path (Get-EnfusionWorkspaceRoot) 'tools/Save-ReforgerCrash.ps1'
            if ((Test-Path -LiteralPath $image) -and (Test-Path -LiteralPath $save -PathType Leaf)) {
                try { & $save -Image $image }
                catch { Write-Warning "Test crash capture failed: $_" }
            }
            foreach ($file in $msTestEngines[$directory]) { [IO.File]::Delete((Join-Path $directory $file)) }
            if (![IO.Directory]::GetFileSystemEntries($directory).Length) { [IO.Directory]::Delete($directory) }
        } catch { Write-Warning "Test runtime cleanup failed: $_" }
    }
    $msTestEngines.Clear()
}
