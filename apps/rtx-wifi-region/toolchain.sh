#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Shared by build.sh and verify.sh after changing to the app directory.
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}"
out="${RTX_APP_OUT:-$HOME/rtx-private/apps}"
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi
tools="$sdk/build-tools/37.0.0"
platform="$sdk/platforms/android-37.0/android.jar"
if [[ ! -f "$platform" ]]; then platform="$sdk/platforms/android-37/android.jar"; fi
if [[ ! -f "$platform" || ! -x "$tools/aapt2" ]]; then
    echo "Set ANDROID_HOME to an SDK with Platform 37 and Build Tools 37.0.0." >&2
    exit 1
fi

keys="${RTX_WIFI_KEY_DIR:-$HOME/.android/rtx-wifi-region}"
# Resolve before signing, including existing symlinks in parent directories.
python3 - "$keys" "$out" "${TMPDIR:-/tmp}" <<'PYTHON'
from pathlib import Path
import sys
app = Path.cwd()
root = app.parent.parent if app.parent.name == "apps" else app
for arg in [*sys.argv[1:], Path(sys.argv[1]) / "release.pass", Path(sys.argv[1]) / "release.p12",
            Path(sys.argv[2]) / "RtxWifiRegion.apk"]:
    directory = Path(arg).resolve()
    if root == directory or root in directory.parents:
        raise SystemExit("Use signing, output and temporary directories outside the checkout")
PYTHON
export PATH="$tools:$PATH"
work="$(mktemp -d "${TMPDIR:-/tmp}/rtx-wifi-region.XXXXXXXX")"
trap 'rm -r "$work"' EXIT
