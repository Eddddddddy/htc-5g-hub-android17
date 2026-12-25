#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Runs as root from GSI init.rc `on post-fs` (after /vendor is mounted, before class_start hal).
# Bind-mounts the +8 dB (DEC7 Volume 100->108) mixer_paths_tavil_xb.xml over the vendor copy for this boot only.
# Use the static busybox from the ramdisk overlay: its `mount -o bind` is the same mechanism already
# proven by the initramfs overlays. Relabel the tmpfs source to vendor_configs_file so the vendor HAL
# (hal_audio_default) read is allowed by SELinux policy, not only tolerated in permissive mode.
SRC=/system/lib64/hwasan/mixer_paths_tavil_xb.xml
DST=/vendor/etc/mixer_paths_tavil_xb.xml
BUSY=/system/lib64/hwasan/busybox
CTX=u:object_r:vendor_configs_file:s0
if [ -f "$SRC" ] && [ -f "$DST" ]; then
    /system/bin/chcon "$CTX" "$SRC" 2>/dev/null
    crc=$?
    if [ -x "$BUSY" ]; then
        "$BUSY" mount -o bind "$SRC" "$DST" 2>/dev/null
        rc=$?
    else
        /system/bin/toybox mount -o bind "$SRC" "$DST" 2>/dev/null
        rc=$?
    fi
    /system/bin/setprop rtx.mixer.fix "chcon=$crc bind=$rc ctx=$CTX" 2>/dev/null
else
    /system/bin/setprop rtx.mixer.fix "missing src or dst src=$SRC dst=$DST" 2>/dev/null
fi
exit 0
