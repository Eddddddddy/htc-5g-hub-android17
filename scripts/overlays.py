# SPDX-License-Identifier: Apache-2.0
"""Extract only the required files from private, read-only inputs."""
import configparser
import hashlib
import io
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OVERLAY = ROOT / "overlay"
sys.path.insert(0, str(OVERLAY / "scripts"))
import patch_bt_scs
import patch_mixer_xb


def read_file(root, name):
    # All names are fixed by the caller. debugfs opens the raw ext4 file read-only.
    if root.is_dir():
        target = (root / name).resolve()
        if root.resolve() not in target.parents:
            raise ValueError("Unexpected path outside extraction root")
        data = target.read_bytes()
    else:
        result = subprocess.run(["debugfs", "-R", "cat /" + name, str(root.resolve())],
                                check=True, capture_output=True)
        data = result.stdout
    if not data:
        raise ValueError(f"Missing or empty {name} in private input")
    return data


def unzip(data, name):
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        if archive.namelist().count(name) != 1 or archive.getinfo(name).file_size > 96 << 20:
            raise ValueError(f"Bad archive entry {name}")
        return archive.read(name)


def bluetooth(gsi):
    capex = read_file(gsi, "system/apex/com.android.bt.capex")
    payload = unzip(unzip(capex, "original_apex"), "apex_payload.img")
    with tempfile.TemporaryDirectory() as tmp:
        image = Path(tmp) / "payload"
        if ROOT in image.resolve().parents:
            raise ValueError("Choose TMPDIR outside the repository")
        image.write_bytes(payload)
        return read_file(image, "lib64/libbluetooth_jni.so")


def merge_manifest(source):
    tree = ET.fromstring(source)
    if tree.tag != "manifest" or tree.get("type") != "framework":
        raise ValueError("Expected an Android framework manifest")
    fragment = ROOT / "audio-bridge/vintf/audio_bridge_manifest_fragment.xml"
    nodes = ET.parse(fragment).getroot().findall("hal")
    if len(nodes) != 2:
        raise ValueError("Both audio factory declarations are required")
    for new in nodes:
        name = new.findtext("name")
        for old in tree.findall("hal"):
            if old.findtext("name") != name or old.get("format", "hidl") != "hidl":
                continue
            if (any((item.text or "").strip().startswith("@5.") for item in old.findall("fqname"))
                    or any((v.text or "").strip().startswith("5.") for v in old.findall("version"))):
                raise ValueError(f"Conflicting or already merged {name} 5.x")
        tree.append(new)
    # Retain the original document, comments, whitespace and unrelated services.
    head, end, tail = source.rpartition(b"</manifest>")
    if not end:
        raise ValueError("Expected an explicit manifest end tag")
    additions = b"".join(ET.tostring(node, encoding="utf-8") for node in nodes)
    result = head + additions + end + tail
    ET.fromstring(result)
    return result


def edit_init(source, repair=False, hide=True):
    raw = (OVERLAY / "init.rtx.rc.fragment").read_text()
    pieces = re.split(r"^# @(\w+)\n", raw, flags=re.M)
    blocks = dict(zip(pieces[1::2], pieces[2::2]))
    lines = source.decode().splitlines(keepends=True)
    if re.search(r"(?m)^\s*(?:service rtx_|setprop ro\.devicerev\s)", source.decode()):
        raise ValueError("Expected an unmodified init script")

    def unique(command):
        hits = [i for i, line in enumerate(lines) if line.strip() == command]
        if len(hits) != 1:
            raise ValueError(f"Expected one init anchor {command!r}")
        return hits[0]

    def action(pos):
        return next((s.strip() for s in reversed(lines[:pos]) if s.startswith(("on ", "service "))), "")

    early = unique("on early-init")
    post = unique("on post-fs")
    late = next((i for i in range(post + 1, len(lines))
                 if lines[i].startswith(("on ", "service "))), -1)
    user = unique("init_user0")
    wait = unique("wait_for_prop odsign.verification.done 1")
    zygote = unique("start zygote")
    if not (early < post < late < user < wait < zygote and lines[late].strip() == "on late-fs"
            and action(user) == "on post-fs-data" and action(wait) == action(zygote) == "on zygote-start"):
        raise ValueError("Unexpected Android init action order")
    lines.insert(wait + 1, blocks["bluetooth"])
    if repair:
        lines.insert(user, blocks["data"])
    lines.insert(late, blocks["mixer"] + "\n")
    lines.insert(early + 1, blocks["early"])
    return ("".join(lines).rstrip() + "\n\n" + blocks["bridge"] + (blocks["dsu"] if hide else "")).encode()


def properties(source, values):
    text = source.decode()
    for key, value in values.items():
        pattern = re.compile(r"^[ \t]*" + re.escape(key) + r"[ \t]*=.*$", re.M)
        if len(pattern.findall(text)) > 1:
            raise ValueError(f"Duplicate property {key}")
        replacement = key + "=" + value
        text, n = pattern.subn(replacement, text)
        if not n:
            text = text.rstrip("\n") + "\n" + replacement + "\n"
    return text.encode()


def prepare(args):
    props = configparser.ConfigParser(interpolation=None)
    props.read(OVERLAY / "props/rtx_overlay.prop")
    if props["system"]["ro.gsid.image_running"] != "true":
        raise ValueError("Missing persistent data block safeguard")
    gsi = args.gsi
    init = edit_init(read_file(gsi, "system/etc/init/hw/init.rc"), args.repair_empty_data,
                     not args.keep_dsu_ui)
    mixer = (args.mixer.read_bytes() if args.mixer else
             read_file(args.vendor, "etc/mixer_paths_tavil_xb.xml"))
    bt = args.bt.read_bytes() if args.bt else bluetooth(gsi)
    files = {
        "init.rc": init,
        "audioserver.rc": (OVERLAY / "audioserver.rc").read_bytes(),
        "framework.xml": merge_manifest(read_file(gsi, "system/etc/vintf/manifest.xml")),
        "system_build.prop": properties(read_file(gsi, "system/build.prop"), props["system"]),
        "product_build.prop": properties(read_file(gsi, "system/product/etc/build.prop"), props["product"]),
        "mixer_paths_tavil_xb.xml": patch_mixer_xb.patch(mixer, args.gain),
        "libbluetooth_jni.so": patch_bt_scs.patch(bt),
    }
    for name in ("rtx_bt_fix", "rtx_hide_dsu", "rtx_mixer_fix", "rtx_fix_data"):
        files[name + ".sh"] = (OVERLAY / "scripts" / (name + ".sh")).read_bytes()
    for name, buf in files.items():
        print(hashlib.sha256(buf).hexdigest(), name)
    return files
