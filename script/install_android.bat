@echo off
setlocal

pushd "%~dp0.."
if errorlevel 1 (
    echo [android] Cannot enter the repository root: "%~dp0.."
    exit /b 1
)

set "ADB=D:\env\Android\SDK\platform-tools\adb.exe"
set "APK=build\android\android-build\qt6_demo.apk"
rem Qt 6.8 default applicationId for target qt6_demo. "adb install -r" only
rem replaces an APK signed with the same key; otherwise uninstall first.
set "PKG=org.qtproject.example.qt6_demo"
set "DEVICES_LOG=build\android\adb_devices.log"
set "DEVICES_ERR=build\android\adb_devices.err"
set "INSTALL_LOG=build\android\adb_install.log"

if not exist "%ADB%" (
    echo [android] adb not found: "%ADB%"
    popd
    exit /b 1
)
if not exist "%APK%" (
    echo [android] APK not found: "%APK%"
    echo [android] Run the "build android" task first.
    popd
    exit /b 1
)

rem adb devices is captured first: its own failure (daemon cannot start,
rem server version mismatch) must not be reported as "no device".
rem stderr goes to its own file: on a cold start adb prints the daemon
rem notices there, and they would otherwise push the device table header
rem out of the first line.
"%ADB%" devices > "%DEVICES_LOG%" 2> "%DEVICES_ERR%"
if errorlevel 1 (
    echo [android] "adb devices" failed:
    type "%DEVICES_ERR%"
    type "%DEVICES_LOG%"
    popd
    exit /b 1
)

rem Only the first token of the state column is used, and the state is
rem classified with findstr on the log. The raw adb state text never
rem enters the command text: a state holding a bracket would break the
rem cmd parser inside a parenthesised block.
set "COUNT=0"
set "ENTRIES=0"
for /f "usebackq skip=1 tokens=1,2" %%A in ("%DEVICES_LOG%") do (
    set /a ENTRIES+=1
    if "%%B"=="device" set /a COUNT+=1
)

set "STATE="
findstr /c:"unauthorized" "%DEVICES_LOG%" >nul
if not errorlevel 1 set "STATE=unauthorized"
findstr /c:"authorizing" "%DEVICES_LOG%" >nul
if not errorlevel 1 set "STATE=authorizing"
findstr /c:"offline" "%DEVICES_LOG%" >nul
if not errorlevel 1 set "STATE=offline"
findstr /c:"no permissions" "%DEVICES_LOG%" >nul
if not errorlevel 1 set "STATE=no permissions"

if "%COUNT%"=="0" (
    if "%ENTRIES%"=="0" (
        echo [android] No device connected. Check "adb devices -l" and USB debugging.
    ) else if "%STATE%"=="unauthorized" (
        echo [android] Device is connected but not authorized.
        echo [android] Accept the USB debugging prompt on the device, then run again.
    ) else if "%STATE%"=="authorizing" (
        echo [android] Device is still authorizing. Accept the prompt on the device.
    ) else if "%STATE%"=="offline" (
        echo [android] Device is offline. Reconnect the cable or run adb kill-server.
    ) else if "%STATE%"=="no permissions" (
        echo [android] No USB permission for this device.
        echo [android] Add the user to the plugdev group on the host and replug.
    ) else (
        echo [android] No usable device. The device list is:
        type "%DEVICES_LOG%"
    )
    popd
    exit /b 1
)

if %COUNT% GTR 1 (
    echo [android] %COUNT% devices connected; adb install needs exactly one target.
    echo [android] Disconnect the others or install manually with: "%ADB%" -s SERIAL install -r "%APK%"
    popd
    exit /b 1
)

if %ENTRIES% GTR 1 (
    echo [android] %ENTRIES% devices are connected but only one is usable.
    echo [android] adb install still needs one target, use: "%ADB%" -s SERIAL install -r "%APK%"
)

"%ADB%" install -r "%APK%" > "%INSTALL_LOG%" 2>&1
set "RC=%ERRORLEVEL%"
type "%INSTALL_LOG%"
if not "%RC%"=="0" (
    findstr /c:"INSTALL_FAILED_UPDATE_INCOMPATIBLE" "%INSTALL_LOG%" >nul
    if not errorlevel 1 (
        echo [android] The device already has this package signed with another key.
        echo [android] Uninstall it first: "%ADB%" uninstall %PKG%
    )
    findstr /c:"INSTALL_FAILED_VERSION_DOWNGRADE" "%INSTALL_LOG%" >nul
    if not errorlevel 1 (
        echo [android] The installed package is newer than this build.
        echo [android] Uninstall it first: "%ADB%" uninstall %PKG%
    )
    findstr /c:"INSTALL_PARSE_FAILED_NO_CERTIFICATES" "%INSTALL_LOG%" >nul
    if not errorlevel 1 (
        echo [android] The APK is not signed. Build the Debug configuration to get a signed APK.
    )
    echo [android] adb install failed.
    popd
    exit /b 1
)

echo [android] Installed: %APK%
popd
endlocal
