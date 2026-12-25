#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Opt-in only. Leave populated, inaccessible, mounted or previously repaired paths alone.
set -eu
[ "${1:-}" = repair-empty ] || exit 0
old=/data/data
backup=/data/data.rtx-old-policy
[ -d "$old" ] && [ ! -L "$old" ] || exit 0
[ ! -e "$backup" ] && [ ! -L "$backup" ] || exit 0
if /system/bin/grep -q ' /data/data ' /proc/self/mountinfo; then
    exit 0
else
    [ "$?" -eq 1 ] || exit 0
fi
# Keep a sentinel so command substitution cannot discard a newline-only filename.
contents=$(/system/bin/ls -A "$old" && printf .) || exit 0
[ "$contents" = . ] || exit 0
# Same filesystem. vold creates a new empty directory with the correct policy.
exec /system/bin/mv -n "$old" "$backup"
