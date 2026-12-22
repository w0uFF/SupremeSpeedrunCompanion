from pathlib import Path
import sys
import tempfile
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from manual_export import export_recording
from race_session import recording_snapshot, new_recordings, confirmed_recording


class RaceSessionTests(unittest.TestCase):
    def test_only_new_video_candidates(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            old = root / "old.mp4"
            old.write_bytes(b"old")
            before = recording_snapshot(root)
            old.write_bytes(b"updated")
            (root / "empty.mp4").touch()
            (root / "audio.wav").write_bytes(b"audio")
            (root / "dir.mp4").mkdir()
            (root / "fresh.MKV").write_bytes(b"new")
            self.assertEqual([x[0] for x in new_recordings(root, before)], ["fresh.MKV"])

    def test_changed_candidate_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            before = recording_snapshot(root)
            movie = root / "race.mp4"
            movie.write_bytes(b"first")
            name, info = new_recordings(root, before)[0]
            self.assertEqual(confirmed_recording(root, name, info), movie)
            movie.write_bytes(b"more frames")
            with self.assertRaises(ValueError):
                confirmed_recording(root, name, info)

    def test_export_refuses_changed_signature(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            before = recording_snapshot(root)
            movie = root / 'race.mp4'
            movie.write_bytes(b'initial')
            _, info = new_recordings(root, before)[0]
            movie.write_bytes(b'changed later')
            target = root / 'run.zip'
            with self.assertRaisesRegex(ValueError, 'after review'):
                export_recording(movie, target, expected_video_signature=info)
            self.assertFalse(target.exists())

    def test_path_escape_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(ValueError):
                confirmed_recording(Path(tmp).resolve(), "../escape.mp4", None)

    def test_multi_candidate_preserved(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            before = recording_snapshot(root)
            for name in ("run1.mp4", "run2.mkv"):
                (root / name).write_bytes(b"run")
            self.assertEqual(set(dict(new_recordings(root, before))), {"run1.mp4", "run2.mkv"})

    def test_export_preserves_original_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            before = recording_snapshot(root)
            movie = root / "race.mp4"
            movie.write_bytes(b"movie fixture")
            name, info = new_recordings(root, before)[0]
            path = confirmed_recording(root, name, info)
            target = root / "run.zip"
            export_recording(path, target, region="Alpine", difficulty="Hard", displayed_time="1:23.45")
            original_zip = target.read_bytes()
            with ZipFile(target) as z:
                videos = [n for n in z.namelist() if n.endswith("recording.mp4")]
                self.assertEqual(len(videos), 1)
                self.assertEqual(z.read(videos[0]), movie.read_bytes())
            with self.assertRaises(ValueError):
                export_recording(path, target)
            self.assertEqual(target.read_bytes(), original_zip)


if __name__ == "__main__":
    unittest.main()
