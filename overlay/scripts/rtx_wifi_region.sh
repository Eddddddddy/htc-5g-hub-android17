#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# RTX v12: user-selectable Wi-Fi country code daemon.
# Runs as root from init.  Settings.Global key rtx_wifi_country_code is the
# target (missing/invalid => AUTO).  The daemon applies it with cmd wifi,
# triggers a scan, verifies cmd + driver + framework channel list, and
# publishes the strict one-line read-only state consumed by RtxWifiRegion.
# No audio/destructive operations are performed.  The settings XML is only
# stat()ed on idle polls; it is parsed only when its mtime/inode changes.
PATH=/system/bin:/system/xbin:/vendor/bin
LC_ALL=C
export PATH LC_ALL

KEY=rtx_wifi_country_code
PROP=rtx.wifi.region.state
SETTINGS_XML=/data/system/users/0/settings_global.xml
WLAN_FLAGS=/sys/class/net/wlan0/flags
CMD=/system/bin/cmd
SETTINGS=/system/bin/settings
IW=/system/bin/iw
DUMPSYS=/system/bin/dumpsys
STAT=/system/bin/stat
AWK=/system/bin/awk
SED=/system/bin/sed
TR=/system/bin/tr
HEAD=/system/bin/head
TAIL=/system/bin/tail
CAT=/system/bin/cat
SLEEP=/system/bin/sleep
SETPROP=/system/bin/setprop

# ISO 3166-1 alpha-2 set mirrored from RegionState.java (249 codes).
COUNTRIES='AD AE AF AG AI AL AM AO AQ AR AS AT AU AW AX AZ BA BB BD BE BF BG BH BI BJ BL BM BN BO BQ BR BS BT BV BW BY BZ CA CC CD CF CG CH CI CK CL CM CN CO CR CU CV CW CX CY CZ DE DJ DK DM DO DZ EC EE EG EH ER ES ET FI FJ FK FM FO FR GA GB GD GE GF GG GH GI GL GM GN GP GQ GR GS GT GU GW GY HK HM HN HR HT HU ID IE IL IM IN IO IQ IR IS IT JE JM JO JP KE KG KH KI KM KN KP KR KW KY KZ LA LB LC LI LK LR LS LT LU LV LY MA MC MD ME MF MG MH MK ML MM MN MO MP MQ MR MS MT MU MV MW MX MY MZ NA NC NE NF NG NI NL NO NP NR NU NZ OM PA PE PF PG PH PK PL PM PN PR PS PT PW PY QA RE RO RS RU RW SA SB SC SD SE SG SH SI SJ SK SL SM SN SO SR SS ST SV SX SY SZ TC TD TF TG TH TJ TK TL TM TN TO TR TT TV TW TZ UA UG UM US UY UZ VA VC VE VG VI VN VU WF WS YE YT ZA ZM ZW'

valid_cc() {
    case "$1" in
        [A-Z][A-Z]) ;;
        *) return 1 ;;
    esac
    case " $COUNTRIES " in
        *" $1 "*) return 0 ;;
    esac
    return 1
}

read_cfg() {
    raw=$("$SETTINGS" get global "$KEY" 2>/dev/null | "$TR" -d '\r')
    if [ "$raw" = "AUTO" ]; then
        printf '%s\n' AUTO
        return 0
    fi
    if valid_cc "$raw"; then
        printf '%s\n' "$raw"
        return 0
    fi
    printf '%s\n' AUTO
}

xml_sig() {
    sig=$("$STAT" -c '%y:%i' "$SETTINGS_XML" 2>/dev/null)
    [ -n "$sig" ] || sig=missing
    printf '%s\n' "$sig"
}

wifi_is_up() {
    flags=$("$CAT" "$WLAN_FLAGS" 2>/dev/null)
    case "$flags" in
        0x*|0X*) ;;
        *) return 1 ;;
    esac
    [ $((flags & 1)) -ne 0 ]
}

