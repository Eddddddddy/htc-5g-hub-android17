#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# RTX charge protection for the Battery Guard settings page.
#
# Defaults (Settings.Global values; written by the RtxBatteryGuard settings UI):
#   rtx_charge_limit       70  (legal 50..100; 0 or 100 = unlimited, no maintenance)
#   rtx_charge_maint_days  14  (0/7/14/30; 0 disables periodic full-charge calibration)
#   rtx_charge_maint_now   0   (1 = request a single full-charge maintenance; 0 = cancel/reset)
# If rtx_charge_limit is unset/empty, fall back to persist.rtx.charge_limit, then 70.
#
# Audit state (read by the APK and shell):
#   setprop rtx.charge.state "<mode>:lim=<L>:res=<R>:pt=<0|1>:cap=<C>:chg=<0|1>:maint=<0|1>:last=<EPOCH>:days=<D>"
# mode is exactly one of: hold charge idle disabled maint error.
#
# Charger control (HTC battery driver): /sys/class/power_supply/battery/charger_control
#   0 = STOP_CHARGER (05xx user reason, keeps external power pass-through)
#   1 = ENABLE_CHARGER
# Readback: battery/battery_charging_enabled. Generic battery_charging_enabled,
# charging_enabled and charge_control_limit are read-only (0444) on this kernel.
#
# To detect configuration changes, each idle iteration stats
# /data/system/users/0/settings_global.xml (mtime+inode); the three Settings.Global
# keys are queried only at start or after that file changes (the daemon's own
# maintenance request writes also refresh the cache). No wakelock; low CPU/IO
# priority; charger_control is written only on transitions (or a backed-off
# mismatch self-heal). The loop also keeps the v9 vm.swappiness=120 guard.

PATH=/system/bin:/system/xbin:/vendor/bin
BATT=/sys/class/power_supply/battery
CTRLF=$BATT/charger_control
CHGF=$BATT/battery_charging_enabled
CAPF=$BATT/capacity
STATUSF=$BATT/status
DONEF=$BATT/charge_done
USBF=/sys/class/power_supply/usb/online
ACF=/sys/class/power_supply/ac/online

SETTINGS_XML=/data/system/users/0/settings_global.xml
LAST_DIR=/data/misc/rtx_battery
LAST_FILE=$LAST_DIR/last_full_epoch

DEFAULT_LIMIT=70
DEFAULT_DAYS=14
SYNCED_EPOCH=1700000000
FULL_DWELL_S=600
LOOP_SLEEP=4

renice -n 19 -p $$ >/dev/null 2>&1 || true
ionice -c 3 -n 7 -p $$ >/dev/null 2>&1 || true

# Let vendor post-boot services finish and SettingsProvider/data be ready.
sleep 3

mkdir -p "$LAST_DIR" 2>/dev/null || true
chmod 0755 "$LAST_DIR" 2>/dev/null || true

# Android mksh can wrap even a ten-digit timestamp back into a plausible
# positive year. Compare the prefix and final digit before any conversion.
valid_epoch() {
    case "$1" in
        ''|*[!0-9]*|0*) return 1 ;;
    esac
    [ "${#1}" -eq 10 ] || return 1
    prefix=${1%?}
    [ "$prefix" -lt 214748364 ] || {
        [ "$prefix" -eq 214748364 ] && [ "${1#"$prefix"}" -le 7 ]
    } || return 1
    [ "$1" -gt "$SYNCED_EPOCH" ]
}

last=0
if [ -r "$LAST_FILE" ]; then
    last_raw=
    read -r last_raw < "$LAST_FILE" 2>/dev/null
    if valid_epoch "$last_raw"; then last=$last_raw; fi
fi

save_last() {
    printf '%s\n' "$1" > "$LAST_FILE" 2>/dev/null || true
    chmod 0644 "$LAST_FILE" 2>/dev/null || true
}

get_global() {
    /system/bin/settings get global "$1" 2>/dev/null | /system/bin/head -n 1 | /system/bin/tr -d '\r '
}

read_config() {
    cfg_l=$(get_global rtx_charge_limit)
    if [ -z "$cfg_l" ] || [ "$cfg_l" = "null" ]; then
        cfg_l=$(getprop persist.rtx.charge_limit 2>/dev/null)
    fi
    case "$cfg_l" in
        0|[5-9][0-9]|100) limit=$cfg_l ;;
        *) limit=$DEFAULT_LIMIT ;;
    esac

    cfg_d=$(get_global rtx_charge_maint_days)
    case "$cfg_d" in
        0|7|14|30) maint_days=$cfg_d ;;
        *) maint_days=$DEFAULT_DAYS ;;
    esac

    cfg_n=$(get_global rtx_charge_maint_now)
    case "$cfg_n" in
        0|1) cfg_maint_now=$cfg_n ;;
        *) cfg_maint_now=0 ;;
    esac
}

