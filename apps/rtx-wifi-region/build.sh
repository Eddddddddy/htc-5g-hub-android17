#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd "$(dirname "$0")"

source ./toolchain.sh
mkdir -p "$out"
mkdir -p "$work"/{classes,gen,dex}
"$tools/aapt2" compile --dir res -o "$work/res.zip"
"$tools/aapt2" link -I "$platform" --manifest AndroidManifest.xml --java "$work/gen" \
    --compile-sdk-version-code 37 --compile-sdk-version-name 17 \
    -o "$work/app.apk" "$work/res.zip"
javac -encoding UTF-8 --release 17 -Xlint:deprecation -Werror -g:none \
    -cp "$platform" -sourcepath "$work/gen" -implicit:none -d "$work/classes" \
    src/dev/rtx/wifiregion/*.java
"$tools/d8" --release --min-api 34 --lib "$platform" --output "$work/dex" \
    "$work/classes/dev/rtx/wifiregion/"*.class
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
            -alias rtx-wifi-region -keyalg RSA -keysize 3072 -validity 10950 \
            -dname "CN=RtxWifiRegion" -noprompt
    )
fi
if [[ ! -s "$pass" || ! -s "$store" ]]; then
    echo "Incomplete signing key in $keys. Restore release.p12 and release.pass." >&2
    exit 1
fi
# minSdk 34 supports APK Signature Scheme v3 without legacy JAR signature entries.
"$tools/apksigner" sign --ks "$store" --ks-key-alias rtx-wifi-region \
    --ks-pass "file:$pass" --v1-signing-enabled false --v2-signing-enabled false \
    --v3-signing-enabled true --v4-signing-enabled false \
    --out "$work/RtxWifiRegion.apk" "$work/aligned.apk"
"$tools/zipalign" -c 4 "$work/RtxWifiRegion.apk"
"$tools/apksigner" verify --verbose --print-certs "$work/RtxWifiRegion.apk"
mv "$work/RtxWifiRegion.apk" "$out/RtxWifiRegion.apk"
echo "Built $out/RtxWifiRegion.apk"
