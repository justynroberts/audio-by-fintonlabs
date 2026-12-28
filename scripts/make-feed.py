#!/usr/bin/env python3
"""Builds the signed update list and its downloads. Publishes nothing.

  make-feed.py <out folder> [--dist <folder of notarised .dmg files>] [--windows <folder from build-windows.ps1>] [--products <json>]

Mac bundles are taken from the notarised disk images, so what people install is what Apple checked.
The list is signed twice, with keys from the login keychain:
  updates.json.sig2  fintonlabs-update-key-2, the key that version 1.4 and later trust
  updates.json.sig   fintonlabs-update-key, the first key, which only moves copies older than 1.4 on to a newer app
"""
import argparse, hashlib, json, pathlib, shutil, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).resolve().parent.parent
a = argparse.ArgumentParser(); a.add_argument("out"); a.add_argument("--dist", default=HERE.parent / "dist"); a.add_argument("--windows"); a.add_argument("--products", default=HERE / "products.json")
a.add_argument("--serial", type=int, default=int(time.time())); a = a.parse_args()
out = pathlib.Path(a.out); out.mkdir(parents=True, exist_ok=True)
if any(out.iterdir()): sys.exit(f"{out} is not empty")
want = json.load(open(a.products)); run = lambda *c, **k: subprocess.run([str(x) for x in c], check=True, **k)

def entry(path, bundles):
    return {"file": path.name, "size": path.stat().st_size, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(), "bundles": bundles}

def mac(p, bundles):
    slug = p["name"].replace(" ", "-"); image = pathlib.Path(a.dist) / f"{slug}-{p['version']}-macOS.dmg"
    if not image.exists(): sys.exit(f"missing {image}")
    with tempfile.TemporaryDirectory() as t:
        t = pathlib.Path(t); m = t / "mnt"; stage = t / "stage"; m.mkdir(); stage.mkdir()
        run("hdiutil", "attach", "-quiet", "-nobrowse", "-readonly", "-mountpoint", m, image)
        try:
            for b in bundles:
                run("ditto", m / b, stage / b)
                run("codesign", "--verify", "--strict", "--deep", stage / b); run("xcrun", "stapler", "validate", "-q", stage / b)
        finally: run("hdiutil", "detach", "-quiet", m)
        z = out / f"{slug}-{p['version']}-mac.zip"; run("ditto", "-c", "-k", stage, z)
    return entry(z, bundles)

def windows(p):
    z = pathlib.Path(a.windows) / f"{p['name'].replace(' ', '-')}-{p['version']}-windows.zip"
    if not z.exists(): print(f"no Windows build of {p['name']} {p['version']}"); return None
    import zipfile
    tops = sorted({n.split("/")[0] for n in zipfile.ZipFile(z).namelist()}); shutil.copy(z, out / z.name)
    return entry(out / z.name, tops)

feed = {"schema": 1, "serial": a.serial, "app": dict(want["app"]), "products": []}
for p in [want["app"]] + want["products"]:
    e = {k: v for k, v in p.items() if k != "bundles"}
    is_app = p["id"] == "app"
    if not is_app or (pathlib.Path(a.dist) / f"Audio-by-Fintonlabs-{p['version']}-macOS.dmg").exists(): e["mac"] = mac(p, ["Audio by Fintonlabs.app"] if is_app else p["bundles"])
    if a.windows and (w := windows(p)): e["windows"] = w
    if is_app: feed["app"] = e
    else: feed["products"].append(e)
# the files people download by hand keep the same name for ever, so links to releases/latest never break
app_image = pathlib.Path(a.dist) / f"Audio-by-Fintonlabs-{want['app']['version']}-macOS.dmg"
if app_image.exists(): shutil.copy(app_image, out / "Audio-by-Fintonlabs-macOS.dmg")
if "windows" in feed["app"]:
    import zipfile
    (out / "Audio-by-Fintonlabs-Windows.exe").write_bytes(zipfile.ZipFile(out / feed["app"]["windows"]["file"]).read("Audio by Fintonlabs.exe"))
# and one per plug-in for Windows, for people who would rather copy it in themselves
for e in feed["products"]:
    if "windows" in e: shutil.copy(out / e["windows"]["file"], out / f"{e['name'].replace(' ', '-')}-Windows.zip")
listing = out / "updates.json"; listing.write_text(json.dumps(feed, indent=1) + "\n")
with tempfile.TemporaryDirectory() as t:
    run("cc", "-O2", "-c", HERE / "third_party/monocypher/monocypher.c", "-o", f"{t}/m.o"); run("c++", "-O2", "-std=c++17", HERE / "tools/sign.cpp", f"{t}/m.o", "-o", f"{t}/sign")
    trusted = {"sig2": (HERE / "src/PublicKey.h").read_text(), "sig": "0x56,0xef,0x37,0xf9,0xeb,0x9e,0x23,0xab,0xe9,0x35,0x68,0xbc,0xe9,0x30,0xe1,0x70,0x9b,0xb7,0x97,0x7e,0x44,0x42,0xb0,0xc6,0xb0,0x86,0x82,0x87,0x27,0xa4,0x60,0x05"}
    for ending, item in (("sig2", "fintonlabs-update-key-2"), ("sig", "fintonlabs-update-key")):
        key = subprocess.run(["security", "find-generic-password", "-s", item, "-w"], check=True, capture_output=True).stdout
        public = subprocess.run([f"{t}/sign", "public"], input=key, check=True, capture_output=True).stdout.decode()
        if trusted[ending].replace(" ", "") not in public.replace(" ", ""): sys.exit(f"{item} in the keychain is not the key the app trusts")
        (out / f"updates.json.{ending}").write_bytes(subprocess.run([f"{t}/sign", "file", str(listing)], input=key, check=True, capture_output=True).stdout)
print(f"{len(feed['products'])} products, {sum(f.stat().st_size for f in out.iterdir()) / 1e6:.0f} MB in {out}")
