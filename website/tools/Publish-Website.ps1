# Full publishes replace gh-pages. ServersOnly updates just its hosts.json.
param(
    # Where to push. Defaults to this checkout's origin.
    [string]$Remote,
    [switch]$ServersOnly
)

$ErrorActionPreference = 'Stop'
$websitePath = Split-Path -Parent $PSScriptRoot
$sitePath = Join-Path $websitePath 'target\dx\milslop-website\release\web\public'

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
$slugs = @{}
foreach ($row in $rows) {
    $keys = $row.PSObject.Properties.Name
    if (($keys | Where-Object { $_ -cnotin 'name','address','lobbyId','password' }) -or
        $row.name -isnot [string] -or [string]::IsNullOrWhiteSpace($row.name) -or
        ($keys -contains 'password' -and $row.password -isnot [bool])) {
        throw 'Use a server name, address, lobbyId and optional boolean password flag. Never publish a password.'
    }
    if ($row.address -isnot [string] -or $row.address -notmatch '^([0-9.]+):([1-9][0-9]{0,4})\z' -or
        [int]$Matches[2] -gt 65535 -or $Matches[1] -ne ($Matches[1] -as [ipaddress]).IPAddressToString -or
        $addresses.ContainsKey($row.address)) {
        throw 'Invalid or duplicate game IPv4 and port in hosts.json.'
    }
    $addresses[$row.address] = $true
    $id = $row.lobbyId -as [guid]
    if ($row.lobbyId -isnot [string] -or !$id -or $id -eq [guid]::Empty -or
        $row.lobbyId -ne $id.ToString() -or $lobbies.ContainsKey($id)) {
        throw 'Missing, invalid or duplicate lobbyId in hosts.json.'
    }
    $lobbies[$id] = $true
    $slug = ($row.name -creplace '[^a-zA-Z0-9]+', '-').Trim('-').ToLowerInvariant()
    if (!$slug -or $slug -eq 'servers' -or $slugs.ContainsKey($slug)) {
        throw 'Empty, reserved or duplicate server link in hosts.json.'
    }
    $slugs[$slug] = $true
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

# dx keeps every earlier build's hashed files in its release output, so empty it first.
$stagingPattern = Join-Path $websitePath 'target\dx\*\release\web'
if (Test-Path $stagingPattern) { Remove-Item $stagingPattern -Recurse -Force }
Push-Location $websitePath
try {
    # dx bundle skips pre-rendering in 0.7. A parallel build lets the client
    # overwrite the rendered index.html.
    Invoke-Native { dx build --web --release --ssg --force-sequential }
} finally { Pop-Location }

# rustc and dx store this PC's folder paths in the app. Blank them at the same
# length, because the file refers to its contents by position.
$latin1 = [Text.Encoding]::GetEncoding(28591)
foreach ($wasm in Get-ChildItem -LiteralPath $sitePath -Recurse -Filter '*.wasm') {
    $text = $latin1.GetString([IO.File]::ReadAllBytes($wasm.FullName))
    foreach ($folder in $websitePath, $env:USERPROFILE) {
        $text = $text -replace [regex]::Escape($folder), ('.' * $folder.Length)
    }
    if ($text -match '[a-z]:[\\/]+users[\\/]') { throw "$($wasm.Name) still holds a folder path from this PC." }
    [IO.File]::WriteAllBytes($wasm.FullName, $latin1.GetBytes($text))
}

# dx minifies JSON. Keep the same bytes as a roster-only publish.
Copy-Item -LiteralPath $roster -Destination (Join-Path $sitePath 'hosts.json')

# Pages serves 404.html for unknown addresses. The app needs a rendered page to
# hydrate from, and routes to Not Found or a redirect once loaded.
Copy-Item -LiteralPath (Join-Path $sitePath 'index.html') -Destination (Join-Path $sitePath '404.html')

# Without .nojekyll, Pages runs Jekyll over the branch. dx skips dotfiles in
# public\, so the file is written here.
New-Item -ItemType File -Path (Join-Path $sitePath '.nojekyll') | Out-Null

Invoke-Native { git -C $sitePath init -q -b gh-pages }
Invoke-Native { git -C $sitePath -c core.autocrlf=false add -A }
Invoke-Native { git -C $sitePath -c user.name=$authorName -c user.email=$authorEmail commit -q -m "Publish website from $sourceCommit" }
Invoke-Native { git -C $sitePath push -q --force $Remote gh-pages }
Write-Host "Published website from $sourceCommit to gh-pages."
