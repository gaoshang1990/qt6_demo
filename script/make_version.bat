REM Description: Generate version.h file

@echo off
setlocal enabledelayedexpansion

REM check if output path is provided
if "%~1"=="" (
    set "OUTPUT_PATH=%~dp0\"
) else (
    set "OUTPUT_PATH=%~1\"
)

REM get git commit count and hash
for /f %%i in ('git rev-list --count HEAD') do set COMMIT_COUNT=%%i
for /f %%i in ('git rev-parse --short HEAD') do set COMMIT_HASH=%%i

REM get build time, format: yyyy-MM-dd HH:mm:ss
REM powershell is used because %date%/%time% depend on the system locale
for /f "usebackq delims=" %%i in (`powershell -NoProfile -Command "Get-Date -Format 'yyyy-MM-dd HH:mm:ss'"`) do set "BUILD_TIME=%%i"
if not defined BUILD_TIME (
    echo WARNING: failed to get build time, BUILD_TIME will be empty
    set "BUILD_TIME=unknown"
)

REM calculate version numbers
set /a MAJOR=COMMIT_COUNT/1000
set /a MINOR=COMMIT_COUNT%%1000/100
set /a PATCH=COMMIT_COUNT%%100

REM generate version.h
(
echo #ifndef _VERSION_H___
echo #define _VERSION_H___
echo.
echo #define APP_VERSION      "%MAJOR%.%MINOR%.%PATCH%"
echo #define APP_FULL_VERSION "v%MAJOR%.%MINOR%.%PATCH%.%COMMIT_HASH%"
echo #define GIT_COMMIT_COUNT "%COMMIT_COUNT%"
echo #define GIT_COMMIT_HASH  "%COMMIT_HASH%"
echo #define BUILD_TIME       "%BUILD_TIME%"
echo.
echo #endif /* _VERSION_H___ */
) > "%OUTPUT_PATH%\version.h"

echo Version file generated successfully!
