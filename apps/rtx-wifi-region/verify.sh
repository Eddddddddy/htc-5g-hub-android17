#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Host-only verification. No device, emulator or network required.
set -euo pipefail
cd "$(dirname "$0")"
source ./toolchain.sh
apk="$out/RtxWifiRegion.apk"
javac --release 17 -encoding UTF-8 -Xlint:all -Werror -d "$work" \
    src/dev/rtx/wifiregion/{RegionState,CaptivePortalState}.java tests/{RegionState,CaptivePortalState}Test.java
java -cp "$work" dev.rtx.wifiregion.RegionStateTest
java -cp "$work" dev.rtx.wifiregion.CaptivePortalStateTest
zipalign -c 4 "$apk"
echo "PASS: zipalign -c 4"
apksigner verify --verbose --print-certs "$apk" | tee "$work/signature"
grep -Eq '^Verified using v3 scheme .*: true$' "$work/signature"
# Compare with the local build identity without pinning a maintainer certificate.
keytool -exportcert -alias rtx-wifi-region -storetype PKCS12 -keystore "$keys/release.p12" \
    -storepass:file "$keys/release.pass" > "$work/signer.der"
fingerprint=$(python3 -c 'import hashlib, sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())' < "$work/signer.der")
grep -Fq "certificate SHA-256 digest: $fingerprint" "$work/signature"
echo "PASS: v3 signature matches local signing certificate"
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
require("package: name='dev.rtx.wifiregion'" in badging and "minSdkVersion:'34'" in badging and "targetSdkVersion:'37'" in badging, 'package or SDK')
require("versionCode='2' versionName='1.1.0'" in badging, 'version')
require("application-label:'Wi-Fi Region Code'" in badging, 'English title')
require("application-label-zh:'Wi-Fi 地区码'" in badging, 'Chinese title')
require(re.findall(r"uses-permission: name='([^']+)'", badging) == ['android.permission.WRITE_SECURE_SETTINGS'], 'permissions')
require('LAUNCHER' not in tree and 'launchable-activity' not in badging, 'launcher')
activities = tree.split('E: activity ')[1:]
require(len(activities) == 2 and not re.search(r'E: (receiver|service|provider|activity-alias) ', tree), 'components')

def resource(name):
    ref = re.search(r'resource (0x[0-9a-f]+) ' + re.escape(name) + r'\s', resources)
    require(ref, 'missing resource ' + name)
    return '@' + ref[1]

for activity, prefix, icon, english, chinese in [
        ('WifiRegionActivity', 'entry', 'ic_wifi_region', 'Wi-Fi Region Code', 'Wi-Fi 地区码'),
        ('CaptivePortalActivity', 'portal', 'ic_connectivity', 'Network Connectivity Check', '网络连通性检测')]:
    matching = [block for block in activities if '=".' + activity + '"' in block]
    require(len(matching) == 1, activity)
    block = matching[0]
    for attr in ['exported', 'excludeFromRecents']:
        require(re.search(r'android:' + attr + r'\(.*?\)=true', block), activity + ' ' + attr)
    for value in ['com.android.settings.action.IA_SETTINGS', 'android.intent.category.DEFAULT']:
        require('="' + value + '"' in block, activity + ' ' + value)
    title = 'string/' + prefix + '_title'
    require(re.search(r'android:label\(.*?\)=' + resource(title) + r'\s', block), activity + ' label')
    require(re.search(r' ' + title + r'\s+\(\) "' + re.escape(english) + r'"\s+\(zh\) "' + chinese + '"',
                      resources), activity + ' compiled translations')
    metadata = block.split('E: meta-data ')[1:]
    expected = {'category': '"com.android.settings.category.ia.wireless"',
                'title': resource(title), 'summary': resource('string/' + prefix + '_summary'),
                'icon': resource('drawable/' + icon)}
    for key, value in expected.items():
        items = [part for part in metadata if '="com.android.settings.' + key + '"' in part]
        attr = 'value' if key == 'category' else 'resource'
        require(len(items) == 1 and re.search(r'android:' + attr + r'\(.*?\)=' + re.escape(value) + r'\s',
                                              items[0]), activity + ' ' + key)
    print('PASS: ' + activity + ' · ' + chinese + ' / ' + english)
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
require(set(re.findall(r'"(rtx_[a-z_]+)"', dex)) == {'rtx_wifi_country_code'}, 'Global keys')
require(set(re.findall(r'"(captive_portal_[a-z_]+)"', dex)) ==
        {'captive_portal_mode', 'captive_portal_use_https', 'captive_portal_http_url',
         'captive_portal_https_url', 'captive_portal_fallback_url', 'captive_portal_other_fallback_urls'},
        'portal settings contract')
require(set(re.findall(r'Ljava/net/(\w+);', dex)) <= {'URI', 'URISyntaxException'}, 'unexpected network APIs')
for value in ['Settings$Global;.getUriFor', 'registerContentObserver', 'unregisterContentObserver',
              'rtx.wifi.region.state','/system/bin/getprop','Settings$Global;.putString','Settings$Global;.getString']:
    require(value in dex, value)
for value in ['persist.rtx.', '/sys/class/', '/system/bin/setprop', 'SharedPreferences']:
    require(value not in dex, value)
print('PASS: v1.1.0 (2), two IA_SETTINGS entries, permission, compiled XML, %d translations, DEX contract' % len(en))
print('APK bytes:', apk.stat().st_size)
print('SHA-256:', hashlib.sha256(apk.read_bytes()).hexdigest())
PY