# Sets global PROBE_ACTIVE / PROBE_CH24 from real sources:
#   cmd wifi get-country-code, iw reg get (phy#0), and dumpsys wifi
#   SupportedChannelListIn24g as a cross-check.
# active is confirmed only when cmd and the driver agree on a valid ISO code.
# ch24 is the driver's actual 2.4 GHz regulatory upper edge:
#   2472 => 1-11, 2482 => 1-13, 2494 => 1-14 (anything else UNKNOWN).
# Measured on this Android 17 GSI: WifiController's dumpsys AP-capability
# record stays at 1-11 for CN even while phy#0 country=CN (2402-2482) and a
# real scan returns a 2472 MHz AP.  The STA-usable range is therefore taken
# from the driver edge (and independently verified by acceptance scans), not
# from that stale AP capability record.
probe_reg() {
    PROBE_ACTIVE=UNKNOWN
    PROBE_CH24=UNKNOWN

    cmd_cc=$("$CMD" wifi get-country-code 2>/dev/null | "$SED" -n 's/^Wifi Country Code = //p' | "$HEAD" -n 1 | "$TR" -d ' \r')
    iw_out=$("$IW" reg get 2>/dev/null)
    iw_cc=$(printf '%s\n' "$iw_out" | "$AWK" '
        /^phy#0([[:space:]]|$)/ { inphy=1; next }
        /^phy#[0-9]+/ { if (inphy) exit }
        inphy && /^country / { cc=$2; sub(/:.*/, "", cc); print cc; exit }
    ')
    if valid_cc "$cmd_cc" && valid_cc "$iw_cc" && [ "$cmd_cc" = "$iw_cc" ]; then
        PROBE_ACTIVE=$cmd_cc
    else
        return 0
    fi

    # Cross-check only: record the framework list for diagnostics. Do not
    # let the AP-capability history override the actual driver edge below.
    channels=$("$DUMPSYS" wifi 2>/dev/null | "$SED" -n 's/.*SupportedChannelListIn24g\[\([^]]*\)\].*/\1/p' | "$TAIL" -n 1 | "$TR" -d ' \r')
    case "$channels" in
        '1,2,3,4,5,6,7,8,9,10,11') DUMPSYS_CH24=1-11 ;;
        '1,2,3,4,5,6,7,8,9,10,11,12,13') DUMPSYS_CH24=1-13 ;;
        '1,2,3,4,5,6,7,8,9,10,11,12,13,14') DUMPSYS_CH24=1-14 ;;
        *) DUMPSYS_CH24=UNKNOWN ;;
    esac
    iw_max=$(printf '%s\n' "$iw_out" | "$AWK" '
        /^phy#0([[:space:]]|$)/ { inphy=1; next }
        /^phy#[0-9]+/ { if (inphy) inphy=0 }
        inphy && /^[[:space:]]*\([0-9]+ - [0-9]+ @/ {
            line=$0
            sub(/^[[:space:]]*\(/, "", line)
            split(line, a, " ")
            lo=a[1]+0
            hi=a[3]+0
            if (lo >= 2400 && lo < 2500 && hi > max) max=hi
        }
        END { if (max > 0) printf "%d\n", max }
    ')
    [ -n "$iw_max" ] || return 0
    if [ "$iw_max" -ge 2472 ] && [ "$iw_max" -lt 2482 ]; then
        PROBE_CH24=1-11
    elif [ "$iw_max" -ge 2482 ] && [ "$iw_max" -lt 2494 ]; then
        PROBE_CH24=1-13
    elif [ "$iw_max" -ge 2494 ]; then
        PROBE_CH24=1-14
    fi
}

LAST_PUBLISHED=
publish() {
    [ "$1" = "$LAST_PUBLISHED" ] && return 0
    "$SETPROP" "$PROP" "$1"
    LAST_PUBLISHED=$1
}

# Apply cfg, publish pending, trigger a scan, verify and publish final/error.
# Return 0 on verified success, 1 on apply/verify error, 2 when Wi-Fi went off.
apply_and_verify() {
    cfg=$1
    # Do not issue Wi-Fi commands while the interface is down.
    if ! wifi_is_up; then
        publish "error:cfg=$cfg:active=UNKNOWN:ch24=UNKNOWN:err=wifi_off"
        return 2
    fi
    publish "pending:cfg=$cfg:active=UNKNOWN:ch24=UNKNOWN:err=none"
    if [ "$cfg" = "AUTO" ]; then
        "$CMD" wifi force-country-code disabled >/dev/null 2>&1
    else
        "$CMD" wifi force-country-code enabled "$cfg" >/dev/null 2>&1
    fi
    rc=$?
    if [ "$rc" -ne 0 ]; then
        probe_reg
        publish "error:cfg=$cfg:active=$PROBE_ACTIVE:ch24=$PROBE_CH24:err=apply_failed"
        return 1
    fi
    # Refresh scan cache immediately against the new regulatory domain.
    "$CMD" wifi start-scan >/dev/null 2>&1 || true

    i=0
    while [ "$i" -lt 4 ]; do
        if ! wifi_is_up; then
            publish "error:cfg=$cfg:active=UNKNOWN:ch24=UNKNOWN:err=wifi_off"
            return 2
        fi
        probe_reg
        if [ "$PROBE_ACTIVE" != "UNKNOWN" ] && [ "$PROBE_CH24" != "UNKNOWN" ]; then
            if [ "$cfg" = "AUTO" ]; then
                publish "auto:cfg=AUTO:active=$PROBE_ACTIVE:ch24=$PROBE_CH24:err=none"
                return 0
            elif [ "$PROBE_ACTIVE" = "$cfg" ]; then
                publish "override:cfg=$cfg:active=$PROBE_ACTIVE:ch24=$PROBE_CH24:err=none"
                return 0
            fi
        fi
        i=$((i + 1))
        [ "$i" -lt 4 ] && "$SLEEP" 1
    done
    probe_reg
    publish "error:cfg=$cfg:active=$PROBE_ACTIVE:ch24=$PROBE_CH24:err=verify_timeout"
    return 1
}

CURRENT_CFG=
LAST_SIG=
NEED_APPLY=1
WIFI_DOWN=0
RETRY_TICKS=0

while :; do
    sig=$(xml_sig)
    if [ "$sig" != "$LAST_SIG" ]; then
        LAST_SIG=$sig
        new_cfg=$(read_cfg)
        if [ "$new_cfg" != "$CURRENT_CFG" ]; then
            CURRENT_CFG=$new_cfg
            NEED_APPLY=1
            RETRY_TICKS=0
        fi
    fi
    [ -n "$CURRENT_CFG" ] || CURRENT_CFG=AUTO

    if ! wifi_is_up; then
        if [ "$WIFI_DOWN" -eq 0 ]; then
            WIFI_DOWN=1
        fi
        publish "error:cfg=$CURRENT_CFG:active=UNKNOWN:ch24=UNKNOWN:err=wifi_off"
        "$SLEEP" 2
        continue
    fi
    if [ "$WIFI_DOWN" -eq 1 ]; then
        # Interface returned: always re-apply (including manual overrides)
        # instead of trusting the previous pre-toggle driver state.
        WIFI_DOWN=0
        NEED_APPLY=1
        RETRY_TICKS=0
    fi
    if [ "$NEED_APPLY" -eq 1 ]; then
        apply_and_verify "$CURRENT_CFG"
        if [ "$?" -eq 0 ]; then
            NEED_APPLY=0
            RETRY_TICKS=0
        else
            NEED_APPLY=0
            RETRY_TICKS=5
        fi
    elif [ "$RETRY_TICKS" -gt 0 ]; then
        RETRY_TICKS=$((RETRY_TICKS - 1))
        [ "$RETRY_TICKS" -eq 0 ] && NEED_APPLY=1
    fi
    "$SLEEP" 2
done
