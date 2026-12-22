import base64
from collections import deque
import hashlib
import json
from pathlib import Path
import sys
import tempfile
from threading import Thread
import unittest
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from manual_export import export_recording
from obs_export import recording_in_folder
from obs_recording import PREFIX, RecordingError, _observe, wait_for_recording


def event(state, active, path=None):
    return {"op": 5, "d": {"eventType": "RecordStateChanged", "eventData": {
        "outputState": PREFIX + state, "outputActive": active, "outputPath": path,
    }}}


class Frames:
    def __init__(self, packets):
        self.packets = deque(packets)

    def recv(self, timeout):
        if not self.packets:
            raise TimeoutError()
        return json.dumps(self.packets.popleft())


class ObserverTests(unittest.TestCase):
    def test_requires_start_after_subscribing(self):
        frames = Frames([event("STOPPED", False, "/old.mkv"), event("STARTED", True),
                         event("STOPPING", True), event("STOPPED", False, "/new.mkv")])
        self.assertEqual(_observe(frames, 1), Path("/new.mkv"))

    def test_no_archive_for_an_incomplete_recording(self):
        for events in [[], [event("STOPPED", False, "/old.mkv")], [event("STARTED", True)]]:
            with self.subTest(events=events), self.assertRaises(TimeoutError):
                _observe(Frames(events), 1)

    def test_paused_split_and_missing_path_are_rejected(self):
        cases = [
            event("PAUSED", True),
            {"op": 5, "d": {"eventType": "RecordFileChanged", "eventData": {}}},
            event("STOPPED", False),
            event("STARTED", True),
        ]
        for item in cases:
            with self.subTest(item=item), self.assertRaises(RecordingError):
                _observe(Frames([event("STARTED", True), item]), 1)

    def test_output_is_restricted_to_explicit_folder_and_extension(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp).resolve()
            recordings = path / "recordings"
            recordings.mkdir()
            movie = recordings / "new.MKV"
            movie.write_bytes(b"fixture")
            self.assertEqual(recording_in_folder(movie, recordings), movie)
            outside = path / "other.mkv"
            outside.write_bytes(b"outside")
            for candidate in [outside, recordings / ".." / outside.name, Path("new.MKV"),
                              recordings / "new.wav"]:
                with self.subTest(candidate=candidate), self.assertRaises(RecordingError):
                    recording_in_folder(candidate, recordings)
            alias = recordings / "link.mkv"
            try:
                alias.symlink_to(outside)
            except OSError:
                return
            with self.assertRaises(ValueError):
                recording_in_folder(alias, recordings)


class LoopbackTests(unittest.TestCase):
    def _handler(self, connection, path, observed, auth):
        connection.send(json.dumps({"op": 0, "d": {"rpcVersion": 1, **(
            {"authentication": {"salt": "demo-salt", "challenge": "demo-challenge"}} if auth else {}
        )}}))
        if not auth:
            try:
                observed.append(json.loads(connection.recv(timeout=2)))
            except Exception:
                pass
            return
        observed.append(json.loads(connection.recv(timeout=2)))
        connection.send(json.dumps({"op": 2, "d": {"negotiatedRpcVersion": 1}}))
        for frame in [event("STOPPED", False, "/ignored.mkv"), event("STARTED", True),
                      event("STOPPED", False, str(path))]:
            connection.send(json.dumps(frame))
        from websockets.exceptions import ConnectionClosedOK
        try:
            observed.append(json.loads(connection.recv(timeout=2)))
        except ConnectionClosedOK:
            pass

    def _serve(self, path, observed, auth):
        try:
            from websockets.sync.server import serve
        except ImportError:
            self.skipTest("optional websockets dependency unavailable")
        server = serve(lambda ws: self._handler(ws, path, observed, auth), "127.0.0.1", 0)
        thread = Thread(target=server.serve_forever)
        thread.start()
        self.addCleanup(thread.join, 4)
        self.addCleanup(server.shutdown)
        return server.socket.getsockname()[1]

    def test_authenticated_loopback_exports_original_bytes(self):
        observed = []
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp).resolve()
            media = folder / "test.mkv"
            media.write_bytes(b"fixture media bytes")
            port = self._serve(media, observed, True)
            ready = []
            path = wait_for_recording(port, "password", 4, lambda: ready.append(True))
            self.assertEqual(ready, [True])
            self.assertEqual(path, media)
            secret = base64.b64encode(hashlib.sha256(b"passworddemo-salt").digest())
            token = base64.b64encode(hashlib.sha256(secret + b"demo-challenge").digest()).decode()
            self.assertEqual(observed, [{"op": 1, "d": {"rpcVersion": 1, "eventSubscriptions": 64,
                                                         "authentication": token}}])
            result = folder / "out.zip"
            export_recording(recording_in_folder(path, folder), result)
            with ZipFile(result) as archive:
                matches = [name for name in archive.namelist() if name.endswith("/recording.mkv") or name == "recording.mkv"]
                self.assertEqual(len(matches), 1)
                self.assertEqual(archive.read(matches[0]), media.read_bytes())

    def test_refuses_unprotected_websocket_and_leaves_no_commands(self):
        packets = []
        port = self._serve(Path("/ignored.mkv"), packets, False)
        with self.assertRaisesRegex(RecordingError, "Enable password protection"):
            wait_for_recording(port, "not sent", 3, lambda: self.fail("unprotected connection armed"))
        self.assertEqual(packets, [])


if __name__ == "__main__":
    unittest.main()
