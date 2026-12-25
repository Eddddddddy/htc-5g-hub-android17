#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# RTX v9-polish: one-shot zram0 expansion to 2.5 GiB with lz4 and swappiness 120.
# Runs once after sys.boot_completed=1 from init (non-blocking oneshot service).
# It migrates the small boot-time zram swap back to RAM first, only when
# MemAvailable covers used swap + 256 MiB headroom. A failed resize triggers best-effort recovery.

PATH=/system/bin:/system/xbin:/vendor/bin
ZDEV=/dev/block/zram0
SYS=/sys/block/zram0
TARGET_BYTES=2684354560
HEADROOM_KB=262144

state() { setprop rtx.zram.state "$1"; }

read_uint() {
    [ -r "$1" ] || return 1
    read v < "$1" 2>/dev/null || return 1
    case "$v" in ''|*[!0-9]*) return 1 ;; esac
    echo "$v"
}

mem_avail_kb() {
    a=
    while read k v rest; do
        if [ "$k" = "MemAvailable:" ]; then a=$v; break; fi
    done < /proc/meminfo
    echo "${a:-0}"
}

has_zram_swap() {
    grep -q "^$ZDEV[[:space:]]" /proc/swaps 2>/dev/null
}

zram_swap_used_kb() {
    line=$(grep "^$ZDEV[[:space:]]" /proc/swaps 2>/dev/null)
    if [ -n "$line" ]; then
        set -- $line
        echo "${4:-0}"
    else
        echo 0
    fi
}

settle_swappiness() {
    # Some first-boot Android services adjust /proc/sys/vm/swappiness after
    # sys.boot_completed. Keep zram active immediately, then verify for a bounded
    # 65 s window and reassert 120 only if the value drifts.
    echo 120 > /proc/sys/vm/swappiness 2>/dev/null
    sleep 5
    echo 120 > /proc/sys/vm/swappiness 2>/dev/null
    j=0
    while [ $j -lt 60 ]; do
        if [ "$(cat /proc/sys/vm/swappiness 2>/dev/null)" != "120" ]; then
            echo 120 > /proc/sys/vm/swappiness 2>/dev/null
        fi
        sleep 1
        j=$((j + 1))
    done
    echo 120 > /proc/sys/vm/swappiness 2>/dev/null
}

# Called exclusively by init after boot_completed; still guard against a manual late start.
i=0
while [ "$(getprop sys.boot_completed 2>/dev/null)" != "1" ] && [ $i -lt 20 ]; do
    sleep 1
    i=$((i + 1))
done

if [ ! -b "$ZDEV" ] || [ ! -d "$SYS" ]; then
    state "error no-zram0"
    exit 0
fi

old_size=$(read_uint "$SYS/disksize" || echo 0)
old_algo=$(cat "$SYS/comp_algorithm" 2>/dev/null)

if [ "$old_size" = "$TARGET_BYTES" ] && has_zram_swap && echo "$old_algo" | grep -q '\[lz4\]'; then
    settle_swappiness
    state "already size=$old_size algo=lz4 swappiness=$(cat /proc/sys/vm/swappiness 2>/dev/null)"
    exit 0
fi

# Wait briefly for boot-time memory churn to settle. Never attempt swapoff
# unless MemAvailable >= used swap + 256 MiB.
i=0
while [ $i -lt 10 ]; do
    used_kb=$(zram_swap_used_kb)
    avail_kb=$(mem_avail_kb)
    if ! has_zram_swap || [ "$avail_kb" -ge $((used_kb + HEADROOM_KB)) ]; then
        break
    fi
    i=$((i + 1))
    if [ $i -ge 10 ]; then
        state "deferred avail=${avail_kb}k used=${used_kb}k"
        exit 0
    fi
    sleep 2
done

was_active=0
if has_zram_swap; then
    was_active=1
    /system/bin/swapoff "$ZDEV" >/dev/null 2>&1 || {
        state "error swapoff"
        exit 0
    }
fi

if ! echo 1 > "$SYS/reset" 2>/dev/null; then
    [ "$was_active" = 0 ] || /system/bin/swapon "$ZDEV" >/dev/null 2>&1
    state "error reset"
    exit 0
fi

i=0
while [ $i -lt 10 ]; do
    cur=$(read_uint "$SYS/disksize" || echo -1)
    [ "$cur" = "0" ] && break
    i=$((i + 1))
    sleep 1
done

restore_old() {
    reason="$1"
    if has_zram_swap; then
        # Never reset a device while it is in use.
        state "error $reason active"
        exit 0
    fi
    echo 1 > "$SYS/reset" 2>/dev/null
    echo lz4 > "$SYS/comp_algorithm" 2>/dev/null
    if [ "$old_size" != 0 ]; then
        echo "$old_size" > "$SYS/disksize" 2>/dev/null
        /system/bin/mkswap "$ZDEV" >/dev/null 2>&1
        /system/bin/swapon -p 32758 "$ZDEV" >/dev/null 2>&1 || \
            /system/bin/swapon "$ZDEV" >/dev/null 2>&1
    fi
    state "error $reason"
    exit 0
}

echo lz4 > "$SYS/comp_algorithm" 2>/dev/null || restore_old "algo"
echo "$TARGET_BYTES" > "$SYS/disksize" 2>/dev/null || restore_old "disksize"
/system/bin/mkswap "$ZDEV" >/dev/null 2>&1 || restore_old "mkswap"
/system/bin/swapon -p 32758 "$ZDEV" >/dev/null 2>&1 || \
    /system/bin/swapon "$ZDEV" >/dev/null 2>&1 || restore_old "swapon"
settle_swappiness

new_size=$(read_uint "$SYS/disksize" || echo 0)
new_algo=$(cat "$SYS/comp_algorithm" 2>/dev/null)
line=$(grep "^$ZDEV[[:space:]]" /proc/swaps 2>/dev/null)
swap_kb=0
if [ -n "$line" ]; then set -- $line; swap_kb=${3:-0}; fi

if [ "$new_size" = "$TARGET_BYTES" ] && has_zram_swap && echo "$new_algo" | grep -q '\[lz4\]'; then
    state "active size=$new_size algo=lz4 swap_kb=$swap_kb swappiness=$(cat /proc/sys/vm/swappiness 2>/dev/null)"
else
    restore_old "verify"
fi
exit 0
