#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Synthetic host tests. No phone, flash utility, image or proprietary fixture needed."""
import contextlib
import gzip
import hashlib
import io
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import xml.etree.ElementTree as ET

import build_boot_img as boot
import overlays
from overlays import patch_bt_scs, patch_mixer_xb

INIT = b"""on early-init
    start example
on post-fs
    start another
on late-fs
on post-fs-data
    init_user0
on zygote-start
    wait_for_prop odsign.verification.done 1
    start zygote
"""
MIX = (b'<mixer><path name="other"><ctl name="DEC7 Volume" value="100"/></path>'
       b'<path name="handset-mic"><path name="dmic6"/>'
       b'<ctl name="DEC7 Volume" value="100"/></path></mixer>')


class Offline(unittest.TestCase):
    def test_mic(self):
        for gain in (0, 4, 8):
            out = patch_mixer_xb.patch(MIX, gain)
            self.assertEqual(out, MIX[:MIX.rindex(b"100")] + str(100 + gain).encode()
                             + MIX[MIX.rindex(b"100") + 3:])
        for bad in (MIX.replace(b"100", b"108"), MIX.replace(b"other", b"handset-mic")):
            with self.assertRaises(ValueError):
                patch_mixer_xb.patch(bad)

    def test_bt_fails_closed(self):
        with self.assertRaises(ValueError):
            patch_bt_scs.patch(b"unknown")

    def test_init_order(self):
        out = overlays.edit_init(INIT)
        self.assertNotIn(b"rtx_fix_data", out)
        self.assertIn(b"rtx_hide_dsu", out)
        order = [b"on early-init", b"ro.devicerev", b"on post-fs", b"rtx_mixer_fix",
                 b"on late-fs", b"odsign.", b"rtx_bt_fix", b"start zygote"]
        self.assertEqual(list(map(out.index, order)), sorted(map(out.index, order)))
        opt = overlays.edit_init(INIT, repair=True, hide=False)
        self.assertLess(opt.index(b"repair-empty"), opt.index(b"init_user0"))
        self.assertNotIn(b"rtx_hide_dsu", opt)
        for bad in (out, INIT * 2, INIT.replace(b"on late-fs", b"on boot")):
            with self.assertRaises(ValueError):
                overlays.edit_init(bad)

    def test_props(self):
        original = b"# comment\na.b=1\nother=7"
        once = overlays.properties(original, {"a.b": "3", "c": "ok"})
        self.assertEqual(once, b"# comment\na.b=3\nother=7\nc=ok\n")
        self.assertEqual(overlays.properties(once, {"c": "ok"}), once)
        with self.assertRaises(ValueError):
            overlays.properties(b"k=x\nk=x", {"k": "y"})

    def test_manifest(self):
        src = b'<manifest type="framework"><!-- keep --><hal format="aidl"/></manifest>'
        out = overlays.merge_manifest(src)
        self.assertIn(b"<!-- keep -->", out)
        self.assertEqual(len(ET.fromstring(out).findall("hal")), 3)
        with self.assertRaises(ValueError):
            overlays.merge_manifest(out)

    def test_archive(self):
        files = {"busybox": b"dummy", "test.rc": b"test"}
        rd = boot.newc(files)
        self.assertEqual(rd, boot.newc(files))
        archive = gzip.decompress(rd)
        names = subprocess.run(["cpio", "-it"], input=archive, capture_output=True,
                               check=True).stdout.splitlines()
        self.assertIn(b"bin/switch_root", names)
        self.assertIn(b"init", names)
        self.assertEqual(len(names), len(set(names)))

    def test_legacy_header(self):
        header = bytearray(4096)
        header[:8] = b"ANDROID!"
        struct.pack_into("<II", header, 36, 4096, 1)
        struct.pack_into("<I", header, 1644, 1648)
        header[64:68] = b"test"
        trees = (boot.FDT + struct.pack(">I", 40) + bytes(32)) * 2
        kernel = b"example" + trees
        image = boot.pack(header, kernel, b"ramdisk")
        self.assertEqual(len(image), 3 * 4096)
        hdr, recovered = boot.template(image)
        self.assertIn(b"dm_verity.prefetch_min_size=0", hdr)
        self.assertEqual(recovered, trees)
        legacy_id = hashlib.sha1(kernel + struct.pack("<I", len(kernel)) +
                                 b"ramdisk" + struct.pack("<I", 7) + bytes(8)).digest()
        self.assertEqual(image[576:596], legacy_id)
        with self.assertRaises(ValueError):
            boot.template(b"bad" + image[3:])
        with self.assertRaises(ValueError):
            boot.dtb_tail(trees[40:])

    def test_lz4(self):
        raw = bytes(56) + b"ARM\x64skip_initramfs" + bytes(100)
        packed = boot.compress_kernel(raw, "lz4")
        actual = subprocess.check_output(["lz4", "-d", "-c"], input=packed)
        self.assertEqual(actual, raw.replace(b"skip", b"want"))
        with self.assertRaises(ValueError):
            boot.compress_kernel(raw + b"skip_initramfs", "lz4")

    def test_kernel_series(self):
        kernel = overlays.ROOT / "kernel"
        patches = sorted(p.name for p in kernel.glob("*.patch"))
        self.assertEqual([p[:4] for p in patches], [f"{i:04}" for i in range(1, 11)])
        self.assertEqual(re.findall(r'\d{4}-[\w.-]+\.patch', (kernel / "build_kernel.sh").read_text()),
                         patches)
        fan, phy, wifi = [(kernel / name).read_text() for name in patches[-3:]]
        self.assertIn("+\t\tdev_dbg(", fan)
        order = ["mutex_lock(", "msm_hsphy_enable_power(", "return ret;",
                 "msm_hsphy_enable_clocks(", "phy->suspended = false"]
        self.assertEqual(list(map(phy.index, order)), sorted(map(phy.index, order)))
        self.assertEqual(phy.count("mutex_unlock("), 2)
        self.assertEqual(wifi.count("+\ttmp.ts_boottime = ktime_get_boot_ns();"), 2)

    def test_daily_services(self):
        for guard in (False, True):
            rc = overlays.edit_init(INIT, hide=False, guard=guard).decode()
            for name in ("rtx_zram_tune", "rtx_charge_limit", "rtx_battery_guard_grant"):
                enabled = guard or name != "rtx_battery_guard_grant"
                self.assertEqual(rc.count(f"service {name} "), int(enabled))
                self.assertEqual(rc.count(f"start {name}\n"), int(enabled))
                if enabled:
                    block = rc.split(f"service {name} ")[1].split("\n\n")[0]
                    self.assertIn("disabled", block)
                    self.assertEqual("oneshot" in block, name != "rtx_charge_limit")
                    self.assertIn("on property:sys.boot_completed=1",
                                  rc.split(f"start {name}\n")[0].split("\n\n")[-1])
            self.assertEqual(set(re.findall(r"^ +stop (\S+)", rc, re.M)), {"wigighalsvc", "wigignpt"})
            for key in ("persist.vendor.wigig.enable", "persist.vendor.wigig.npt.enable"):
                self.assertIn(f"on property:{key}=1", rc)
                self.assertIn(f"setprop {key} 0", rc)

    def test_optional_apk_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name, data in {"system/etc/init/hw/init.rc": INIT, "system/build.prop": b"a=b",
                               "system/product/etc/build.prop": b"persist.vendor.wigig.enable=1",
                               "system/etc/vintf/manifest.xml": b'<manifest type="framework"> </manifest>',
                               "mixer": MIX, "bt": b"stub"}.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_bytes(data)
            for enabled in (False, True):
                if enabled:
                    (root / "system/system_ext/app").mkdir(parents=True)
                args = SimpleNamespace(gsi=root, bt=root / "bt", mixer=root / "mixer", gain=8,
                                       keep_dsu_ui=False, repair_empty_data=False,
                                       battery_guard_apk=root / "test.apk" if enabled else None)
                with mock.patch.object(patch_bt_scs, "patch", return_value=b"stub"), \
                        mock.patch.object(overlays, "battery_guard", return_value=b"local") as check, \
                        contextlib.redirect_stdout(io.StringIO()) as output:
                    files = overlays.prepare(args)
                self.assertEqual(check.called, enabled)
                self.assertEqual("skipping system_ext/app" in output.getvalue(), not enabled)
                self.assertIn(b"persist.vendor.wigig.enable=0", files["product_build.prop"])
                self.assertIn(b"persist.vendor.wigig.npt.enable=0", files["product_build.prop"])
                self.assertEqual(b"rtx_battery_guard_grant" in files["init.rc"], enabled)
                names = subprocess.check_output(["cpio", "-it"], stderr=subprocess.PIPE,
                                                input=gzip.decompress(boot.newc(files))).splitlines()
                for item in (b"bin/RtxBatteryGuard.apk", b"bin/rtx_battery_guard_grant.sh"):
                    self.assertEqual(item in names, enabled)
                for item in (b"bin/rtx_zram_tune.sh", b"bin/rtx_charge_limit.sh"):
                    self.assertIn(item, names)

    def test_incompatible_app_tree(self):
        with tempfile.TemporaryDirectory() as tmp:
            gsi = Path(tmp)
            apps = gsi / "system/system_ext/app"
            with self.assertRaises(ValueError):
                overlays.check_app_tree(gsi)
            apps.mkdir(parents=True)
            (apps / "Existing").mkdir()
            (apps / "Regular.apk").touch()
            overlays.check_app_tree(gsi)
            (apps / "Link").symlink_to("Existing")
            with self.assertRaises(ValueError):
                overlays.check_app_tree(gsi)
            (apps / "Link").unlink()
            (apps / "RtxBatteryGuard").mkdir()
            with self.assertRaises(ValueError):
                overlays.check_app_tree(gsi)
            with mock.patch("subprocess.check_output") as ls:
                ls.return_value = "/1/040755/0/0/.//\n/2/040755/0/0/Existing//\n"
                overlays.check_app_tree(gsi / "raw")
                ls.return_value += "/3/120777/0/0/Link//\n"
                with self.assertRaises(ValueError):
                    overlays.check_app_tree(gsi / "raw")

    def test_apk_validation(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "candidate.apk"
            for size in (0, (4 << 20) + 1):
                path.write_bytes(bytes(size))
                with self.assertRaises(ValueError):
                    overlays.battery_guard(path)
            path.write_bytes(b"signed fixture")
            info = ("package: name='dev.rtx.batteryguard' versionCode='1'\n"
                    "uses-permission: name='android.permission.WRITE_SECURE_SETTINGS'\n")
            with mock.patch("subprocess.run") as verify, mock.patch("subprocess.check_output") as dump:
                dump.return_value = info
                self.assertEqual(overlays.battery_guard(path), path.read_bytes())
                self.assertEqual(verify.call_args.args[0][:2], ["apksigner", "verify"])
                self.assertTrue(verify.call_args.kwargs["check"])
                for bad in (info.replace("batteryguard", "volumetile"),
                            info + "uses-permission: name='other'\n"):
                    dump.return_value = bad
                    with self.assertRaises(ValueError):
                        overlays.battery_guard(path)
                verify.side_effect = subprocess.CalledProcessError(1, "apksigner")
                with self.assertRaises(subprocess.CalledProcessError):
                    overlays.battery_guard(path)


class Services(unittest.TestCase):
    """Run the shipping shell logic against disposable files and fake Android commands."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def write(self, name, value=""):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(str(value) + "\n")

    def shell(self, source):
        return subprocess.run(["sh", "-c", source], cwd=self.root, timeout=10, check=True,
                              env={"PATH": "/usr/bin:/bin"}, text=True, stdout=subprocess.PIPE).stdout

    def script(self, name):
        source = (overlays.OVERLAY / "scripts" / f"rtx_{name}.sh").read_text()
        source = re.sub(r"^PATH=.*$", "", source, flags=re.M).replace("/system/bin/", "")
        return re.sub(r"(?<![\w.])/(?:sys|proc|data|dev/block)/", r".\g<0>", source)

    def test_app_mounts(self):
        init = (overlays.OVERLAY / "init").read_text()
        body = init[init.index("if [ -f /bin/RtxBatteryGuard"):init.index("for fs in /sys")]
        body = body.replace("/newroot/", "newroot/").replace("/bin/", "bin/")
        # Emulate a saved bind tree and an empty tmpfs. Record each child bind.
        stub = """
ram=ram
fail() { exit 11; }
mount() {
    if [ "$2" = tmpfs ]; then mv "$apps" original && mkdir "$apps"
    elif [ "$4" = ram/sysext_app_orig ]; then cp -R "$3/." "$4/"
    else echo "$4"; fi
}
"""
        self.assertEqual(self.shell(stub + body), "")
        self.write("bin/RtxBatteryGuard.apk", "fixture")
        self.write("bin/rtx_battery_guard_grant.sh")
        self.write("ram/placeholder")
        apps = "newroot/system/system_ext/app/"
        for child in ("One/base.apk", "Two Words/extra.apk", "Standalone.apk", ".hidden/file"):
            self.write(apps + child)
        self.assertEqual(set(self.shell(stub + body).splitlines()),
                         {apps + n for n in ("One", "Two Words", "Standalone.apk", ".hidden")})
        apk = self.root / apps / "RtxBatteryGuard/RtxBatteryGuard.apk"
        self.assertEqual(apk.read_text(), "fixture\n")
        self.assertEqual(apk.stat().st_mode & 0o777, 0o644)

    def test_grant(self):
        stub = """
timeout() { shift; "$@"; }
pm() {
    if [ "$1" = path ]; then echo "package:$location"
    else echo "$@" >>calls; fi
}
dumpsys() { [ -f calls ] && echo "$PERM: granted=true"; }
sleep() { :; }
setprop() { echo "$2"; }
"""
        source = stub + self.script("battery_guard_grant")
        for result in ("granted", "already-granted"):
            self.assertEqual(self.shell("location=/system_ext/app/RtxBatteryGuard/RtxBatteryGuard.apk\n"
                                        + source).strip(), result)
        with self.assertRaises(subprocess.CalledProcessError):
            self.shell("location=/data/app/other/base.apk\n" + source)
        self.assertEqual((self.root / "calls").read_text().splitlines(),
                         ["grant --user 0 dev.rtx.batteryguard android.permission.WRITE_SECURE_SETTINGS"])

    def test_zram(self):
        self.write("dev/block/zram0")
        self.write("sys/block/zram0/disksize", 1073741824)
        self.write("sys/block/zram0/comp_algorithm", "[lzo] lz4")
        self.write("proc/swaps", "./dev/block/zram0\tpartition 1048572 1024 1")
        self.write("proc/meminfo", "MemAvailable: 262144 kB")
        self.write("proc/sys/vm/swappiness", 190)
        source = """
getprop() { echo 1; }
setprop() { echo "$2"; }
sleep() { :; }
swapoff() { echo off >>calls; : > proc/swaps; echo 0 > "$SYS/disksize"; }
mkswap() { echo format >>calls; }
swapon() {
    echo on >>calls
    echo "$ZDEV partition 2621436 0 32758" > proc/swaps
    echo "[lz4]" > "$SYS/comp_algorithm"
}
""" + self.script("zram_tune").replace('! -b "$ZDEV"', '! -f "$ZDEV"')
        self.assertIn("deferred", self.shell(source))
        self.assertFalse((self.root / "calls").exists())
        self.write("proc/meminfo", "MemAvailable: 263168 kB")
        self.assertIn("active size=2684354560 algo=lz4 swap_kb=2621436 swappiness=120", self.shell(source))
        self.assertIn("already size=2684354560", self.shell(source))
        self.assertEqual((self.root / "calls").read_text(), "off\nformat\non\n")

    def charge(self, changes="", last=0, now=1800000000):
        self.write("sys/class/power_supply/usb/online", 1)
        for key, value in {"capacity": 70, "battery_charging_enabled": 0, "status": "Not charging"}.items():
            self.write("sys/class/power_supply/battery/" + key, value)
        self.write("proc/sys/vm/swappiness", 190)
        self.write("data/misc/rtx_battery/last_full_epoch", last)
        self.write("rtx_charge_maint_now", 0)
        source = f"clock={now}\n" + """
renice() { :; }
ionice() { :; }
getprop() { echo null; }
date() { echo "$clock"; }
stat() { echo "$generation"; }
settings() {
    if [ "$1" = get ]; then echo "$3" >>reads; cat "$3" || echo null
    else echo "$4" > "$3"; fi
}
setprop() { echo "$2"; }
generation=1
tick=0
sleep() {
    case "$1" in
        3) return ;;
        0.2) cp "$CTRLF" "$CHGF"; return ;;
    esac
    tick=$((tick+1))
    case "$tick" in
