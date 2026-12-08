@echo off
setlocal

set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" set "ISCC=C:\Program Files (x86)\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" set "ISCC=C:\Program Files\Inno Setup 6\ISCC.exe"

if not exist "%ISCC%" (
    echo [ERROR] Inno Setup compiler ISCC.exe was not found.
    pause
    exit /b 1
)

echo [INFO] Compiling installer with Inno Setup 6...
"%ISCC%" "%~dp0installer\installer.iss"

if %ERRORLEVEL% EQU 0 (
    echo.
    echo ===================================================
    echo [SUCCESS] Setup executable created at:
    echo %~dp0bin\WDC_Setup_v1.0.0.exe
    echo ===================================================
) else (
    echo.
    echo [ERROR] Inno Setup compilation failed!
)

endlocal
