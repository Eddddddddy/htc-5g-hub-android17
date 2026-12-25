#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Synthetic host tests. No phone, flash utility, image or proprietary fixture needed."""
import gzip
import hashlib
import struct
import subprocess
import unittest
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


if __name__ == "__main__":
    unittest.main()
