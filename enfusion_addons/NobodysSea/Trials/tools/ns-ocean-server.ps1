param([switch]$Cleanup)
$ErrorActionPreference = 'Stop'
$run = $PSScriptRoot
$id = Split-Path -Leaf $run
if ($id -notmatch '^\d{8}-\d{6}-ocean-remotewindows-[a-f0-9]{6}$' -or
    (Resolve-Path -LiteralPath $run).Path -ne (Join-Path $HOME $id) -or (Get-Item -LiteralPath $run).LinkType) {
    throw 'Expected a private trial directory under the SSH account home.'
}
if ($Cleanup) {
    if (!(Test-Path -LiteralPath "$run\stopped") -or
        (Get-ChildItem -LiteralPath $run -Recurse -Force | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint })) {
        throw "Refusing cleanup of $run."
    }
    Remove-Item -LiteralPath $run -Recurse -Force
    return
}

$plan = Get-Content -LiteralPath "$run\server.json" -Encoding UTF8 -Raw | ConvertFrom-Json
$exe = Join-Path $plan.directory 'ArmaReforgerServer.exe'
$archive = Join-Path $run 'trial.tar.gz'
if ((Get-FileHash -LiteralPath $exe).Hash -ne $plan.executable) { throw 'Dedicated server executable differs from local Windows.' }
if ((Get-FileHash -LiteralPath $archive).Hash -ne $plan.archive) { throw 'Incomplete trial upload.' }
& tar -xzf $archive -C $run
if ($LASTEXITCODE) { throw 'Could not unpack trial.' }
$peer, $peerPort, $ip, $sshPort = $env:SSH_CONNECTION -split ' '
if ([ipaddress]::Parse($peer).AddressFamily -ne 'InterNetwork' -or [ipaddress]::Parse($ip).AddressFamily -ne 'InterNetwork') {
    throw 'Expected a direct IPv4 SSH connection.'
}
if ((Get-Process -Name 'ArmaReforgerServer*' -ErrorAction SilentlyContinue) -or
    (Get-NetUDPEndpoint -LocalPort 2001 -ErrorAction SilentlyContinue)) { throw 'Server or UDP 2001 already in use.' }

$profile = "$run\server"
$arguments = @('-gproj', """$run\addons\$($plan.project)""", '-addonsDir', """$($plan.directory)\addons,$run\addons""",
    '-profile', """$profile""", '-server', $plan.world, '-addr', '0.0.0.0:2001') + $plan.common
$log = "$profile\logs\ocean-trial\console.log"
$server = $null
$rule = New-NetFirewallRule -Name $id -DisplayName $id -Direction Inbound -Action Allow -Profile Any -Program $exe -Protocol UDP -LocalPort 2001 -LocalAddress $ip -RemoteAddress $peer
try {
    $server = Start-Process -FilePath $exe -WorkingDirectory $plan.directory -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $null = $server.Handle
    $deadline = (Get-Date).AddSeconds($plan.timeout)
    $seen = 0
    while (!(Test-Path -LiteralPath "$run\stop")) {
        if ($server.HasExited) { throw "Server exited with $($server.ExitCode)." }
        if ((Get-Date) -gt $deadline) { throw 'Trial timed out.' }
        if (Test-Path -LiteralPath $log) {
            $events = @(Select-String -LiteralPath $log -Pattern 'NS_OCEAN event=|Starting RPL server, listening|SCRIPT +\(E\)|ENGINE +\(F\)')
            while ($seen -lt $events.Count) {
                $line = $events[$seen++].Line
                [Console]::WriteLine($line)
                if ($line -match 'NS_OCEAN event=error|SCRIPT +\(E\)|ENGINE +\(F\)') { throw 'See server console log.' }
            }
        }
        Start-Sleep -Seconds 1
    }
} finally {
    try {
        if ($server -and !$server.HasExited) {
            $server.Kill()
            if (!$server.WaitForExit(5000)) { throw "Server $($server.Id) did not exit." }
        }
    } finally {
        $rule | Remove-NetFirewallRule
    }
}
New-Item -ItemType File -Path "$run\stopped" | Out-Null
