#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Only the system app supplied by this ramdisk may receive the grant.
PATH=/system/bin:/system/xbin:/vendor/bin
PKG=dev.rtx.batteryguard
PERM=android.permission.WRITE_SECURE_SETTINGS

granted() {
    timeout 2 dumpsys package "$PKG" 2>/dev/null | grep -Fq "$PERM: granted=true"
}

i=0
while [ "$i" -lt 12 ]; do
    case "$(timeout 2 pm path --user 0 "$PKG" 2>/dev/null)" in
        package:/system_ext/app/RtxBatteryGuard/RtxBatteryGuard.apk|\
        package:/system/system_ext/app/RtxBatteryGuard/RtxBatteryGuard.apk)
            if granted; then
                setprop rtx.batteryguard.grant already-granted
                exit 0
            fi
            if timeout 2 pm grant --user 0 "$PKG" "$PERM" >/dev/null 2>&1 && granted; then
                setprop rtx.batteryguard.grant granted
                exit 0
            fi
            ;;
        '') ;;  # PackageManager may still be starting.
        *) setprop rtx.batteryguard.grant unexpected-path; exit 1 ;;
    esac
    i=$((i + 1))
    [ "$i" -lt 12 ] && sleep 1
done
setprop rtx.batteryguard.grant failed
exit 1
