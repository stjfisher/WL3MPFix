# WL3MPFix log collector: gathers everything needed for a bug report into one zip on your Desktop.
# Run it with CollectLogs.bat (double-click). Every player in the session should send their zip.
# The logs can contain your Windows user name (in file paths) and Steam/player names.
param([string]$OutDir = [Environment]::GetFolderPath('Desktop'))

$ErrorActionPreference = 'Continue'
$game = $PSScriptRoot
if (-not (Test-Path (Join-Path $game 'WL3.exe'))) {
    $game = 'C:\Program Files (x86)\Steam\steamapps\common\Wasteland 3'
}
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$work = Join-Path $env:TEMP "WL3MPFix-logs-$stamp"
New-Item -ItemType Directory -Force -Path $work | Out-Null
$report = New-Object System.Collections.Generic.List[string]
$maxBytes = 200MB

function Grab([string]$path, [string]$name) {
    if (Test-Path -LiteralPath $path) {
        $item = Get-Item -LiteralPath $path
        if ($item.Length -gt $maxBytes) { $report.Add("skipped $name (too large: $($item.Length) bytes)"); return }
        Copy-Item -LiteralPath $path -Destination (Join-Path $work $name) -Force
        $report.Add("ok      $name")
    } else {
        $report.Add("missing $name")
    }
}

# The mod's own files, next to WL3.exe.
Grab (Join-Path $game 'WL3MPFix.log') 'WL3MPFix.log'
Grab (Join-Path $game 'WL3MPFix-prev.log') 'WL3MPFix-prev.log'
Grab (Join-Path $game 'WL3MPFix.ini') 'WL3MPFix.ini'
Grab (Join-Path $game 'WL3MPFix.players.ini') 'WL3MPFix.players.ini'

# Unity's logs (current and previous session).
$unity = Join-Path $env:USERPROFILE 'AppData\LocalLow\InxileEntertainment\Wasteland 3'
Grab (Join-Path $unity 'Player.log') 'Player.log'
Grab (Join-Path $unity 'Player-prev.log') 'Player-prev.log'

# The two newest Unity crash reports, if the game crashed (error.log + crash.dmp).
$crashRoot = Join-Path $env:TEMP 'InxileEntertainment\Wasteland 3\Crashes'
if (Test-Path -LiteralPath $crashRoot) {
    $crashes = Get-ChildItem -LiteralPath $crashRoot -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First 2
    foreach ($c in $crashes) {
        $dest = Join-Path $work ("crash-" + $c.Name)
        New-Item -ItemType Directory -Force -Path $dest | Out-Null
        foreach ($f in Get-ChildItem -LiteralPath $c.FullName -File) {
            if ($f.Length -le $maxBytes) { Copy-Item -LiteralPath $f.FullName -Destination $dest }
        }
        $report.Add("ok      crash report $($c.Name) ($($c.LastWriteTime))")
    }
} else {
    $report.Add("none    no Unity crash reports")
}

# Versions, so we know exactly which mod and game build were running.
$info = New-Object System.Collections.Generic.List[string]
$info.Add("collected: $(Get-Date -Format o)")
$info.Add("game folder: $game")
# The mod is winhttp.dll from 2.0.1 (version.dll before), so both names are listed: two copies show up here.
foreach ($f in @('winhttp.dll', 'version.dll', 'GameAssembly.dll', 'UnityPlayer.dll')) {
    $p = Join-Path $game $f
    if (Test-Path -LiteralPath $p) {
        $h = (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash
        $info.Add("$f SHA256: $h  ($((Get-Item -LiteralPath $p).Length) bytes, modified $((Get-Item -LiteralPath $p).LastWriteTime))")
    } else {
        $info.Add("${f}: missing")
    }
}
$info.Add("windows: $([Environment]::OSVersion.VersionString)")
try {
    $cv = Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' -ErrorAction Stop
    $info.Add("windows build: $($cv.CurrentBuild).$($cv.UBR) $($cv.DisplayVersion)")
} catch { }
$info.Add("")
$info.Add("files:")
$info.AddRange($report)
$info | Out-File -FilePath (Join-Path $work 'info.txt') -Encoding utf8

if (-not (Test-Path -LiteralPath $OutDir)) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }
$zip = Join-Path $OutDir "WL3MPFix-logs-$stamp.zip"
Compress-Archive -Path (Join-Path $work '*') -DestinationPath $zip -Force
Remove-Item -LiteralPath $work -Recurse -Force

$report | ForEach-Object { Write-Host $_ }
Write-Host ""
Write-Host "Created $zip"
Write-Host "Send this file (from every player in the session) with a short description of what happened."
