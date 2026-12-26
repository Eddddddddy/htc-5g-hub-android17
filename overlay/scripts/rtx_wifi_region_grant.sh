#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# RTX v12: bounded, non-blocking grant of WRITE_SECURE_SETTINGS to the
# ramdisk-injected system app dev.rtx.wifiregion.
# Safety gate: pm must resolve the package EXACTLY to the injected APK path.
# Nothing is granted while the path is missing or different; permission is
# rechecked after pm grant and only root scripts call this at boot_completed.
PATH=/system/bin:/system/xbin:/vendor/bin
PKG=dev.rtx.wifiregion
PERM=android.permission.WRITE_SECURE_SETTINGS
TARGET=/system/system_ext/app/RtxWifiRegion/RtxWifiRegion.apk
EXPECT="package:$TARGET"
PROP=rtx.wifiregion.grant

i=0
last_rc=1
last_path=
while [ "$i" -lt 12 ]; do
    last_path=$(/system/bin/pm path --user 0 "$PKG" 2>/dev/null | /system/bin/tr -d '\r')
    if [ "$last_path" != "$EXPECT" ]; then
        /system/bin/setprop "$PROP" path-pending
    else
        dump=$(/system/bin/dumpsys package "$PKG" 2>/dev/null)
        if printf '%s\n' "$dump" | /system/bin/grep -q "$PERM: granted=true"; then
            /system/bin/setprop "$PROP" already-granted
            exit 0
        fi
        /system/bin/pm grant "$PKG" "$PERM" >/dev/null 2>&1
        last_rc=$?
        if [ "$last_rc" -eq 0 ]; then
            dump=$(/system/bin/dumpsys package "$PKG" 2>/dev/null)
            if printf '%s\n' "$dump" | /system/bin/grep -q "$PERM: granted=true"; then
                /system/bin/setprop "$PROP" granted
                exit 0
            fi
        fi
    fi
    i=$((i + 1))
    [ "$i" -lt 12 ] && /system/bin/sleep 1
done
if [ "$last_path" != "$EXPECT" ]; then
    /system/bin/setprop "$PROP" path-mismatch
else
    /system/bin/setprop "$PROP" "failed-rc=$last_rc"
fi
exit 0
