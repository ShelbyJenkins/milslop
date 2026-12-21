[CmdletBinding()]
param([Parameter(Mandatory)][ValidateSet('Windows','Linux','RemoteWindows')][string]$Target)
$ErrorActionPreference = 'Stop'
$localSettings = Join-Path $PSScriptRoot 'ocean-hosts.local.json'
if (!(Test-Path -LiteralPath $localSettings)) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ocean-hosts.example.json') -Destination $localSettings
    throw "Fill the machine paths and host details in $localSettings, then run the launcher again."
}
$local = Get-Content -LiteralPath $localSettings -Raw | ConvertFrom-Json
foreach ($name in @('GameDirectory','ServerDirectory')) {
    if (![string]$local.$name) { throw "Missing $name in $localSettings." }
}
$GameDirectory = [IO.Path]::GetFullPath($local.GameDirectory)
$ServerDirectory = [IO.Path]::GetFullPath($local.ServerDirectory)
if ($Target -eq 'RemoteWindows') {
    if ($local.WindowsHost -notmatch '^[\w.-]+@(\d+\.\d+\.\d+\.\d+)$' -or
        $local.WindowsHostFingerprint -cnotmatch '^SHA256:[A-Za-z0-9+/]{43}$' -or
        $local.WindowsServerDirectory -notmatch '^[A-Za-z]:\\[^",\r\n]+$') {
        throw "Set WindowsHost (user@IPv4), WindowsHostFingerprint and WindowsServerDirectory in $localSettings."
    }
    $windowsIp = [ipaddress]::Parse($local.WindowsHost.Split('@')[1]).ToString()
} elseif ($Target -eq 'Linux') {
    foreach ($name in @('LinuxHost','LinuxServerDirectory','LinuxWorkspace','LinuxGameHost')) {
        if (![string]$local.$name -or [string]$local.$name -match '[\r\n]') { throw "Invalid $name in $localSettings." }
    }
    if (!$local.LinuxServerDirectory.StartsWith('/') -or !$local.LinuxWorkspace.StartsWith('/')) { throw 'Linux paths must be absolute.' }
    if ([int]$local.LinuxPort -lt 1 -or [int]$local.LinuxPort -gt 65535) { throw 'LinuxPort must be 1 to 65535.' }
}
& python -c 'import numpy, matplotlib'
if ($LASTEXITCODE) { throw 'The ocean analyzer requires the existing NumPy and Matplotlib environment.' }
. (Join-Path $PSScriptRoot '../../tools/NS-TestRunner.ps1')
. (Join-Path $PSScriptRoot '../../../tools/Enfusion-Projects.ps1')
$repository = Get-EnfusionWorkspaceRoot
$repositoryAddonRoots = @(Get-RepositoryAddonSearchRoots $repository)
$trial = Split-Path -Parent $PSScriptRoot
$project = Join-Path $trial 'NobodysSeaTrials.gproj'
$settingsPath = Join-Path $trial 'Prefabs/NS_EveronSeaPlayground.et'
$settings = [IO.File]::ReadAllText($settingsPath)
function Setting([string]$Name) {
    $value = Read-NSSetting $settings $Name $null
    if ($null -eq $value) { throw "Author $Name on NS_EveronSeaPlayground in Workbench." }
    return $value
}
$clientsWanted = [int](Setting 'm_iClients')
$maxFps = [int](Setting 'm_iMaxFps')
$hold = [double](Setting 'm_fHoldSeconds')
$transition = [double](Setting 'm_fTransitionSeconds')
$minimumHold = if ([int](Setting 'm_bDetailedCapture')) { 330 } else { 90 }
$codes = [regex]::Match($settings, 'm_aSeaCodes\s*\{([^}]+)\}').Groups[1].Value.Trim() -split '\s+'
if ($clientsWanted -lt 1 -or $clientsWanted -gt 2 -or $hold -lt $minimumHold -or $transition -lt 0 -or $maxFps -lt 30 -or $maxFps -gt 1000 -or !$codes.Count) { throw 'Invalid dedicated ocean trial settings.' }
foreach ($code in $codes) { if ($code -notmatch '^[0-9]$') { throw "Invalid sea code: $code" } }
$timeout = [int](180 + $codes.Count * ($hold + $transition + 2))
$runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-ocean-' + $Target.ToLower() + '-' + [guid]::NewGuid().ToString('N').Substring(0,6)
$session = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) "Mil Slop/ocean-trials/$runId"
$addons = Join-Path $session 'addons'
[IO.Directory]::CreateDirectory($addons) | Out-Null
$ssh = Join-Path $env:SystemRoot 'System32/OpenSSH/ssh.exe'
$scp = Join-Path $env:SystemRoot 'System32/OpenSSH/scp.exe'
$sshOptions = @('-o','BatchMode=yes','-o','ConnectTimeout=10')
$ServerHost = $local.LinuxHost
if ($Target -eq 'RemoteWindows') {
    $ServerHost = $local.WindowsHost
    $hostKey = @(& "$env:SystemRoot\System32\OpenSSH\ssh-keyscan.exe" -T 10 -t ed25519 $windowsIp |
        Where-Object { $_.StartsWith("$windowsIp ssh-ed25519 ") })
    if ($hostKey.Count -ne 1) { throw 'Expected one Windows SSH host key.' }
    $known = Join-Path $session 'known_hosts'
    $hostKey | Set-Content -LiteralPath $known -Encoding ASCII
    $fingerprint = & "$env:SystemRoot\System32\OpenSSH\ssh-keygen.exe" -lf $known
    if ($LASTEXITCODE -or ($fingerprint -split '\s+')[1] -cne $local.WindowsHostFingerprint) { throw 'Windows SSH fingerprint mismatch.' }
    $sshOptions += @('-F','none','-o','StrictHostKeyChecking=yes','-o','GlobalKnownHostsFile=none',
        '-o',"UserKnownHostsFile='$($known.Replace('\','/'))'")
}
$remote = "$($local.LinuxWorkspace)/runs/$runId"
function Ssh-Argument([string]$Value) {
    if ($Value -match '[\r\n]') { throw 'Remote arguments cannot contain line breaks.' }
    $quote = [string][char]39
    return $quote + $Value.Replace($quote, ($quote + '"' + $quote + '"' + $quote)) + $quote
}
$remoteHelper = 'bash ' + (Ssh-Argument "$remote/ns-ocean-server.sh")
$remoteArgs = (Ssh-Argument ([string]$local.LinuxWorkspace)) + ' ' + (Ssh-Argument ([string]$local.LinuxServerDirectory)) + ' ' + $runId
function Remote([string]$Command) {
    $output = & $ssh -nT @sshOptions $ServerHost $Command
    if ($LASTEXITCODE) { throw "Remote command failed: $Command" }
    return @($output)
}
function Send([string]$Source, [string]$Destination) {
    Push-Location -LiteralPath (Split-Path -Parent $Source)
    try { & $scp @sshOptions -q (Split-Path -Leaf $Source) "${ServerHost}:$Destination" }
    finally { Pop-Location }
    if ($LASTEXITCODE) { throw "Upload failed: $Source" }
}
function Write-Utf8([string]$Path, [string]$Text) {
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Path)) | Out-Null
    [IO.File]::WriteAllText($Path, $Text, [Text.UTF8Encoding]::new($false))
}
function Server-Build([string]$Directory) {
    foreach ($path in @((Join-Path $Directory 'steamapps/appmanifest_1874900.acf'), (Join-Path (Split-Path (Split-Path $Directory -Parent) -Parent) 'appmanifest_1874900.acf'))) {
        if (Test-Path -LiteralPath $path) {
            $build = [regex]::Match([IO.File]::ReadAllText($path), '"buildid"\s+"(\d+)"').Groups[1].Value
            if ($build) { return $build }
        }
    }
    throw 'Cannot establish the installed dedicated-server Steam build.'
}
function Remove-LayerEntity([string]$Text, [string]$Type, [string]$Name) {
    $match = [regex]::Match($Text, '(?m)^' + $Type + ' ' + $Name + '\b[^\r\n]*\{')
    if (!$match.Success) { throw "Expected one $Type $Name in the source ocean world." }
    $depth = 1; $quoted = $false; $at = $match.Index + $match.Length
    while ($at -lt $Text.Length -and $depth) {
        $ch = $Text[$at++]
        if ($ch -eq '"') { $quoted = !$quoted }
        elseif (!$quoted -and $ch -eq '{') { $depth++ }
        elseif (!$quoted -and $ch -eq '}') { $depth-- }
    }
    if ($depth) { throw 'Unbalanced source ocean world.' }
    return $Text.Remove($match.Index, $at - $match.Index)
}
$world = '$profile:NSOceanTrial/NS_OceanTrial.ent'
$source = Join-Path $nsAddon 'Worlds/Testing/NS_OceanTest/NS_OceanTest_Layers/default.layer'
$layer = Remove-LayerEntity ([IO.File]::ReadAllText($source)) 'NS_TestConfiguratorEntity' 'NS_TestConfigurator'
$layer += @'

