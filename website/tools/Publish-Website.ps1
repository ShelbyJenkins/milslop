# Full publishes replace gh-pages. ServersOnly updates just its hosts.json.
param(
    # Where to push. Defaults to this checkout's origin.
    [string]$Remote,
    [switch]$ServersOnly
)

$ErrorActionPreference = 'Stop'
$websitePath = Split-Path -Parent $PSScriptRoot
$bundlePath = Join-Path $websitePath 'dist'
$sitePath = Join-Path $bundlePath 'public'

function Invoke-Native([scriptblock]$Command) {
    # Windows PowerShell turns redirected native stderr, such as the remote
    # messages a push prints, into error records that 'Stop' would treat as
    # failures. The exit code decides instead.
    $ErrorActionPreference = 'Continue'
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "Exit code ${LASTEXITCODE} from: $Command" }
}

$roster = Join-Path $websitePath 'public\hosts.json'
$json = Get-Content -Raw -Encoding UTF8 -LiteralPath $roster
if ($json -notmatch '^\s*\[') { throw 'hosts.json must be an array.' }
$rows = ConvertFrom-Json -InputObject $json
$addresses = @{}
$lobbies = @{}
foreach ($row in $rows) {
    $keys = $row.PSObject.Properties.Name
    if (($keys | Where-Object { $_ -cnotin 'name','address','lobbyId','password' }) -or
        $row.name -isnot [string] -or [string]::IsNullOrWhiteSpace($row.name) -or
        ($keys -contains 'password' -and $row.password -isnot [bool])) {
        throw 'Use a server name, address, optional lobbyId and optional boolean password flag. Never publish a password.'
    }
    if ($row.address -isnot [string] -or $row.address -notmatch '^([0-9.]+):([1-9][0-9]{0,4})\z' -or
        [int]$Matches[2] -gt 65535 -or $Matches[1] -ne ($Matches[1] -as [ipaddress]).IPAddressToString -or
        $addresses.ContainsKey($row.address)) {
        throw 'Invalid or duplicate game IPv4 and port in hosts.json.'
    }
    $addresses[$row.address] = $true
    if ($keys -contains 'lobbyId') {
        $id = $row.lobbyId -as [guid]
        if ($row.lobbyId -isnot [string] -or -not $id -or $id -eq [guid]::Empty -or $row.lobbyId -ne $id.ToString() -or $lobbies.ContainsKey($row.lobbyId)) {
            throw 'Invalid or duplicate lobbyId in hosts.json.'
        }
        $lobbies[$row.lobbyId] = $true
    }
}

if (-not $Remote) { $Remote = Invoke-Native { git -C $websitePath remote get-url origin } }
if ($ServersOnly) {
    $repo = Invoke-Native { git -C $websitePath rev-parse --show-toplevel }
    Invoke-Native { git -C $repo fetch -q --no-tags $Remote refs/heads/gh-pages }
    $base = Invoke-Native { git -C $repo rev-parse FETCH_HEAD }
    $current = Invoke-Native { git -C $repo ls-tree '--format=%(objectname)' $base -- hosts.json }
    if (-not $current) { throw 'Publish the full website once before updating the server list.' }
    $blob = Invoke-Native { git -C $repo hash-object -w --no-filters $roster }
    if ($blob -eq $current) { Write-Host 'Server list unchanged.'; return }

    # Build on the published tree without touching the checkout or its staging area.
    $previousIndex = $env:GIT_INDEX_FILE
    $index = Join-Path $websitePath ('.hosts-' + [guid]::NewGuid() + '.index')
    try {
        $env:GIT_INDEX_FILE = $index
        Invoke-Native { git -C $repo read-tree $base }
        Invoke-Native { git -C $repo update-index --cacheinfo "100644,$blob,hosts.json" }
        $tree = Invoke-Native { git -C $repo write-tree }
    } finally {
        $env:GIT_INDEX_FILE = $previousIndex
        if (Test-Path -LiteralPath $index) { Remove-Item -LiteralPath $index }
    }
    $commit = Invoke-Native { git -C $repo commit-tree $tree -p $base -m 'Update server list' }
    Invoke-Native { git -C $repo push -q $Remote "$($commit):refs/heads/gh-pages" }
    Write-Host 'Published server list.'
    return
}

# The site is built for the root of the custom domain, and Pages drops the
# domain from its settings when a publish leaves CNAME out.
if (-not (Test-Path -LiteralPath (Join-Path $websitePath 'public\CNAME'))) {
    throw 'website\public\CNAME must hold the custom domain.'
}
$sourceCommit = Invoke-Native { git -C $websitePath rev-parse --short HEAD }
$authorName = Invoke-Native { git -C $websitePath config user.name }
$authorEmail = Invoke-Native { git -C $websitePath config user.email }

# dx stages release bundles under target\dx and keeps every earlier build's
# hashed files there, so empty the staging area and the bundle first.
$stagingPattern = Join-Path $websitePath 'target\dx\*\release\web'
if (Test-Path $stagingPattern) { Remove-Item $stagingPattern -Recurse -Force }
if (Test-Path -LiteralPath $bundlePath) { Remove-Item -LiteralPath $bundlePath -Recurse -Force }
Push-Location $websitePath
try {
    Invoke-Native { dx bundle --web --release --out-dir dist }
} finally { Pop-Location }

# dx minifies JSON. Keep the same bytes as a roster-only publish.
Copy-Item -LiteralPath $roster -Destination (Join-Path $sitePath 'hosts.json')

# Pages has no fallback for client-side routes. Serving the app as the 404 page
# lets addresses like /systems load and route in the browser.
Copy-Item -LiteralPath (Join-Path $sitePath 'index.html') -Destination (Join-Path $sitePath '404.html')

# Without .nojekyll, Pages runs Jekyll over the branch. dx skips dotfiles in
# public\, so the file is written here.
New-Item -ItemType File -Path (Join-Path $sitePath '.nojekyll') | Out-Null

Invoke-Native { git -C $sitePath init -q -b gh-pages }
Invoke-Native { git -C $sitePath -c core.autocrlf=false add -A }
Invoke-Native { git -C $sitePath -c user.name=$authorName -c user.email=$authorEmail commit -q -m "Publish website from $sourceCommit" }
Invoke-Native { git -C $sitePath push -q --force $Remote gh-pages }
Write-Host "Published website from $sourceCommit to gh-pages."
