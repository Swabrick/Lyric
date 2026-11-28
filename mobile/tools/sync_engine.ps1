# Rebuilds liblyric_engine.so for Android arm64 and copies it into the Flutter app.
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

Push-Location (Join-Path $repo 'mobile\core')
try {
    cmake --build --preset android-arm64-release --target lyric_engine
    if ($LASTEXITCODE -ne 0) { throw 'Engine build failed' }
} finally {
    Pop-Location
}

$dest = Join-Path $repo 'mobile\app\android\app\src\main\jniLibs\arm64-v8a'
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item (Join-Path $repo 'build\mobile\android-arm64-release\liblyric_engine.so') $dest -Force
Write-Host "Engine library copied to $dest"
