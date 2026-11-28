param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Destination
)

$ErrorActionPreference = 'Stop'
$sourcePath = [IO.Path]::GetFullPath($Source)
$destinationPath = [IO.Path]::GetFullPath($Destination)
$pendingPath = $destinationPath + '.' + [Guid]::NewGuid().ToString('N') + '.pending'
$backupPath = $pendingPath + '.previous'
try {
    # Stage on the destination volume so publication is a filesystem replacement.
    $bytes = [IO.File]::ReadAllBytes($sourcePath)
    if ($bytes.Length -eq 0) { throw 'The staged weather catalog is empty.' }
    $stream = [IO.File]::Open($pendingPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush($true)
    } finally { $stream.Dispose() }
    if ((Get-FileHash -LiteralPath $pendingPath).Hash -ne (Get-FileHash -LiteralPath $sourcePath).Hash) {
        throw 'The staged weather catalog did not survive the copy intact.'
    }
    if ([IO.File]::Exists($destinationPath)) {
        [IO.File]::Replace($pendingPath, $destinationPath, $backupPath)
        [IO.File]::Delete($backupPath)
    } else {
        [IO.File]::Move($pendingPath, $destinationPath)
    }
} catch {
    # Keep any replacement backup for recovery if the filesystem reports failure.
    Write-Error "Weather catalog publication failed: $_. Recovery backup, if created: $backupPath"
    exit 1
} finally {
    if ([IO.File]::Exists($pendingPath)) { [IO.File]::Delete($pendingPath) }
}
