@echo off
rem Records how smoothly the game runs and packs it with system details for a GitHub issue.
rem No ROM, save or file path goes into the archive.
cd /d "%~dp0"
set "GAME=smb3.exe"
if not exist "%GAME%" set "GAME=build\Release\smb3.exe"
set "OUT=%TEMP%\smb3-diagnostics"
if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%"
echo Play for a minute or two, including the part that feels slow, then close the game.
set "CYC_PACING_LOG=%OUT%\pacing.txt"
start "" /wait "%GAME%" %*
set "CYC_PACING_LOG="
rem BatteryStatus 1 = on battery, 2 = plugged in.
rem Power mode overlay: ded574b5... best performance, 961cc777... best power efficiency, absent or 0000... balanced.
(
    powershell -NoProfile -Command "Get-CimInstance Win32_OperatingSystem | Format-List Caption,Version; Get-CimInstance Win32_Processor | Format-List Name,MaxClockSpeed; Get-CimInstance Win32_VideoController | Format-List Name,DriverVersion,CurrentHorizontalResolution,CurrentVerticalResolution,CurrentRefreshRate; Get-CimInstance Win32_Battery | Format-List BatteryStatus,EstimatedChargeRemaining; (Get-Item $env:GAME).VersionInfo | Format-List ProductVersion"
    powercfg /getactivescheme
    reg query HKLM\SYSTEM\CurrentControlSet\Control\Power\User\PowerSchemes
    findstr /b "VSync WindowScale Fullscreen IntegerScale ViewMode PresentationAspect Remastered Synthesis" config.ini
) > "%OUT%\system.txt" 2>&1
powershell -NoProfile -Command "Compress-Archive -Force -Path (Join-Path $env:OUT '*') -DestinationPath smb3-diagnostics.zip"
rmdir /s /q "%OUT%"
echo.
echo Attach smb3-diagnostics.zip from this folder to your issue on GitHub.
pause
