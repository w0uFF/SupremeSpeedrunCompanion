from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from evidence_archive import verify
import manual_export as manual


class ManualExportTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.video = self.root / 'Ma course — privée.mp4'
        self.video.write_bytes(b'closed test recording bytes')
        self.replay = self.root / 'Sélection.dat'
        self.replay.write_bytes(b'optional test replay')
        self.out = self.root / 'evidence.zip'

    def test_roundtrip(self):
        result = manual.export_recording(self.video, self.out, replay=self.replay,
                                         region='Alpine', difficulty='Hard', displayed_time='1:07.34')
        self.assertTrue(result['integrity_matches_manifest'])
        self.assertFalse(result['eligibility_verified'])
        details = verify(self.out, include_manifest=True)['manifest']
        self.assertEqual((details['origin'], details['recording_mode']), ('imported', 'manual'))
        self.assertEqual((details['igt_final_ms'], details['track_id']), (67340, None))
        self.assertEqual(details['timing_provenance'], 'caller_supplied_unverified')
        self.assertEqual(details['capture_status'], 'unknown')
        with ZipFile(self.out) as archive:
            self.assertEqual(set(archive.namelist()), {'recording.mp4', 'replay.dat', 'manifest.json'})
            self.assertEqual(archive.read('recording.mp4'), self.video.read_bytes())
            self.assertEqual(archive.read('replay.dat'), self.replay.read_bytes())
            self.assertNotIn(str(self.root), archive.read('manifest.json').decode())
        self.assertFalse(list(self.root.glob('.ssc-local-*')))

    def test_cli_selected_recording_without_metadata(self):
        proc = subprocess.run([sys.executable, manual.__file__, self.video, self.out], capture_output=True,
                              text=True, timeout=15)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        details = verify(self.out, include_manifest=True)['manifest']
        self.assertEqual(details['attempt_status'], 'unknown')
        self.assertIsNone(details['igt_final_ms'])
        self.assertFalse(details['replay_available'])

    def test_existing_export_kept(self):
        self.out.write_bytes(b'previous export')
        with self.assertRaises(ValueError):
            manual.export_recording(self.video, self.out)
        self.assertEqual(self.out.read_bytes(), b'previous export')

    def test_read_failure_leaves_no_archive(self):
        self.replay.write_bytes(b'')
        with self.assertRaises(ValueError):
            manual.export_recording(self.video, self.out, replay=self.replay)
        self.assertFalse(self.out.exists())
        self.assertFalse(list(self.root.glob('.ssc-local-*')))
        self.assertTrue(self.video.exists())

    def test_changed_source_leaves_no_archive(self):
        with patch.object(manual, 'signature', side_effect=[(1,), (1,), (2,)]):
            with self.assertRaisesRegex(ValueError, 'changed during copying'):
                manual.export_recording(self.video, self.out)
        self.assertFalse(self.out.exists())

    def test_competing_output_is_not_replaced(self):
        create = manual.create_run
        def competing_writer(*args):
            result = create(*args)
            self.out.write_bytes(b'other process')
            return result
        with patch.object(manual, 'create_run', side_effect=competing_writer):
            with self.assertRaises(FileExistsError):
                manual.export_recording(self.video, self.out)
        self.assertEqual(self.out.read_bytes(), b'other process')
        self.assertFalse(list(self.root.glob('.ssc-local-*')))

    def test_rejects_bad_time_and_partial_category(self):
        self.assertEqual(manual.displayed_time_ms('2:01,4'), 121400)
        for kwargs in ({'displayed_time': '1:60.00'}, {'region': 'Forest'}, {'difficulty': 'Expert'}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                manual.export_recording(self.video, self.out, **kwargs)
        self.assertFalse(self.out.exists())

    def test_total_limit(self):
        with patch.object(manual, 'MAX_TOTAL', self.video.stat().st_size):
            with self.assertRaises(ValueError):
                manual.export_recording(self.video, self.out, replay=self.replay)
        self.assertFalse(self.out.exists())


if __name__ == '__main__':
    unittest.main()
