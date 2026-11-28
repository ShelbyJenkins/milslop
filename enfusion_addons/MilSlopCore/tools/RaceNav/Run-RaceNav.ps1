<#
.SYNOPSIS
Runs one race on a dedicated server with RaceNavProbe.c, on a hidden desktop, and prints the run folder.
.DESCRIPTION
Works on a copy of the world: enables only the selected matchup, sets its bot count, and ticks Test Start on one AI
navigation marker. The race ends when a car is stuck, every racer finishes, or the race ends. Read the run with
racenav.py summary. The procedure is in docs/Modes/Race/README.md.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Matchup,
    [string]$World = 'milslop/enfusion_addons/MilSlopEveron/Worlds/MS_Everon.ent',
    # Marker name, or its number for a <track>_AI## marker.
    [string]$TestStart,
    [int]$Bots = 1,
    # Also log the obstacles along the course at the start, for racenav.py map and objects.
    [switch]$Grid,
    [string]$Name = 'race',
    [string]$Out = (Join-Path $env:TEMP 'MS_RaceNav'),
    [int]$CapSeconds = 1100,
    [string]$ServerDirectory = 'D:/SteamLibrary/steamapps/common/Arma Reforger Server',
    [int]$Port = 22191,
    # Set by the script itself when it relaunches on the hidden desktop.
    [string]$RunDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$repo = Get-EnfusionWorkspaceRoot

# Runs a command line on a hidden desktop and returns its exit code. The Win32 calls are declared with
# Reflection.Emit, so no compiler process opens on the user's desktop. CREATE_NO_WINDOW keeps consoles off it
# too: Windows Terminal, the default console host, opens every new console window on the user's desktop.
function Invoke-OnHiddenDesktop([string]$CommandLine, [int]$TimeoutSeconds) {
    $marshal = [Runtime.InteropServices.Marshal]
    $type = [AppDomain]::CurrentDomain.DefineDynamicAssembly((New-Object Reflection.AssemblyName 'RaceNavDesktop'), 'Run').DefineDynamicModule('RaceNavDesktop').DefineType('RaceNavDesktop', 'Public, Class')
    foreach ($f in @(
        @('user32.dll', 'CreateDesktopW', [IntPtr], @([IntPtr], [IntPtr], [IntPtr], [int], [uint32], [IntPtr])),
        @('kernel32.dll', 'CreateProcessW', [bool], @([IntPtr], [IntPtr], [IntPtr], [IntPtr], [bool], [uint32], [IntPtr], [IntPtr], [IntPtr], [IntPtr])),
        @('kernel32.dll', 'WaitForSingleObject', [uint32], @([IntPtr], [uint32])),
        @('kernel32.dll', 'GetExitCodeProcess', [bool], @([IntPtr], [IntPtr])))) {
        $type.DefinePInvokeMethod($f[1], $f[0], 'Public, Static, PinvokeImpl', 'Standard', $f[2], [Type[]]$f[3], 'Winapi', 'Unicode').SetImplementationFlags('PreserveSig')
    }
    $native = $type.CreateType()
    if ($native::CreateDesktopW($marshal::StringToHGlobalUni('RaceNav'), [IntPtr]::Zero, [IntPtr]::Zero, 0, 0x10000000, [IntPtr]::Zero) -eq [IntPtr]::Zero) { throw 'CreateDesktop failed' }
    # STARTUPINFOW (x64, 104 bytes): lpDesktop at 16, dwFlags at 60 (STARTF_USESHOWWINDOW), wShowWindow at 64 (SW_HIDE).
    $startup = $marshal::AllocHGlobal(104)
    for ($i = 0; $i -lt 104; $i += 4) { $marshal::WriteInt32($startup, $i, 0) }
    $marshal::WriteInt32($startup, 0, 104)
    $marshal::WriteIntPtr($startup, 16, $marshal::StringToHGlobalUni('WinSta0\RaceNav'))
    $marshal::WriteInt32($startup, 60, 1)
    $info = $marshal::AllocHGlobal(24)
    if (!$native::CreateProcessW([IntPtr]::Zero, $marshal::StringToHGlobalUni($CommandLine), [IntPtr]::Zero, [IntPtr]::Zero, $false, 0x08000000, [IntPtr]::Zero, [IntPtr]::Zero, $startup, $info)) { throw 'CreateProcess failed' }
    $process = $marshal::ReadIntPtr($info, 0)
    [void]$native::WaitForSingleObject($process, [uint32]($TimeoutSeconds * 1000))
    $code = $marshal::AllocHGlobal(4)
    [void]$native::GetExitCodeProcess($process, $code)
    return $marshal::ReadInt32($code, 0)
}