""" + changes + """
        *) exit 0 ;;
    esac
}
""" + self.script("charge_limit")
        return self.shell(source).splitlines()

    def test_charge_hysteresis_and_cache(self):
        states = self.charge("""
        1) echo 66 > "$CAPF" ;;
        2) echo 65 > "$CAPF" ;;
        3) echo 0 > "$USBF" ;;
        4) echo 1 > "$USBF"; echo 100 > rtx_charge_limit; generation=2 ;;
""")
        self.assertIn("hold:lim=70:res=65:pt=1:cap=70:chg=0:maint=0:last=1800000000:days=14", states)
        self.assertEqual([s.split(":")[0] for s in states], ["hold", "hold", "charge", "idle", "disabled"])
        self.assertEqual((self.root / "proc/sys/vm/swappiness").read_text().strip(), "120")
        self.assertEqual(len((self.root / "reads").read_text().splitlines()), 6)

    def test_auto_maintenance_and_cancel(self):
        states = self.charge("""
        1) echo 0 > rtx_charge_maint_now; generation=2 ;;
""", last=1800000000 - 14 * 86400)
        self.assertTrue(states[0].startswith("maint:lim=100"))
        self.assertIn("hold:lim=70", states[1])
        self.assertIn("last=1800000000", states[1])

    def test_manual_maintenance(self):
        states = self.charge("""
        1) echo 1 > rtx_charge_maint_now; generation=2 ;;
        2) echo 0 > rtx_charge_maint_now; generation=3 ;;
        3) echo 1 > rtx_charge_maint_now; generation=4 ;;
        4) echo 100 > "$CAPF"; echo Full > "$STATUSF"; clock=1800000600 ;;
