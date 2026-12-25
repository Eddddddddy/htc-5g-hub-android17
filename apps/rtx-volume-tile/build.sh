#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd "$(dirname "$0")"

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

keys="${RTX_KEY_DIR:-$HOME/.android/rtx-volume-tile}"
# Resolve before signing, including existing symlinks in parent directories.
python3 - "$keys" "$out" "${TMPDIR:-/tmp}" <<'PYTHON'
from pathlib import Path
import sys
app = Path.cwd()
root = app.parent.parent if app.parent.name == "apps" else app
for arg in sys.argv[1:]:
    directory = Path(arg).resolve()
    if root == directory or root in directory.parents:
        raise SystemExit("Use signing, output and temporary directories outside the checkout")
PYTHON
mkdir -p "$out"
work="$(mktemp -d "${TMPDIR:-/tmp}/rtx-volume-tile.XXXXXXXX")"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work"/{classes,gen,dex}
"$tools/aapt2" compile --dir res -o "$work/res.zip"
"$tools/aapt2" link -I "$platform" --manifest AndroidManifest.xml --java "$work/gen" \
    --compile-sdk-version-code 37 --compile-sdk-version-name 17 \
    -o "$work/app.apk" "$work/res.zip"
javac -encoding UTF-8 --release 17 -Xlint:deprecation -Werror -g:none \
    -cp "$platform" -sourcepath "$work/gen" -implicit:none -d "$work/classes" \
    src/dev/rtx/volumetile/*.java
# Keep test classes out of the DEX input.
javac --release 17 -encoding UTF-8 -cp "$platform:$work/classes" -d "$work/tests" \
    "$work/gen/dev/rtx/volumetile/R.java" tests/VolumeTileTest.java
java -cp "$work/tests:$work/classes:$platform" dev.rtx.volumetile.VolumeTileTest
"$tools/d8" --release --min-api 34 --lib "$platform" --output "$work/dex" \
    "$work/classes/dev/rtx/volumetile/"*.class
TZ=UTC touch -t 200901010000.00 "$work/dex/classes.dex"
TZ=UTC zip -qXj "$work/app.apk" "$work/dex/classes.dex"
"$tools/zipalign" -f 4 "$work/app.apk" "$work/aligned.apk"

# Keep a stable per-app signing identity outside the checkout.
store="$keys/release.p12"
pass="$keys/release.pass"
if [[ ! -e "$store" && ! -e "$pass" ]]; then
    (
        umask 077
        mkdir -p "$keys"
        set -C
        openssl rand -hex 32 > "$pass"
        keytool -genkeypair -keystore "$store" -storetype PKCS12 -storepass:file "$pass" \
            -alias rtx-volume-tile -keyalg RSA -keysize 3072 -validity 10950 \
            -dname "CN=RtxVolumeTile" -noprompt
    )
fi
if [[ ! -s "$pass" || ! -s "$store" ]]; then
    echo "Incomplete signing key in $keys. Restore release.p12 and release.pass." >&2
    exit 1
fi
# minSdk 34 supports APK Signature Scheme v3 without legacy JAR signature entries.
"$tools/apksigner" sign --ks "$store" --ks-key-alias rtx-volume-tile \
    --ks-pass "file:$pass" --v1-signing-enabled false --v2-signing-enabled false \
    --v3-signing-enabled true --v4-signing-enabled false \
    --out "$work/RtxVolumeTile.apk" "$work/aligned.apk"
"$tools/zipalign" -c 4 "$work/RtxVolumeTile.apk"
"$tools/apksigner" verify --verbose --print-certs "$work/RtxVolumeTile.apk"
mv "$work/RtxVolumeTile.apk" "$out/RtxVolumeTile.apk"
echo "Built $out/RtxVolumeTile.apk"