put_maint_now() {
    /system/bin/settings put global rtx_charge_maint_now "$1" >/dev/null 2>&1 || true
    cfg_maint_now=$1
    cfg_sig=""
}

limit=$DEFAULT_LIMIT
maint_days=$DEFAULT_DAYS
cfg_maint_now=0
cfg_sig=""

hold=0
maint=0
maint_origin=manual
cap100_since=0
cap_prev=0
last_ctrl=""
last_write_at=0
last_state=""

while :; do
    now=$(/system/bin/date +%s 2>/dev/null)
    valid_epoch "$now" || now=0

    # v9 swappiness drift guard (vendor power modes can write back 190).
    sw_now=$(cat /proc/sys/vm/swappiness 2>/dev/null)
    if [ "$sw_now" != "120" ]; then
        echo 120 > /proc/sys/vm/swappiness 2>/dev/null
    fi

    # Read keys on startup and when SettingsProvider replaces its XML.
    sig=$(/system/bin/stat -c '%Y:%i' "$SETTINGS_XML" 2>/dev/null)
    [ -z "$sig" ] && sig=missing
    if [ "$sig" != "$cfg_sig" ]; then
        read_config
        cfg_sig=$sig
    fi

    # First ever start (or a zero/corrupt record) seeds the 14-day clock once the
    # wall clock is sane, so a fresh device never immediately forces a full charge.
    if [ "$now" -gt "$SYNCED_EPOCH" ] && { [ "$last" -le 0 ] || [ "$last" -gt "$now" ]; }; then
        last=$now
        save_last "$last"
    fi

    cap_raw=$(cat "$CAPF" 2>/dev/null)
    capvalid=1
    case "$cap_raw" in
        [0-9]|[1-9][0-9]|100) cap=$cap_raw ;;
        *) capvalid=0; cap=$cap_prev ;;
    esac

    status=$(cat "$STATUSF" 2>/dev/null)
    charge_done=0
    if [ -r "$DONEF" ]; then
        cd_raw=$(cat "$DONEF" 2>/dev/null)
        [ "$cd_raw" = "1" ] && charge_done=1
    fi
    usb=0
    ac=0
    if [ -r "$USBF" ]; then read usb < "$USBF" 2>/dev/null; fi
    if [ -r "$ACF" ]; then read ac < "$ACF" 2>/dev/null; fi
    ext=0
    [ "$usb" = "1" ] && ext=1
    [ "$ac" = "1" ] && ext=1
    pt=$ext

    actual=$(cat "$CHGF" 2>/dev/null)
    case "$actual" in
        0|1) ;;
        *) actual=unknown ;;
    esac

    if [ "$capvalid" -ne 1 ]; then
        mode=error
        res_err=$((limit - 5))
        [ "$res_err" -lt 0 ] && res_err=0
        st="error:lim=$limit:res=$res_err:pt=$pt:cap=$cap_prev:chg=$actual:maint=$maint:last=$last:days=$maint_days"
        if [ "$st" != "$last_state" ]; then
            setprop rtx.charge.state "$st" 2>/dev/null || true
            last_state=$st
        fi
        sleep "$LOOP_SLEEP"
        continue
    fi
    cap_prev=$cap

    due=0
    if [ "$maint_days" -gt 0 ] && [ "$now" -gt "$SYNCED_EPOCH" ] && \
       [ "$last" -gt "$SYNCED_EPOCH" ] && \
       [ $((now - last)) -ge $((maint_days * 86400)) ]; then
        due=1
    fi

    mode=
    desired=1
    lim_field=$limit
    res_field=0
    maint_field=0

    # ---- maintenance state machine (already in maint at start of this tick) ----
    if [ "$maint" -eq 1 ]; then
        if [ "$limit" -le 0 ] || [ "$limit" -ge 100 ]; then
            # Unlimited setting supersedes maintenance; clear any request latch.
            if [ "$cfg_maint_now" = "1" ]; then put_maint_now 0; fi
            [ "$maint_origin" = "auto" ] && [ "$now" -gt "$SYNCED_EPOCH" ] && { last=$now; save_last "$last"; due=0; }
            maint=0
            maint_origin=manual
            cap100_since=0
        elif [ "$cfg_maint_now" != "1" ]; then
            # User cancelled (1 -> 0). For automatic periodic maintenance postpone
            # the next cycle by stamping the cancel time; manual cancel leaves the
            # real last-completed timestamp untouched.
            if [ "$maint_origin" = "auto" ] && [ "$now" -gt "$SYNCED_EPOCH" ]; then
                last=$now
                save_last "$last"
                due=0
            fi
            maint=0
            maint_origin=manual
            cap100_since=0
        else
            done_now=0
            if [ "$cap" -ge 100 ]; then
                if [ "$status" = "Full" ] || [ "$charge_done" -eq 1 ]; then
                    done_now=1
                elif [ "$cap100_since" -gt 0 ] && [ $((now - cap100_since)) -ge "$FULL_DWELL_S" ]; then
                    done_now=1
                fi
            fi
            if [ "$done_now" -eq 1 ]; then
                # Calibration complete: record last_full_epoch, reset the UI latch,
                # exit maintenance and return to the normal limit (charger_control=0).
                if [ "$now" -gt "$SYNCED_EPOCH" ]; then
                    last=$now
                else
                    last=0
                fi
                save_last "$last"
                due=0
                maint=0
                maint_origin=manual
                cap100_since=0
                put_maint_now 0
                hold=1
            fi
        fi
    fi

    # ---- start maintenance on request or when the periodic deadline is due ----
    if [ "$maint" -ne 1 ]; then
        if [ "$limit" -gt 0 ] && [ "$limit" -lt 100 ]; then
            if [ "$cfg_maint_now" = "1" ] || [ "$due" -eq 1 ]; then
                maint=1
                if [ "$due" -eq 1 ]; then
                    maint_origin=auto
                else
                    maint_origin=manual
                fi
                cap100_since=0
                if [ "$cfg_maint_now" != "1" ]; then
                    # Automatic maintenance exposes a 1 on the UI latch so the
                    # settings page can cancel it by writing 0.
                    put_maint_now 1
                fi
            fi
        else
            # Unlimited: nothing to maintain; clear a stale request latch.
            if [ "$cfg_maint_now" = "1" ]; then
                put_maint_now 0
            fi
            maint=0
            maint_origin=manual
            cap100_since=0
        fi
    fi

    # ---- select mode and charger command ----
    if [ "$maint" -eq 1 ]; then
        mode=maint
        desired=1
        lim_field=100
        res_field=100
        maint_field=1
        if [ "$cap" -ge 100 ]; then
            [ "$cap100_since" -eq 0 ] && cap100_since=$now
        else
            cap100_since=0
        fi
    else
        cap100_since=0
        maint_field=0
        if [ "$limit" -le 0 ] || [ "$limit" -ge 100 ]; then
            mode=disabled
            desired=1
            hold=0
            lim_field=$limit
            res_field=$limit
        elif [ "$ext" -ne 1 ]; then
            mode=idle
            desired=1
            hold=0
            lim_field=$limit
            res_field=$((limit - 5))
            [ "$res_field" -lt 1 ] && res_field=1
            pt=0
        else
            res_field=$((limit - 5))
            [ "$res_field" -lt 1 ] && res_field=1
            if [ "$hold" -eq 1 ]; then
                if [ "$cap" -le "$res_field" ]; then
                    hold=0
                fi
            else
                if [ "$cap" -ge "$limit" ]; then
                    hold=1
                fi
            fi
            lim_field=$limit
            if [ "$hold" -eq 1 ]; then
                mode=hold
                desired=0
            else
                mode=charge
                desired=1
            fi
        fi
    fi

    # ---- sysfs control writes only on transitions; self-heal mismatch slowly ----
    if [ "$desired" != "$last_ctrl" ] || { [ "$actual" != "$desired" ] && [ $((now - last_write_at)) -ge 30 ]; }; then
        echo "$desired" > "$CTRLF" 2>/dev/null || true
        last_ctrl=$desired
        last_write_at=$now
        i=0
        while [ "$i" -lt 6 ]; do
            actual=$(cat "$CHGF" 2>/dev/null)
            [ "$actual" = "$desired" ] && break
            sleep 0.2
            i=$((i + 1))
        done
        case "$actual" in
            0|1) ;;
            *) actual=unknown ;;
        esac
    fi

    [ "$actual" = unknown ] && mode=error
    st="$mode:lim=$lim_field:res=$res_field:pt=$pt:cap=$cap:chg=$actual:maint=$maint_field:last=$last:days=$maint_days"
    if [ "$st" != "$last_state" ]; then
        setprop rtx.charge.state "$st" 2>/dev/null || true
        last_state=$st
    fi

    sleep "$LOOP_SLEEP"
done