if (-not $RunDirectory) {
    $run = Join-Path $Out ("$Name-" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Force -Path $run | Out-Null
    $arguments = foreach ($entry in $PSBoundParameters.GetEnumerator()) {
        if ($entry.Value -is [switch]) { if ($entry.Value) { "-$($entry.Key)" } } else { "-$($entry.Key) `"$($entry.Value)`"" }
    }
    $code = Invoke-OnHiddenDesktop "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -RunDirectory `"$run`" $($arguments -join ' ')" ($CapSeconds + 1800)
    Get-Content -LiteralPath (Join-Path $run 'result.txt') -ErrorAction SilentlyContinue
    exit $code
}

# Edits the copy of the layer that holds the matchup: enable only it, set its bot count, tick Test Start.
function Set-RunMatchup([string]$Text) {
    $lines = [Collections.Generic.List[string]]($Text -split "`n")
    $eol = if ($Text.Contains("`r`n")) { "`r" } else { '' }
    $id = 0
    while (-not $lines[$id].Contains("m_sMatchupId `"$Matchup`"")) { $id++ }
    $indent = $lines[$id].Length - $lines[$id].TrimStart().Length
    $pad = ' ' * $indent
    $end = $id
    while (-not ($lines[$end].TrimEnd() -eq (' ' * ($indent - 1)) + '}')) { $end++ }
    $activation = -1
    for ($i = $id; $i -lt $end; $i++) { if ($lines[$i] -match "^$pad\S" -and $lines[$i] -match '^\s*m_eActivation\s') { $activation = $i } }
    if ($activation -ge 0) { $lines[$activation] = "${pad}m_eActivation ENABLED$eol" } else { $lines.Insert($id + 1, "${pad}m_eActivation ENABLED$eol"); $end++ }
    $teams = 0
    for ($i = $end - 1; $i -ge $id; $i--) {
        if ($lines[$i] -match '^[ \t]*m_i(?:ReplacementBotCount|BotBackfillLimit)[ \t]') {
            $lines.RemoveAt($i)
            $end--
        } elseif ($lines[$i] -match '^([ \t]*)m_rTeamPrefab[ \t]') {
            $lines.Insert($i + 1, "$($Matches[1])m_iBotBackfillLimit $Bots$eol")
            $lines.Insert($i + 1, "$($Matches[1])m_iReplacementBotCount $Bots$eol")
            $end += 2
            $teams++
        }
    }
    if ($teams -eq 0) { throw "matchup '$Matchup' has no authored team" }
    if ($TestStart) {
        $marker = if ($TestStart -match '^\d+$') { "_AI0*$TestStart" } else { [regex]::Escape($TestStart) }
        $header = -1
        # A marker's header, alone or as an entry of Workbench's $grp block: "MS_RaceNavigationEntity Name : ... {" or "Name {".
        for ($i = $id; $i -lt $end; $i++) { if ($lines[$i] -match "^(\s*)(MS_RaceNavigationEntity )?\S*$marker\b.*\{\s*$") { $header = $i; $markerPad = $Matches[1] } }
        if ($header -lt 0) { throw "no AI navigation marker '$TestStart' in matchup '$Matchup'" }
        $lines.Insert($header + 1, "$markerPad m_bTestStart 1$eol")
    }
    return $lines -join "`n"
}

$resultFile = Join-Path $RunDirectory 'result.txt'
$start = Get-Date
try {
    # One engine at a time: if a server or game is running, wait until none has run for 30 s.
    $busy = $false
    for ($quiet = 0; $quiet -lt 3; Start-Sleep -Seconds 10) {
        if (Get-Process -Name 'ArmaReforgerServer*', 'ArmaReforgerSteam*' -ErrorAction SilentlyContinue) { $busy = $true; $quiet = 0 }
        elseif (-not $busy) { break }
        else { $quiet++ }
    }
    $start = Get-Date
    $worldSource = if ([IO.Path]::IsPathRooted($World)) { $World } else { Join-Path $repo $World }
    & (Join-Path $repo 'milslop/enfusion_addons/MilSlopCore/tools/Prepare-ArenaSnapshotCache.ps1') -WorldPath $worldSource -IfMissing
    $layers = Join-Path (Split-Path $worldSource) ([IO.Path]::GetFileNameWithoutExtension($worldSource) + '_Layers')
    $scenario = Join-Path $RunDirectory 'world'
    New-Item -ItemType Directory -Force -Path $scenario | Out-Null
    Copy-Item -LiteralPath $worldSource -Destination $scenario
    Copy-Item -LiteralPath $layers -Destination $scenario -Recurse
    $found = 0
    foreach ($layer in Get-ChildItem -LiteralPath $scenario -Recurse -Filter '*.layer') {
        $text = [IO.File]::ReadAllText($layer.FullName)
        $edited = $text -replace '\bm_eActivation\s+(?:ENABLED|1)\b', 'm_eActivation DISABLED' -replace '(?m)^\s*m_bTestStart\s+1\s*\r?\n', ''
        if ($edited.Contains("m_sMatchupId `"$Matchup`"")) { $found++; $edited = Set-RunMatchup $edited }
        if ($edited -ne $text) { [IO.File]::WriteAllText($layer.FullName, $edited, (New-Object Text.UTF8Encoding($false))) }
    }
    if ($found -ne 1) { throw "matchup '$Matchup' found in $found layers" }

    $addons = Join-Path $RunDirectory 'addons'
    $probe = Join-Path $addons 'RaceNavProbe'
    New-Item -ItemType Directory -Force -Path (Join-Path $probe 'Scripts/Game') | Out-Null
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'RaceNavProbe.c') -Destination (Join-Path $probe 'Scripts/Game')
    # The probe depends on the world's own project, which brings in everything the world needs.
    $owner = [regex]::Match((Get-Content -Raw (Find-OwningProject (Split-Path -Parent $worldSource))), 'GUID "([0-9A-F]+)"').Groups[1].Value
    $project = Join-Path $probe 'RaceNavProbe.gproj'
    Set-Content -LiteralPath $project -Value "GameProject {`n ID `"RaceNavProbe`"`n GUID `"52ACE7A00B5E4A01`"`n TITLE `"Race nav probe`"`n Dependencies {`n  `"$owner`"`n }`n Configurations {`n  GameProjectConfig PC {`n  }`n  GameProjectConfig HEADLESS {`n  }`n }`n}"
    $roots = @(Get-RepositoryAddonSearchRoots $repo) + @((Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'), $addons)
    $graph = Get-EnfusionProjectGraph $project $roots @(Get-WorldAddonGuids $worldSource)
    $profile = Join-Path $RunDirectory 'server'
    New-Item -ItemType Directory -Force -Path (Join-Path $profile 'profile') | Out-Null
    if ($Grid) { Set-Content -LiteralPath (Join-Path $profile 'profile/racenav-grid.txt') -Value 'grid' }
    $serverArgs = @('-gproj', (Quote-Argument $project), '-addons', ($graph.LoadedGuids -join ','),
        '-addonsDir', (Quote-Argument ((@("$ServerDirectory/addons") + $roots) -join ',')),
        '-noBackend', '-noThrow', '-disableCrashReporter', '-noPause', '-maxFPS', '60', '-logsDir', 'racenav', '-logLevel', 'debug', '-noSound',
        '-server', (Quote-Argument (Join-Path $scenario (Split-Path $worldSource -Leaf))), '-addr', "127.0.0.1:$Port", '-profile', (Quote-Argument $profile))
    $process = Start-Process -FilePath (Join-Path $ServerDirectory 'ArmaReforgerServerDiag.exe') -ArgumentList $serverArgs -WorkingDirectory $ServerDirectory -NoNewWindow -PassThru
    $result = 'cap'
    try {
        while ($true) {
            Start-Sleep -Seconds 2
            $log = Get-ChildItem -LiteralPath $profile -Recurse -Filter console.log -ErrorAction SilentlyContinue | Select-Object -First 1
            $text = ''
            if ($log) {
                $stream = [IO.File]::Open($log.FullName, 'Open', 'Read', 'ReadWrite')
                $text = (New-Object IO.StreamReader($stream)).ReadToEnd()
                $stream.Close()
            }
            if ($text -match 'RACENAV event=done') { $result = 'done'; break }
            if ($text -match "Can.t compile|VM Exception|configuration_failed") { $result = 'failed'; break }
            if ($process.HasExited) { $result = 'exited'; break }
            $elapsed = ((Get-Date) - $start).TotalSeconds
            if ($elapsed -gt 300 -and $text -notmatch 'MS_RACE event=started') { $result = 'no_race'; break }
            if ($elapsed -gt $CapSeconds) { break }
        }
    }
    finally {
        Start-Sleep -Seconds 2
        Stop-OwnedProcess $process $RunDirectory
        if ($log) { Copy-Item -LiteralPath $log.FullName -Destination (Join-Path $RunDirectory 'console.log') }
    }
    Set-Content -LiteralPath $resultFile -Value "result=$result seconds=$([int]((Get-Date) - $start).TotalSeconds) run=$RunDirectory"
}
catch {
    Set-Content -LiteralPath $resultFile -Value "result=error $($_.Exception.Message) run=$RunDirectory"
    exit 1
}
