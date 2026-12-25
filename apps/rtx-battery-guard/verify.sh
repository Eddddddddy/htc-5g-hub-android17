#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Host-only verification. No device, emulator or network required.
set -euo pipefail
cd "$(dirname "$0")"
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}"
out="${RTX_APP_OUT:-$HOME/rtx-private/apps}"
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi
export PATH="$sdk/build-tools/37.0.0:$PATH"

work="$(mktemp -d "${TMPDIR:-/tmp}/rtx-verify.XXXXXXXX")"
trap 'rm -r "$work"' EXIT
apk="$out/RtxBatteryGuard.apk"
javac --release 17 -encoding UTF-8 -Xlint:all -Werror -d "$work" \
    src/dev/rtx/batteryguard/ChargeState.java tests/ChargeStateTest.java
java -cp "$work" dev.rtx.batteryguard.ChargeStateTest
zipalign -c 4 "$apk"
apksigner verify --verbose --print-certs "$apk"
aapt2 dump badging "$apk" > "$work/badging"
aapt2 dump xmltree "$apk" --file AndroidManifest.xml > "$work/manifest"
aapt2 dump resources "$apk" > "$work/resources"
dexdump -d "$apk" > "$work/dex"
python3 - "$work" "$apk" <<'PY'
from pathlib import Path
from zipfile import ZipFile
import hashlib, re, subprocess, sys, xml.etree.ElementTree as xml

work, apk = map(Path, sys.argv[1:])
def require(condition, message):
    if not condition:
        raise SystemExit("FAIL: " + message)

badging = (work / 'badging').read_text()
tree = (work / 'manifest').read_text()
resources = (work / 'resources').read_text()
dex = (work / 'dex').read_text()
require("package: name='dev.rtx.batteryguard'" in badging and "targetSdkVersion:'37'" in badging, 'package or SDK')
require("application-label:'Battery Charge Protection'" in badging, 'English title')
require("application-label-zh:'电池充电保护'" in badging, 'Chinese title')
require(re.findall(r"uses-permission: name='([^']+)'", badging) == ['android.permission.WRITE_SECURE_SETTINGS'], 'permissions')
require('LAUNCHER' not in tree and 'launchable-activity' not in badging, 'launcher')
require(tree.count('E: activity ') == 1 and 'E: receiver ' not in tree and 'E: service ' not in tree, 'components')
require('".BatteryGuardActivity"' in tree and re.search(r'android:exported\(.*?\)=true', tree), 'exported activity')
for value in ['com.android.settings.action.IA_SETTINGS', 'android.intent.category.DEFAULT']:
    require('="' + value + '"' in tree, value)
metadata = tree.split('E: meta-data ')[1:]
for key, value in {'category':'com.android.settings.category.ia.battery',
                   'title':'string/entry_title', 'summary':'string/entry_summary',
                   'icon':'drawable/ic_battery_guard'}.items():
    blocks = [block for block in metadata if '="com.android.settings.' + key + '"' in block]
    require(len(blocks) == 1, key)
    if key == 'category':
        require('="' + value + '"' in blocks[0], 'battery category')
    else:
        ref = re.search(r'resource (0x[0-9a-f]+) ' + value + r'\s', resources)
        require(ref and ('=@' + ref[1]) in blocks[0], 'resource ' + key)
for path in Path('res').rglob('*.xml'):
    xml.parse(path)
def strings(name):
    return {el.get('name'):el.text for el in xml.parse('res/' + name + '/strings.xml').findall('string')}
en, zh = strings('values'), strings('values-zh')
require(en.keys() == zh.keys(), 'translation keys')
for key in en:
    fmt = lambda text: sorted(re.findall(r'%[0-9]+\$[.0-9]*[dsf]', text))
    require(en[key] and zh[key] and fmt(en[key]) == fmt(zh[key]), key)
require('(night)' in resources and '(zh)' in resources, 'night or Chinese resources')
with ZipFile(apk) as archive:
    require(archive.testzip() is None, 'archive integrity')
    for name in archive.namelist():
        if name.endswith('.xml'):
            subprocess.run(['aapt2','dump','xmltree',str(apk),'--file',name], check=True, stdout=subprocess.DEVNULL)
require(set(re.findall(r'"(rtx_charge_[a-z_]+)"', dex)) ==
        {'rtx_charge_limit', 'rtx_charge_maint_days', 'rtx_charge_maint_now'}, 'Global keys')
for value in ['rtx.charge.state','/system/bin/getprop','Settings$Global;.putString','Settings$Global;.getString',
              'BatteryManager;.getIntProperty','android.intent.action.BATTERY_CHANGED']:
    require(value in dex, value)
for value in ['persist.rtx.', '/sys/class/', '/system/bin/setprop', 'SharedPreferences']:
    require(value not in dex, value)
print('PASS: manifest, injection metadata, permission, compiled XML, %d translations, DEX contract' % len(en))
print('APK bytes:', apk.stat().st_size)
print('SHA-256:', hashlib.sha256(apk.read_bytes()).hexdigest())
PY
