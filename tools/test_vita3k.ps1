param(
    [int]$Seconds = 20,
    [string]$Vpk = "f:\msys64\home\Akira\sh4vita-main\build\sh4.vpk",
    [string]$AppDir = "l:\3K\ux0\app\SILH00004",
    [string]$LogPath = "l:\3K\ux0\data\sh4\sh4log.txt",
    [string]$Vita3K = "E:\GAMES BACKUPS\CONSOLE\SONY\VITA\pc tools\VITA3k\Vita3K.exe",
    [string]$TitleId = "SILH00004"
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem

if (Test-Path $LogPath) { Remove-Item $LogPath -Force }
$zip = [System.IO.Compression.ZipFile]::OpenRead($Vpk)
foreach ($e in $zip.Entries) {
    if ($e.FullName.EndsWith("/")) { continue }
    $dst = Join-Path $AppDir $e.FullName
    New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
    [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, $dst, $true)
}
$zip.Dispose()
Write-Output "Deployed $Vpk -> $AppDir"

$p = Start-Process -FilePath $Vita3K -ArgumentList "-r", $TitleId -WorkingDirectory (Split-Path $Vita3K) -PassThru
Start-Sleep -Seconds $Seconds
if (-not $p.HasExited) {
    $null = $p.CloseMainWindow()
    Start-Sleep -Seconds 2
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Write-Output "Vita3K ran cleanly for ${Seconds}s (closed)"
} else {
    Write-Output ("Vita3K exited early with code " + $p.ExitCode)
}

if (Test-Path $LogPath) {
    $lines = Get-Content $LogPath
    Write-Output ("Log lines: " + $lines.Count)
    $lines | Select-String -Pattern "FATAL|ERROR|gxm-cg|gxm-stats|gxm-tex|gxm-drop|audio|CreateDevice|game loaded" | ForEach-Object { $_.Line }
} else {
    Write-Output "No log file created at $LogPath"
}
