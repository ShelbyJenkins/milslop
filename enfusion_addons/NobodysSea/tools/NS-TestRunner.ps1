$nsAddon = Join-Path (Split-Path -Parent $PSScriptRoot) 'addon'
$nsTestContent = Join-Path (Split-Path -Parent $PSScriptRoot) 'TestContent'
$nsDefaultSettings = Join-Path $nsAddon 'Configs/Testing/NS_TestSettings.conf'

function Get-NSTestSuites {
    $source = [IO.File]::ReadAllText((Join-Path $nsTestContent 'Scripts/Game/Testing/NS_TestSuites.c'))
    $body = [regex]::Match($source, '(?s)enum NS_ETestSuite\s*\{([^}]+)\}').Groups[1].Value
    $suites = [ordered]@{}
    $index = 0
    foreach ($entry in $body -split ',') {
        $match = [regex]::Match($entry.Trim(), '^(\w+)(?:\s*=\s*(\d+))?$')
        if (!$match.Success) { continue }
        if ($match.Groups[2].Success) { $index = [int]$match.Groups[2].Value }
        $suites[$match.Groups[1].Value] = $index
        $index++
    }
    return $suites
}
function Read-NSSetting([string]$Text, [string]$Name, $Default) {
    $match = [regex]::Match($Text, '(?m)^\s*' + [regex]::Escape($Name) + '\s+("[^"]*"|[^\s{}]+)')
    if ($match.Success) { return $match.Groups[1].Value.Trim('"') }
    return $Default
}
function Set-NSSetting([string]$Text, [string]$Name, [string]$Value) {
    $pattern = '(?m)^\s*' + [regex]::Escape($Name) + '\s+(?:\{[^}]*\}|"[^"]*"|[^\r\n{}]+)'
    $line = " $Name $Value"
    if ([regex]::IsMatch($Text, $pattern)) {
        return [regex]::Replace($Text, $pattern, [Text.RegularExpressions.MatchEvaluator]{ param($match) $line })
    }
    $index = $Text.LastIndexOf('}')
    if ($index -lt 0) { throw 'Settings must be a valid NS_TestSettings config.' }
    return $Text.Insert($index, "$line`n")
}
function ConvertTo-NSConfigValue($Value) {
    if ($Value -is [bool] -or $Value -is [Management.Automation.SwitchParameter]) { return [int][bool]$Value }
    if ($Value -is [array]) { return '{ ' + ($Value -join ' ') + ' }' }
    if ($Value -is [string]) {
        if ($Value -match '["\r\n]') { throw 'Settings strings cannot contain quotes or line breaks.' }
        return '"' + $Value + '"'
    }
    return $Value.ToString([Globalization.CultureInfo]::InvariantCulture)
}
function New-NSTestSettings([string]$SettingsPath, [string]$Suite, [hashtable]$Overrides = @{}) {
    if (!$SettingsPath) { $SettingsPath = $nsDefaultSettings }
    $text = [IO.File]::ReadAllText([IO.Path]::GetFullPath($SettingsPath))
    if ($text -notmatch '^\s*NS_TestSettings\s*\{') { throw 'SettingsPath must contain NS_TestSettings.' }
    $suites = Get-NSTestSuites
    if (!$Suite) {
        $index = [int](Read-NSSetting $text 'm_eSuite' 0)
        $selected = @($suites.GetEnumerator() | Where-Object Value -EQ $index)
        if ($selected.Count -ne 1) { throw "Invalid suite number: $index" }
        $Suite = $selected[0].Key
    }
    if (!$suites.Contains($Suite)) { throw "Unknown suite '$Suite'. Choose: $($suites.Keys -join ', ')" }
    $index = $suites[$Suite]
    $text = Set-NSSetting $text 'm_iMode' '1'
    $text = Set-NSSetting $text 'm_eSuite' "$index"
    foreach ($name in $Overrides.Keys) { $text = Set-NSSetting $text $name (ConvertTo-NSConfigValue $Overrides[$name]) }
    return [pscustomobject]@{ Suite = $Suite; Text = $text }
}
function Write-NSProfileSettings([string]$Profile, [string]$Text) {
    $directory = Join-Path $Profile 'profile'
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    [IO.File]::WriteAllText((Join-Path $directory 'NS_TestSettings.conf'), $Text, [Text.UTF8Encoding]::new($false))
    $meta = [IO.File]::ReadAllText("$nsDefaultSettings.meta") -replace '\{[A-F0-9]{16}\}Configs/Testing/', '{E5BC06F2158E49B3}'
    [IO.File]::WriteAllText((Join-Path $directory 'NS_TestSettings.conf.meta'), $meta, [Text.UTF8Encoding]::new($false))
}
function Quote-NSArgument([string]$Value) {
    $escaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $escaped = [regex]::Replace($escaped, '(\\+)$', '$1$1')
    return '"' + $escaped + '"'
}
function Get-NSFreePort([int]$Port) {
    for ($attempt = 0; $attempt -lt 100 -and !$Port; $attempt++) {
        $candidate = Get-Random -Minimum 22100 -Maximum 23000
        if (!@(Get-NetUDPEndpoint -LocalPort $candidate -ErrorAction SilentlyContinue).Count) { $Port = $candidate }
    }
    if (!$Port -or @(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue).Count) { throw "No available UDP port: $Port" }
    return $Port
}
function Stop-NSOwnedProcess($Started, [string[]]$Marks, [double]$WaitSeconds = -1) {
    if (!$Started) { return }
    $Started.Refresh()
    if ($Started.HasExited) { return }
    $current = Get-Process -Id $Started.Id -ErrorAction SilentlyContinue
    if (!$current -or $current.ProcessName -ne $Started.ProcessName -or $current.StartTime -ne $Started.StartTime) {
        Write-Warning "PID $($Started.Id) no longer matches the process this runner started; leaving it alone."
        return
    }
    if ($Marks) {
        $info = Get-CimInstance Win32_Process -Filter "ProcessId = $($Started.Id)" -ErrorAction SilentlyContinue
        foreach ($mark in $Marks) {
            if ($info.CommandLine -and !$info.CommandLine.Contains($mark)) { throw "Owned process no longer has expected argument: $mark" }
        }
    }
    Stop-Process -Id $Started.Id -ErrorAction SilentlyContinue
    if ($WaitSeconds -ge 0 -and !$Started.WaitForExit([int]($WaitSeconds * 1000))) { throw 'Owned process did not exit within its cleanup reserve.' }
}
function Get-NSLogs([string]$Profile, [string]$Pattern = 'NS_|SCRIPT\s+\((E|F)\)|Can.t compile|Formula too complex|Virtual Machine Exception|Unable to initialize the game|Unable to start replication|ReplicationError|RplLayoutError|invalid prefab resource GUID|Out of memory|Assertion failed|ENGINE\s+\(F\)|Entities load') {
    $files = @(Get-ChildItem -LiteralPath $Profile -Recurse -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -in @('script.log', 'console.log', 'error.log') })
    if (!$files.Count) { return @() }
    return @(Select-String -LiteralPath $files.FullName -Pattern $Pattern -ErrorAction SilentlyContinue |
        ForEach-Object { $_.Line.Trim() } | Select-Object -Unique)
}
