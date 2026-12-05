param(
    [string]$Abi = "arm64-v8a",
    [string]$BuildType = "Release",
    [int]$ApiLevel = 26,
    [string]$NdkPath = ""
)

$ErrorActionPreference = "Stop"

if (-not $NdkPath) {
    if ($env:ANDROID_NDK_HOME -and (Test-Path $env:ANDROID_NDK_HOME)) {
        $NdkPath = $env:ANDROID_NDK_HOME
    } else {
        $ndkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk\ndk"
        if (Test-Path $ndkRoot) {
            $latest = Get-ChildItem $ndkRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1
            if ($latest) { $NdkPath = $latest.FullName }
        }
    }
}

if (-not $NdkPath -or -not (Test-Path (Join-Path $NdkPath "build\cmake\android.toolchain.cmake"))) {
    throw "Android NDK not found. Set ANDROID_NDK_HOME or pass -NdkPath <path>."
}

$toolchain = Join-Path $NdkPath "build\cmake\android.toolchain.cmake"
$buildDir = Join-Path $PSScriptRoot "build-android\$Abi"

Write-Host "Building SickoMenu for Android ($Abi, API $ApiLevel, $BuildType)..." -ForegroundColor Cyan
Write-Host "Using NDK: $NdkPath" -ForegroundColor DarkGray

cmake -S $PSScriptRoot -B $buildDir -G Ninja `
    -DCMAKE_TOOLCHAIN_FILE="$toolchain" `
    -DANDROID_ABI="$Abi" `
    -DANDROID_PLATFORM="android-$ApiLevel" `
    -DANDROID_STL=c++_static `
    -DCMAKE_BUILD_TYPE="$BuildType"

cmake --build $buildDir --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$soPath = Join-Path $buildDir "libSickoMenu.so"
if (Test-Path $soPath) {
    if ($BuildType -eq "Release") {
        $stripExe = Join-Path $NdkPath "toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe"
        if (Test-Path $stripExe) {
            & $stripExe --strip-unneeded $soPath
        }
    }
    $sizeMb = [Math]::Round((Get-Item $soPath).Length / 1MB, 2)
    Write-Host "`nBuild succeeded: $soPath ($sizeMb MB)" -ForegroundColor Green
}
