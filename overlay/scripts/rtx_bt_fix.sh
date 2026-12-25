#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
src=/system/lib64/hwasan/libbluetooth_jni.so
dst=/apex/com.android.bt/lib64/libbluetooth_jni.so
i=0
while [ ! -f "$dst" ] && [ "$i" -lt 10 ]; do
    /system/bin/sleep 1
    i=$((i+1))
done
status=skipped
if [ -f "$src" ] && [ -f "$dst" ]; then
    before=$(/system/bin/sha256sum "$dst") || exit 1
    after=$(/system/bin/sha256sum "$src") || exit 1
    if [ "${before%% *}" = e6f661895667088f966f6be3cd108a4ab8534480242131db58f7769c6b1ceb2d ] &&
       [ "${after%% *}" = 421b56b1667117bc3fae3547c03c79d7aad5a0f249b1fca62e82e95d823c0bf4 ]; then
        /system/bin/mount -o bind "$src" "$dst" && status=bound || status=failed
    else
        status=version-mismatch
    fi
fi
/system/bin/setprop rtx.bt.fix "$status"
