@echo off
setlocal

pushd "%~dp0.."
if errorlevel 1 (
    echo [android] Cannot enter the repository root: "%~dp0.."
    exit /b 1
)

set "APK=build\android\android-build\qt6_demo.apk"
set "CACHE=build\android\CMakeCache.txt"

if not exist "%CACHE%" (
    echo [android] build\android is not configured.
    echo [android] Run the "cmake android" task first.
    popd
    exit /b 1
)

rem The cache must belong to this repo and must come from android_cmake.bat
rem (Ninja + Debug). Whole lines are compared with PowerShell: findstr does
rem substring matching and reads the UTF-8 cache with the OEM code page.
rem The comparison is per line but case insensitive, like Windows paths.
rem The paths travel through the environment, never inside the command text:
rem a repository path holding a quote would break out of the PowerShell
rem string and let the guard pass by accident.
set "REPO_FWD=%CD:\=/%"
set "CACHE_FILE=%CD%\build\android\CMakeCache.txt"
rem Must match android_cmake.bat (same two paths there). A cache built with
rem another NDK or another generator keeps absolute tool paths that cmake
rem will not refresh, so it is rejected here. Change both scripts together.
set "NDK_ROOT=D:\env\Android\SDK\ndk\26.1.10909125"
set "NINJA=C:\Qt\Tools\Ninja\ninja.exe"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$c = Get-Content -LiteralPath $env:CACHE_FILE -Encoding UTF8; $want = @(('CMAKE_HOME_DIRECTORY:INTERNAL=' + $env:REPO_FWD), 'CMAKE_BUILD_TYPE:STRING=Debug', 'CMAKE_GENERATOR:INTERNAL=Ninja', ('ANDROID_NDK_ROOT:UNINITIALIZED=' + $env:NDK_ROOT), ('CMAKE_MAKE_PROGRAM:UNINITIALIZED=' + $env:NINJA)); foreach ($w in $want) { if (-not ($c -contains $w)) { Write-Host ('[android] cache mismatch: ' + $w); exit 1 } }; exit 0"
if errorlevel 1 (
    echo [android] build\android was configured with other settings or belongs to another project.
    echo [android] Delete the build\android directory and run the "cmake android" task again.
    popd
    exit /b 1
)

cmake --build build\android --target qt6_demo_make_apk
if errorlevel 1 (
    echo [android] Build failed.
    popd
    exit /b 1
)

if not exist "%APK%" (
    echo [android] APK not found: "%APK%"
    popd
    exit /b 1
)

for %%I in ("%APK%") do echo [android] APK: %CD%\%APK% (%%~zI bytes)
popd
endlocal
