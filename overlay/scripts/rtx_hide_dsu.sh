#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# RTX v8: idempotently disable the Dynamic System Updates UI package so its persistent
# "running dynamic system" notification disappears. Does NOT touch ro.gsid.image_running
# (must stay true so the physical frp partition is never touched) nor any partition.
# Bounded: runs once per boot from a non-blocking init oneshot service; all pm calls are
# wrapped in toybox timeout and the loop has a 14 s deadline (plus tiny shell overhead),
# so the script always exits within ~15 s.
PKG=com.android.dynsystem
START=$(/system/bin/date +%s)
DEADLINE=$((START + 14))
remaining() {
    now=$(/system/bin/date +%s)
    r=$((DEADLINE - now))
    [ "$r" -lt 0 ] && r=0
    echo "$r"
}

r=$(remaining)
t=$r
[ "$t" -gt 2 ] && t=2
if [ "$t" -gt 0 ] && /system/bin/timeout "$t" /system/bin/pm list packages -d --user 0 2>/dev/null \
        | /system/bin/grep -q '^package:com[.]android[.]dynsystem$'; then
    /system/bin/setprop rtx.dsu.fix already-disabled
    exit 0
fi

attempt=1
rc=1
while [ "$attempt" -le 5 ]; do
    r=$(remaining)
    [ "$r" -gt 0 ] || break
    t=$r
    [ "$t" -gt 2 ] && t=2
    /system/bin/timeout "$t" /system/bin/pm disable-user --user 0 "$PKG" >/dev/null 2>&1
    rc=$?
    if [ "$rc" -eq 0 ]; then
        /system/bin/setprop rtx.dsu.fix "disabled rc=$rc"
        exit 0
    fi
    attempt=$((attempt + 1))
    [ "$attempt" -le 5 ] || break
    r=$(remaining)
    if [ "$r" -le 2 ]; then
        break
    fi
    /system/bin/sleep 2
done
/system/bin/setprop rtx.dsu.fix "failed rc=$rc"
exit 0