GenericEntity NS_SeaStateController : "{7D35669D2C6A421C}Prefabs/NS_EveronSeaPlayground.et" {
 components {
  NS_SeaStateComponent "{BEC5F7E68B454518}" {
   m_iInitialCode 0
   m_iWeatherCouplingMode 0
  }
  RplComponent "{E3795859C2F04655}" {
   Streamable Disabled
  }
  NS_DedicatedOceanTrialComponent "{9642387BC0E142A5}" {
   m_bRunDedicatedTrial 1
  }
 }
 coords 1232 2 7100
}
'@
$graph = Get-EnfusionProjectGraph $project ($repositoryAddonRoots + @((Join-Path (Get-EnfusionDocumentsDirectory) 'My Games/ArmaReforger/addons'))) @('ADE1A1DE00000002')
$manifest = [ordered]@{ run=$runId; target=$Target; revision=(& git -C $nsAddon rev-parse HEAD); settings=$settings; packages=@(); started_utc=[DateTime]::UtcNow.ToString('o') }
foreach ($guid in $graph.LoadedGuids) {
    if (!$graph.RepositoryProjects.ContainsKey($guid)) { throw "Missing dependency $guid." }
    $directory = Split-Path -Parent $graph.RepositoryProjects[$guid]
    $destination = Join-Path $addons $guid
    $prefix = $directory.TrimEnd('\') + '\'
    $hashLines = @(foreach ($file in Get-EnfusionProjectFiles $directory) {
        $relative = $file.FullName.Substring($prefix.Length).Replace('\','/')
        $copy = Join-Path $destination $relative
        [IO.Directory]::CreateDirectory((Split-Path -Parent $copy)) | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $copy
        '{0}  {1}' -f (Get-FileHash -LiteralPath $copy -Algorithm SHA256).Hash.ToLower(), $relative
    }) | Sort-Object
    $hashPath = Join-Path $session "$guid.sha256"
    Write-Utf8 $hashPath (($hashLines -join "`n") + "`n")
    $digest = (Get-FileHash -LiteralPath $hashPath -Algorithm SHA256).Hash.ToLower()
    $manifest.packages += [ordered]@{ guid=$guid; digest=$digest; project=(Split-Path -Leaf $graph.RepositoryProjects[$guid]) }
}
$serverExe = Join-Path $ServerDirectory 'ArmaReforgerServer.exe'
$clientExe = Join-Path $GameDirectory 'ArmaReforgerSteam.exe'
foreach ($binary in @($serverExe,$clientExe)) {
    if (!(Test-Path -LiteralPath $binary)) { throw "Missing retail binary: $binary" }
    $item = Get-Item -LiteralPath $binary
    $manifest[$item.Name] = @{ version=$item.VersionInfo.FileVersion; sha256=(Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash }
}
if ($manifest['ArmaReforgerServer.exe'].version -ne $manifest['ArmaReforgerSteam.exe'].version) { throw 'Local retail game/server versions differ.' }
$serverProfileName = if ($Target -eq 'Linux') { 'server-upload' } else { 'server' }
$serverProfile = Join-Path $session $serverProfileName
$profiles = @($serverProfile) + @(1..$clientsWanted | ForEach-Object { Join-Path $session "client$_" })
foreach ($profile in $profiles) {
    Write-Utf8 (Join-Path $profile 'profile/NSOceanTrial/NS_OceanTrial.ent') ([IO.File]::ReadAllText((Join-Path $nsAddon 'Worlds/Testing/NS_OceanTest/NS_OceanTest.ent')))
    Write-Utf8 (Join-Path $profile 'profile/NSOceanTrial/NS_OceanTrial_Layers/default.layer') $layer
}
$common = @('-addons', ($graph.LoadedGuids -join ','), '-logsDir','ocean-trial','-maxFPS',"$maxFps",'-logStats','1000','-noBackend','-noPause','-disableCrashReporter')
$server = $null; $clients = @(); $remoteStarted = $false
$windowsSsh = $null
$worldReady = $false; $listenerReady = $false
$outcome = 'INCOMPLETE'
$failure = 'NS_OCEAN event=error'
Write-Output "session: $session"
try {
    if ($Target -eq 'RemoteWindows') {
        $address = "$($windowsIp):2001"
        $archive = Join-Path $session 'trial.tar.gz'
        & tar -czf $archive -C $session addons server
        if ($LASTEXITCODE) { throw 'Packing the Windows trial failed.' }
        $plan = Join-Path $session 'server.json'
        Write-Utf8 $plan (@{
            directory=$local.WindowsServerDirectory; executable=$manifest['ArmaReforgerServer.exe'].sha256
            archive=(Get-FileHash -LiteralPath $archive).Hash; project="$($graph.ProjectGuid)/$(Split-Path -Leaf $project)"
            world=$world; common=$common; timeout=$timeout
        } | ConvertTo-Json)
        $powershell = 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass'
        Remote "$powershell -Command New-Item -ItemType Directory -Path $runId" | Out-Null
        Send $archive "$runId/trial.tar.gz"
        Send $plan "$runId/server.json"
        Send (Join-Path $PSScriptRoot 'ns-ocean-server.ps1') "$runId/ns-ocean-server.ps1"
        $helper = "$powershell -File $runId\ns-ocean-server.ps1"
        $statusLog = Join-Path $session 'windows-ssh.log'
        $sshArgs = @($sshOptions + @('-nT',$ServerHost,$helper) | ForEach-Object { Quote-Argument $_ })
        $windowsSsh = Start-Process -FilePath $ssh -ArgumentList $sshArgs -WindowStyle Hidden -PassThru -RedirectStandardOutput $statusLog -RedirectStandardError "$statusLog.err"
        $null = $windowsSsh.Handle
    } elseif ($Target -eq 'Linux') {
        Remote ('mkdir -p -- ' + (Ssh-Argument $remote)) | Out-Null
        Send (Join-Path $PSScriptRoot 'ns-ocean-server.sh') "$remote/ns-ocean-server.sh"
        $check = Remote "$remoteHelper check $remoteArgs $($local.LinuxPort)"
        $manifest.remote = $check
        $build = [regex]::Match(($check -join "`n"), '(?m)^build=(\d+)').Groups[1].Value
        $localBuild = Server-Build $ServerDirectory
        if (!$build -or $build -ne $localBuild) { throw "Server app builds differ: Windows $localBuild, Linux $build. Update deliberately before this comparison." }
        $port = [int]$local.LinuxPort
        $address = "$($local.LinuxGameHost):$port"
        foreach ($package in $manifest.packages) {
            $guid = $package.guid
            $cached = Remote ('test -f ' + (Ssh-Argument "$($local.LinuxWorkspace)/cache/$($package.digest)/ready") + ' && echo ready || echo missing')
            if ($cached -contains 'ready') { continue }
            $archive = Join-Path $session "$guid.tar"
            & tar -cf $archive -C $addons $guid
            if ($LASTEXITCODE) { throw "Packing $guid failed." }
            Send $archive "$remote/$guid.tar"
        }
        foreach ($package in $manifest.packages) { Send (Join-Path $session "$($package.guid).sha256") "$remote/$($package.guid).sha256" }
        $packagesFile = Join-Path $session 'packages.txt'
        Write-Utf8 $packagesFile ((($manifest.packages | ForEach-Object { "$($_.guid) $($_.digest)" }) -join "`n") + "`n")
        Send $packagesFile "$remote/packages.txt"
        Remote "$remoteHelper import $remoteArgs" | Out-Null
        Push-Location -LiteralPath $session
        try { & $scp @sshOptions -r -q $serverProfileName "${ServerHost}:$remote/server" }
        finally { Pop-Location }
        if ($LASTEXITCODE) { throw 'Uploading server profile failed.' }
        $remoteProject = '@RUN@/addons/' + $graph.ProjectGuid + '/' + (Split-Path -Leaf $project)
        $serverArgs = @('-gproj',$remoteProject,'-addonsDir','@SERVER@/addons,@RUN@/addons','-profile','@RUN@/server','-server',$world,'-addr',"0.0.0.0:$port") + $common
        Write-Utf8 (Join-Path $session 'server-args.txt') (($serverArgs -join "`n") + "`n")
        Send (Join-Path $session 'server-args.txt') "$remote/server-args.txt"
        $remoteStarted = $true
        Remote "$remoteHelper start $remoteArgs $timeout" | Out-Null
    } else {
        $address = '127.0.0.1:' + (Get-NSFreePort 0)
        $localProject = Join-Path (Join-Path $addons $graph.ProjectGuid) (Split-Path -Leaf $project)
        $serverArgs = @('-gproj',(Quote-Argument $localProject),'-addonsDir',(Quote-Argument "$ServerDirectory/addons,$addons"),'-profile',(Quote-Argument $serverProfile),'-server',$world,'-addr',$address) + $common
        $server = Start-Process -FilePath $serverExe -ArgumentList $serverArgs -WorkingDirectory $ServerDirectory -WindowStyle Hidden -PassThru
    }
    $manifest.address = $address
    Write-Utf8 (Join-Path $session 'run.json') ($manifest | ConvertTo-Json -Depth 8)
    $deadline = (Get-Date).AddSeconds($timeout)
    while ((Get-Date) -lt $deadline) {
        $serverText = if ($windowsSsh) {
            if ($windowsSsh.HasExited) { throw "Windows server exited early. Check $statusLog.err." }
            Get-Content -LiteralPath $statusLog -Raw
        } elseif ($Target -eq 'Linux') { (Remote "$remoteHelper status $remoteArgs") -join "`n" } else { (Get-NSLogs $serverProfile ('NS_|Starting RPL server, listening|' + $failure)) -join "`n" }
        if ($serverText -match $failure -or $serverText -match '(?m)^exit=') { throw 'Server exited or logged an error; review the retained logs.' }
        $worldReady = $worldReady -or $serverText -match 'NS_OCEAN event=ready client=0'
        $listenerReady = $listenerReady -or $serverText -match 'Starting RPL server, listening'
        if (!$clients.Count -and $worldReady -and $listenerReady) {
            foreach ($profile in $profiles[1..$clientsWanted]) {
                $localProject = Join-Path (Join-Path $addons $graph.ProjectGuid) (Split-Path -Leaf $project)
                $clientArgs = @('-gproj',(Quote-Argument $localProject),'-addonsDir',(Quote-Argument "$GameDirectory/addons,$addons"),'-profile',(Quote-Argument $profile),'-client',$address,'-forceUpdate') + $common
                $clients += Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $GameDirectory -PassThru
            }
            Write-Utf8 (Join-Path $session 'processes.json') (@($server) + $clients | Where-Object { $_ } | Select-Object Id,StartTime,Path | ConvertTo-Json)
        }
        $completed = $serverText -match 'NS_OCEAN event=complete client=0'
        for ($i = 0; $i -lt $clients.Count; $i++) {
            $clientText = (Get-NSLogs $profiles[$i + 1]) -join "`n"
            if ($clientText -match $failure) { throw "Client $($i+1) logged an error." }
            $completed = $completed -and $clientText -match 'NS_OCEAN event=complete client=1'
            $clients[$i].Refresh()
            if ($clients[$i].HasExited) { throw "Client $($i+1) exited before capture completion." }
        }
        if ($clients.Count -eq $clientsWanted -and $completed) { $outcome = 'CAPTURE_COMPLETE_REVIEW_REQUIRED'; break }
        if ($server) { $server.Refresh(); if ($server.HasExited) { throw 'Local server exited early.' } }
        Start-Sleep -Seconds 2
    }
} catch { $outcome = 'INCOMPLETE: ' + $_.Exception.Message }
finally {
    foreach ($client in $clients) {
        try { Stop-NSOwnedProcess $client @($session) }
        catch { $outcome += '; client cleanup: ' + $_.Exception.Message }
    }
    if ($server) {
        try { Stop-NSOwnedProcess $server @($session) }
        catch { $outcome += '; server cleanup: ' + $_.Exception.Message }
    }
    if ($windowsSsh) {
        try {
            if (!$windowsSsh.HasExited) { Remote "$powershell -Command New-Item -ItemType File -Path $runId\stop" | Out-Null }
            if (!$windowsSsh.WaitForExit(60000)) { throw "Stop timed out. Check $runId on Windows." }
            Push-Location -LiteralPath $session
            try { & $scp @sshOptions -C -r -q "${ServerHost}:$runId/server" '.' }
            finally { Pop-Location }
            if ($LASTEXITCODE) { throw "Capture download failed. Files retained in $runId on Windows." }
            if ($windowsSsh.ExitCode -ne 0) { throw "Check $statusLog.err and $runId on Windows." }
            Remote "$helper -Cleanup" | Out-Null
        } catch { $outcome += '; Windows cleanup: ' + $_.Exception.Message }
    }
    if ($remoteStarted) {
        try { Remote "$remoteHelper stop $remoteArgs" | Out-Null }
        catch { $outcome += '; remote cleanup: ' + $_.Exception.Message }
        Push-Location -LiteralPath $session
        try {
            & $scp @sshOptions -r -q "${ServerHost}:$remote/server" '.'
            if ($LASTEXITCODE) { $outcome += '; remote profile download failed; files retained on Linux' }
            & $scp @sshOptions -q "${ServerHost}:$remote/server-stdout.log" 'server-stdout.log'
            if ($LASTEXITCODE) { $outcome += '; remote console download failed; file retained on Linux' }
        } finally { Pop-Location }
    }
    Write-Utf8 (Join-Path $session 'outcome.txt') $outcome
}
Write-Output $outcome
Write-Output "session: $session"
if ($outcome -ne 'CAPTURE_COMPLETE_REVIEW_REQUIRED') { exit 1 }
& python (Join-Path $PSScriptRoot 'analyze_ocean_trial.py') $session
exit $LASTEXITCODE
