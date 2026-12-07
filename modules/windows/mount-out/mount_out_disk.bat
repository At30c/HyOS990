@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem HyOS990: mounts the ext4 out/ disk (a second internal disk kept from the Linux machine) in WSL 2
rem at /mnt/wsl/hyos-out, so ~/Git/HyOS990/out can be a link to it (docs/windows-wsl2.md).
rem By At30c, GPL-3.0-or-later.
rem
rem Usage (asks for administrator rights by itself):
rem   mount_out_disk.bat "DISK MODEL"             mount now (the model as Get-Disk shows it, or a part of it)
rem   mount_out_disk.bat "DISK MODEL" /install    copy this file to %LOCALAPPDATA%\HyOS990 and mount the
rem                                               disk at every log-on (Task Scheduler, highest privileges)
rem   mount_out_disk.bat /uninstall               remove that task
rem The disk is found by model, not by number: the PHYSICALDRIVE number can change between boots.
rem Never let Windows "initialize" this disk in Disk Management: it does not read ext4 and would
rem treat it as empty.
setlocal EnableExtensions
set "TASK=HyOS990 out disk"
set "NAME=hyos-out"
set "DISTRO=HyOS990"
set "MODEL="
set "ACTION=mount"
set "QUIET="
:args
if "%~1"=="" goto argsdone
if /i "%~1"=="/install" (set "ACTION=install") else if /i "%~1"=="/uninstall" (set "ACTION=uninstall") else if /i "%~1"=="/quiet" (set "QUIET=1") else set "MODEL=%~1"
shift
goto args
:argsdone

rem Administrator rights: wsl --mount and schtasks /rl highest need them.
net session >nul 2>&1
if errorlevel 1 (
    if "%~1"=="" (
        powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    ) else (
        powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -ArgumentList '%*' -Verb RunAs"
    )
    exit /b
)

if "%ACTION%"=="uninstall" (
    schtasks /delete /tn "%TASK%" /f
    goto end
)
if "%MODEL%"=="" (
    echo Error: give the disk model, for example: %~nx0 "KINGSTON SA400S37240G"
    echo Disks seen by Windows:
    powershell -NoProfile -Command "Get-Disk | Format-Table Number,FriendlyName,Size,PartitionStyle -AutoSize"
    goto fail
)

if "%ACTION%"=="install" (
    if not exist "%LOCALAPPDATA%\HyOS990" mkdir "%LOCALAPPDATA%\HyOS990"
    copy /y "%~f0" "%LOCALAPPDATA%\HyOS990\mount_out_disk.bat" >nul || goto fail
    schtasks /create /tn "%TASK%" /sc onlogon /rl highest /f /tr "\"%LOCALAPPDATA%\HyOS990\mount_out_disk.bat\" \"%MODEL%\" /quiet" || goto fail
    echo Task "%TASK%" created: the disk is mounted at every log-on.
)

rem Already mounted (by the task, or an earlier run)?
wsl.exe -d %DISTRO% -u root -e mountpoint -q /mnt/wsl/%NAME% >nul 2>&1
if not errorlevel 1 (
    echo The out disk is already mounted at /mnt/wsl/%NAME%.
    goto end
)

set "NUM="
for /f "usebackq delims=" %%N in (`powershell -NoProfile -Command "$d = @(Get-Disk | Where-Object FriendlyName -like '*%MODEL%*'); if ($d.Count -eq 1) { $d[0].Number }"`) do set "NUM=%%N"
if "%NUM%"=="" (
    echo Error: no single disk matches "%MODEL%". Disks seen by Windows:
    powershell -NoProfile -Command "Get-Disk | Format-Table Number,FriendlyName,Size,PartitionStyle -AutoSize"
    goto fail
)
echo Mounting disk %NUM% ^(%MODEL%^), partition 1, ext4, at /mnt/wsl/%NAME%...
wsl.exe --mount \\.\PHYSICALDRIVE%NUM% --partition 1 --type ext4 --name %NAME% || goto fail
echo Done: /mnt/wsl/%NAME%
goto end

:fail
if not defined QUIET pause
exit /b 1
:end
if not defined QUIET pause
exit /b 0
