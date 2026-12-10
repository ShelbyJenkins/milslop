# Builds the website and force-pushes the bundle to the gh-pages branch as a
# single commit. GitHub Pages serves that branch, so the live site changes only
# when this runs. Set MILSLOP_STATUS_URL first to build the server list against
# a live status document.
param(
    # Where to push. Defaults to this checkout's origin.
    [string]$Remote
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

# The site is built for the root of the custom domain, and Pages drops the
# domain from its settings when a publish leaves CNAME out.
if (-not (Test-Path -LiteralPath (Join-Path $websitePath 'public\CNAME'))) {
    throw 'website\public\CNAME must hold the custom domain.'
}
if (-not $Remote) { $Remote = Invoke-Native { git -C $websitePath remote get-url origin } }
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