""")
        self.assertEqual([s.split(":")[0] for s in states], ["hold", "maint", "hold", "maint", "hold"])
        self.assertIn("last=1800000600", states[-1])
        self.assertEqual((self.root / "rtx_charge_maint_now").read_text().strip(), "0")

    def test_dwell_completion(self):
        states = self.charge("""
        1) echo 100 > "$CAPF"; echo 1 > rtx_charge_maint_now; generation=2 ;;
        2) clock=1800000599 ;;
        3) clock=1800000600 ;;
""")
        self.assertIn("maint:lim=100", states[1])
        self.assertIn("last=1800000600", states[-1])
        self.assertTrue(states[-1].startswith("hold:"))

    def test_maintenance_disabled(self):
        self.write("rtx_charge_maint_days", 0)
        states = self.charge(last=1800000000 - 30 * 86400)
        self.assertIn("hold:lim=70", states[0])
        self.assertIn("days=0", states[0])

    def test_epoch_and_invalid_capacity(self):
        for last in ("1700000000000", "6044967296", "2147483648", "invalid", "0100000000"):
            self.assertIn("last=1800000000", self.charge(last=last)[0])
        self.assertIn("last=2147483647", self.charge(now=2147483647)[0])
        self.assertIn("last=0", self.charge(now=2147483648)[0])
        self.assertTrue(self.charge('        1) echo bad > "$CAPF" ;;')[-1].startswith("error:"))


if __name__ == "__main__":
    unittest.main()
