@echo off
setlocal

pushd "%~dp0.."

set "EXE_DIR=%CD%\build\win32\Release"
set "WINDEPLOYQT=C:\Qt\6.8.0\msvc2022_64\bin\windeployqt.exe"

if not exist "%WINDEPLOYQT%" (
    echo windeployqt not found: "%WINDEPLOYQT%"
    popd
    exit /b 1
)

set "FOUND="
for %%I in ("%EXE_DIR%\*.exe") do (
    set "FOUND=1"
    echo Deploying: %%~nxI
    "%WINDEPLOYQT%" --qmldir "%CD%\res\qml" "%%I" --release
    if errorlevel 1 (
        popd
        exit /b 1
    )
)

if not defined FOUND (
    echo No exe files found in Release directory
    popd
    exit /b 1
)

popd
endlocal

