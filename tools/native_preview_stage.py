"""Prepare the first in-game candidate in a fresh *disposable copy*.

This is developer staging, not a release installer. It cannot certify loader
provenance or G1 and deliberately cannot enable the recorder or patch the
original game. Only explicit, independently reviewed loader fingerprints may
be used. The native menu asset is staged outside the game until a real
installed-disabled/rollback smoke test is complete.
"""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import stat
import struct
import tempfile

from baseline_snapshot import fingerprint, linked, snapshot
from native_speedrun_menu import generate, MENU_PATH

ROOT=Path(__file__).resolve().parents[1]
MOD_ID="ssc-native-recorder"
DLL_NAME="SSCRecorderNative.dll"
MANIFEST=ROOT/"integrations/launcher/ssc_native_recorder/mod.json"
PROFILE=ROOT/"docs/engine/build-profile.json"
CORE=("Supreme.exe","Main_Menu.dll","Supreme_Game.dll","HMG_Kernel.dll")


def no_links_tree(root):
    for path in (root,*root.parents):
        if linked(path):raise ValueError("Choose a non-redirected game root.")
    for current,dirs,files in os.walk(root,followlinks=False):
        for name in (*dirs,*files):
            path=Path(current)/name
            info=path.lstat()
            if linked(path) or not (stat.S_ISDIR(info.st_mode) or stat.S_ISREG(info.st_mode)):
                raise ValueError(f"Unsupported filesystem entry: {name}")


def check_binary(path,expected):
    if linked(path) or not path.is_file() or path.stat().st_size>64*1024*1024:
        raise ValueError("Invalid native recorder binary.")
    raw=path.read_bytes()
    if hashlib.sha256(raw).hexdigest()!=expected:
        raise ValueError("Recorder binary fingerprint does not match the reviewed build.")
    if len(raw)<64 or raw[:2]!=b"MZ":raise ValueError("Recorder is not a PE32 DLL.")
    offset=struct.unpack_from("<I",raw,0x3c)[0]
    if offset+26>len(raw) or raw[offset:offset+4]!=b"PE\0\0":
        raise ValueError("Invalid recorder PE header.")
    machine=struct.unpack_from("<H",raw,offset+4)[0]
    characteristics=struct.unpack_from("<H",raw,offset+22)[0]
    magic=struct.unpack_from("<H",raw,offset+24)[0]
    if machine!=0x14c or magic!=0x10b or not characteristics&0x2000:
        raise ValueError("Recorder must be a Win32 DLL.")
    return raw


def verify_game(root,approved_loader):
    profile=json.loads(PROFILE.read_text())["files"]
    for name in CORE:
        item=fingerprint(root,name)
        if item.get("sha256") not in profile[name].values():
            raise ValueError(f"Unsupported game build: {name}.")
    item=fingerprint(root,"winmm.dll")
    if item.get("sha256")!=approved_loader:
        raise ValueError("Installed loader does not match an independently reviewed compatible build.")
    if not (root/".supreme"/"mods").is_dir():
        raise ValueError("Existing native-mod launcher layout not found.")
    if (root/".supreme"/"mods"/MOD_ID).exists():
        raise ValueError("The chosen source already has a candidate installed.")


def stage(source,copy,package,dll,approved_loader,approved_dll):
    source,copy,package,dll=map(lambda p:Path(p).absolute(),(source,copy,package,dll))
    for value in (approved_loader,approved_dll):
        if not re.fullmatch("[0-9a-f]{64}",value):
            raise ValueError("Expected reviewed lowercase SHA256 fingerprints.")
    if (copy.exists() or package.exists() or copy==package or copy.is_relative_to(source)
            or source.is_relative_to(copy) or package.is_relative_to(copy)
            or package.is_relative_to(source) or copy.is_relative_to(package)):
        raise ValueError("Choose two new folders outside the original game.")
    for directory in (copy.parent,package.parent):
        if not directory.is_dir() or any(linked(p) for p in (directory,*directory.parents)):
            raise ValueError("Use real existing destination parents.")
    no_links_tree(source)
    verify_game(source,approved_loader)
    raw=check_binary(dll,approved_dll)
    before=snapshot(source)
    with tempfile.TemporaryDirectory(prefix="ssc-game-plan-",dir=package.parent) as temp:
        asset=Path(temp)/"ID_MAIN_MENU.txt"
        generate(source,asset)
        # All input validations succeeded. New directories only, never
        # replace or delete an original. Partial copies are kept for review.
        shutil.copytree(source,copy,symlinks=False)
        verify_game(copy,approved_loader)
        if snapshot(copy)!=before or snapshot(source)!=before:
            raise ValueError("Source or copy changed during staging. Do not launch the candidate.")
        package.mkdir()
        (package/"ID_MAIN_MENU.txt").write_bytes(asset.read_bytes())
        mod=copy/".supreme"/"mods"/MOD_ID
        mod.mkdir()
        (mod/DLL_NAME).write_bytes(raw)
        (mod/"mod.json").write_bytes(MANIFEST.read_bytes())
        report={"schema":1,"loader_sha256":approved_loader,"dll_sha256":approved_dll,
                "mode":"installed_disabled_candidate","baseline":before,
                "menu_staged_outside_game":True,"recorder_enabled":False,
                "runtime_verified":False,"loader_gate_passed":False}
        (package/"staging-report.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
    return report


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("source","copy","package","dll"):p.add_argument(name,type=Path)
    p.add_argument("--approved-loader",required=True)
    p.add_argument("--approved-dll",required=True)
    a=p.parse_args()
    try:print(json.dumps(stage(**vars(a)),indent=2))
    except (OSError,ValueError,KeyError) as exc:p.exit(2,f"SSC: {exc}\n")
