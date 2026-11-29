@echo off
setlocal

pushd "%~dp0.."
if errorlevel 1 (
    echo [android] Cannot enter the repository root: "%~dp0.."
    exit /b 1
)

set "QT_CMAKE=C:\Qt\6.8.0\android_arm64_v8a\bin\qt-cmake.bat"
set "NINJA=C:\Qt\Tools\Ninja\ninja.exe"
set "ANDROID_SDK=D:\env\Android\SDK"
set "ANDROID_NDK=D:\env\Android\SDK\ndk\26.1.10909125"

if not exist "%QT_CMAKE%" (
    echo [android] qt-cmake not found: "%QT_CMAKE%"
    popd
    exit /b 1
)
if not exist "%NINJA%" (
    echo [android] ninja not found: "%NINJA%"
    popd
    exit /b 1
)
if not exist "%ANDROID_SDK%\platform-tools\adb.exe" (
    echo [android] Android SDK not found: "%ANDROID_SDK%"
    popd
    exit /b 1
)
if not exist "%ANDROID_NDK%\build\cmake\android.toolchain.cmake" (
    echo [android] Android NDK r26b not found: "%ANDROID_NDK%"
    echo [android] The Qt 6.8.0 android kit was built with NDK 26.1.10909125.
    popd
    exit /b 1
)

if not exist build\android mkdir build\android
pushd build\android
if errorlevel 1 (
    echo [android] Cannot enter build\android.
    popd
    popd
    exit /b 1
)

rem Debug build type lets Gradle sign the APK with the debug keystore,
rem so the result can be installed with adb without setting up a keystore.
call "%QT_CMAKE%" ..\.. ^
    -G Ninja ^
    -DCMAKE_BUILD_TYPE=Debug ^
    -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
    -DANDROID_SDK_ROOT="%ANDROID_SDK%" ^
    -DANDROID_NDK_ROOT="%ANDROID_NDK%"
if errorlevel 1 (
    echo [android] Configure failed.
    popd
    popd
    exit /b 1
)

echo [android] Configure completed: %CD%
popd
popd
endlocal
