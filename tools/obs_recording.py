"""Receive the next complete local OBS recording without controlling OBS."""

import base64
import hashlib
import json
from pathlib import Path
from time import monotonic

HANDSHAKE_TIMEOUT = 5
OUTPUT_EVENTS = 1 << 6
PREFIX = "OBS_WEBSOCKET_OUTPUT_"


class RecordingError(Exception):
    pass


def _digest(value):
    return base64.b64encode(hashlib.sha256(value.encode("utf-8")).digest()).decode("ascii")


def _receive(connection, timeout):
    message = connection.recv(timeout=timeout)
    if not isinstance(message, str):
        raise RecordingError("Expected OBS WebSocket 5 JSON.")
    try:
        envelope = json.loads(message)
    except ValueError:
        raise RecordingError("OBS sent an invalid message.") from None
    if not isinstance(envelope, dict) or type(envelope.get("op")) is not int or not isinstance(envelope.get("d"), dict):
        raise RecordingError("OBS sent an unexpected message.")
    return envelope["op"], envelope["d"]


def _identify(connection, password):
    opcode, hello = _receive(connection, HANDSHAKE_TIMEOUT)
    authentication = hello.get("authentication")
    if opcode != 0 or type(hello.get("rpcVersion")) is not int or hello["rpcVersion"] < 1:
        raise RecordingError("Expected OBS WebSocket protocol 5.")
    if not isinstance(authentication, dict) or not all(
        isinstance(authentication.get(key), str) and authentication[key] for key in ("salt", "challenge")
    ):
        raise RecordingError("Enable password protection in OBS WebSocket settings.")
    if not password:
        raise RecordingError("Enter the OBS WebSocket password.")
    secret = _digest(password + authentication["salt"])
    connection.send(json.dumps({"op": 1, "d": {
        "rpcVersion": 1,
        "authentication": _digest(secret + authentication["challenge"]),
        "eventSubscriptions": OUTPUT_EVENTS,
    }}))
    opcode, identified = _receive(connection, HANDSHAKE_TIMEOUT)
    if opcode != 2 or type(identified.get("negotiatedRpcVersion")) is not int or identified["negotiatedRpcVersion"] != 1:
        raise RecordingError("OBS WebSocket did not complete authentication.")


def _observe(connection, timeout):
    deadline = monotonic() + timeout
    started = False
    while (remaining := deadline - monotonic()) > 0:
        opcode, payload = _receive(connection, remaining)
        if opcode != 5:
            continue
        event = payload.get("eventType")
        if event == "RecordFileChanged" and started:
            raise RecordingError("OBS split the recording. Keep the originals and choose a file manually.")
        if event != "RecordStateChanged":
            continue
        data = payload.get("eventData")
        if not isinstance(data, dict):
            raise RecordingError("OBS did not provide a recording state.")
        state, active = data.get("outputState"), data.get("outputActive")
        if state == PREFIX + "STARTED" and active is True:
            if started:
                raise RecordingError("OBS reported a second recording start. Choose a file manually.")
            started = True
        elif started and state in {PREFIX + "PAUSED", PREFIX + "RESUMED"}:
            raise RecordingError("OBS paused the recording. Keep the original and inspect it manually.")
        elif started and state == PREFIX + "STOPPED" and active is False:
            path = data.get("outputPath")
            if not isinstance(path, str) or not path:
                raise RecordingError("OBS stopped without reporting a finished recording.")
            return Path(path)
    raise TimeoutError("No complete OBS recording was received in time.")


def wait_for_recording(port, password, timeout, on_ready):
    if not 1 <= port <= 65535 or not 1 <= timeout <= 7200:
        raise RecordingError("Invalid local OBS port or recording timeout.")
    try:
        from websockets.exceptions import WebSocketException
        from websockets.sync.client import connect
    except ImportError:
        raise RecordingError('Install the optional OBS adapter dependency: websockets>=16,<17.') from None
    try:
        with connect(f"ws://127.0.0.1:{port}", proxy=None, open_timeout=HANDSHAKE_TIMEOUT,
                     close_timeout=1, compression=None, max_size=65536) as connection:
            _identify(connection, password)
            on_ready()
            return _observe(connection, timeout)
    except TimeoutError:
        raise RecordingError("OBS took too long to respond or did not finish a new recording.") from None
    except (OSError, WebSocketException):
        raise RecordingError("OBS WebSocket disconnected or authentication failed. Originals remain in OBS.") from None
