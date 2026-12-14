#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: at every WSL start (hyos990-out-mount.service), asks Windows to mount the kept ext4 out/
# disk at /mnt/wsl/hyos-out. A `wsl --mount` needs administrator rights and does not survive a WSL
# restart (a usbipd-win attach can restart it), so this runs the Task Scheduler task that
# modules/windows/mount-out/mount_out_disk.bat /install creates ("HyOS990 out disk", highest
# privileges); running an existing task needs no elevation. Without that task it does nothing.
# By At30c, GPL-3.0-or-later.
name=hyos-out
task='HyOS990 out disk'
schtasks=/mnt/c/Windows/System32/schtasks.exe

mountpoint -q "/mnt/wsl/$name" && exit 0
[ -x "$schtasks" ] || exit 0
"$schtasks" /query /tn "$task" > /dev/null 2>&1 || exit 0
"$schtasks" /run /tn "$task" > /dev/null 2>&1 || { echo "could not run the task \"$task\"" >&2; exit 0; }
i=0
while [ $i -lt 90 ]; do
    if mountpoint -q "/mnt/wsl/$name"; then
        echo "out disk mounted at /mnt/wsl/$name"
        exit 0
    fi
    sleep 1
    i=$((i + 1))
done
echo "the task \"$task\" ran, but /mnt/wsl/$name is still not mounted" >&2
exit 0
