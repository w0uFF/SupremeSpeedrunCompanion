import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import native_preview_stage as staging
from native_preview_stage import check_binary, MANIFEST


class NativeStageTests(unittest.TestCase):
    def test_manifest_opt_in(self):
        manifest=json.loads(MANIFEST.read_text())
        self.assertFalse(manifest["configuration"]["recorder_enabled"])
        self.assertEqual(manifest["dlls"][0]["enable_if"],"recorder_enabled")
        self.assertEqual(manifest["dlls"][0]["initialize"],"SSCInitialize")
        self.assertEqual(manifest["rules"],[])
    def test_reject_wrong_pe_architecture_and_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"candidate.dll"
            raw=bytearray(128);raw[:2]=b"MZ"
            struct.pack_into("<I",raw,0x3c,64);raw[64:68]=b"PE\0\0"
            struct.pack_into("<H",raw,68,0x14c);struct.pack_into("<H",raw,86,0x2000)
            struct.pack_into("<H",raw,88,0x10b)
            path.write_bytes(raw)
            self.assertEqual(check_binary(path,hashlib.sha256(raw).hexdigest()),raw)
            with self.assertRaises(ValueError):check_binary(path,"0"*64)
            struct.pack_into("<H",raw,68,0x8664);path.write_bytes(raw)
            with self.assertRaises(ValueError):check_binary(path,hashlib.sha256(raw).hexdigest())
    def test_stages_disabled_only_in_copy(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp).resolve()
            original=base/"original";original.mkdir()
            (original/".supreme"/"mods").mkdir(parents=True)
            profile={"files":{}}
            for name in (*staging.CORE,"winmm.dll"):
                raw=name.encode()
                (original/name).write_bytes(raw)
                profile["files"][name]={"reference":hashlib.sha256(raw).hexdigest()}
            profile_path=base/"profile.json";profile_path.write_text(json.dumps(profile))
            dll=base/"native.dll"
            raw=bytearray(128);raw[:2]=b"MZ"
            struct.pack_into("<I",raw,0x3c,64);raw[64:68]=b"PE\0\0"
            struct.pack_into("<H",raw,68,0x14c);struct.pack_into("<H",raw,86,0x2000)
            struct.pack_into("<H",raw,88,0x10b);dll.write_bytes(raw)
            menu=original/staging.MENU_PATH;menu.parent.mkdir(parents=True);menu.write_bytes(b"fixture menu")
            def fake_generator(src,out):
                self.assertEqual((src/staging.MENU_PATH).read_bytes(),b"fixture menu")
                out.write_bytes(b"new test menu")
            copy=base/"copy";package=base/"package"
            with patch.object(staging,"PROFILE",profile_path),patch.object(staging,"generate",fake_generator):
                report=staging.stage(original,copy,package,dll,profile["files"]["winmm.dll"]["reference"],hashlib.sha256(raw).hexdigest())
                self.assertFalse(report["loader_gate_passed"])
                self.assertFalse(report["recorder_enabled"])
                self.assertFalse((original/".supreme"/"mods"/staging.MOD_ID).exists())
                staged=copy/".supreme"/"mods"/staging.MOD_ID
                self.assertEqual((staged/staging.DLL_NAME).read_bytes(),raw)
                self.assertFalse(json.loads((staged/"mod.json").read_text())["configuration"]["recorder_enabled"])
                self.assertEqual(menu.read_bytes(),b"fixture menu")
                self.assertEqual((copy/staging.MENU_PATH).read_bytes(),b"fixture menu")
                self.assertEqual((package/"ID_MAIN_MENU.txt").read_bytes(),b"new test menu")
                with self.assertRaises(ValueError):
                    staging.stage(original,copy,package,dll,profile["files"]["winmm.dll"]["reference"],hashlib.sha256(raw).hexdigest())
if __name__=="__main__":unittest.main()
