#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# No device queries until the user explicitly selects an operation.
set -eu
die() { echo "$*" >&2; exit 1; }
[ "$#" -eq 3 ] || die 'Usage: flash_boot_a.sh --flash|--restore IMAGE EXPECTED_SHA256'
case "$1" in --flash|--restore) ;; *) die 'Explicit operation required';; esac
case "$2" in /*) image=$2;; *) image=$PWD/$2;; esac
[ -f "$image" ] && [ -r "$image" ] || die 'Missing image'
expected=$3
verify() {
    python3 - "$image" "$expected" <<'PY'
import hashlib, pathlib, re, struct, sys
path, expected = pathlib.Path(sys.argv[1]), sys.argv[2]
if not re.fullmatch("[0-9a-fA-F]{64}", expected) or not 4096 < path.stat().st_size <= 96 << 20:
    sys.exit("Invalid digest or image size")
data = path.read_bytes()
if hashlib.sha256(data).hexdigest() != expected.lower():
    sys.exit("Image checksum mismatch")
if data[:8] != b"ANDROID!" or struct.unpack_from("<II", data, 36) != (4096, 1):
    sys.exit("Expected an HTC v1 boot image")
k, r = (struct.unpack_from("<I", data, off)[0] for off in (8, 16))
if not k or not r or 4096 + ((k + 4095) // 4096) * 4096 + r > len(data):
    sys.exit("Invalid or truncated image")
PY
}
verify
fb=${FASTBOOT:-fastboot}
version=$("$fb" --version 2>&1) || die 'Cannot query fastboot version'
printf '%s\n' "$version" | grep -Eq '^fastboot version 33\.0\.3(-[[:digit:]]+)?[[:space:]]*$' || die 'Use fastboot 33.0.3'
targets=$("$fb" devices) || die 'Cannot enumerate devices'
serial=$(printf '%s\n' "$targets" | awk 'NF {n++; if (NF==2 && $2=="fastboot") s=$1} END {if(n!=1 || s=="") exit 1; print s}') || die 'Need exactly one fastboot device'
readvar() {
    reply=$("$fb" -s "$serial" getvar "$1" 2>&1) || die "Cannot read $1"
    printf '%s\n' "$reply" | awk -v key="$1:" '
        {sub(/^\(bootloader\)[[:space:]]*/, ""); sub(/\r$/, "")}
        index($0, key)==1 {
            n++
            sub(/^[^:]*:[[:space:]]*/, "")
            if (NF==1) value=$1
        }
        END {if(n!=1 || value=="") exit 1; print value}'
}
[ "$(readvar boot-mode)" = download ] || die 'HTC Download Mode required'
[ "$(readvar product)" = htc_rtx ] || die 'Wrong product'
[ "$(readvar current-slot)" = a ] || die 'Wrong slot'
verify
"$fb" -s "$serial" flash boot_a "$image" || die 'Write failed. Stay in Download Mode.'
"$fb" -s "$serial" reboot
