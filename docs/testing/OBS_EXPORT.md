# OBS recording hand-off — optional development adapter

The recording stays under the player's control. While armed, the adapter listens for the next OBS recording that starts and stops in the same authenticated session. It does not start or stop recording, change scenes, inject into Supreme or change the community launcher. It connects only to OBS at 127.0.0.1. Nothing is sent to Speedrun.com.

1. In OBS, set up the game window and game audio. Choose MKV or MP4 in the recording output folder. Do not start the recording yet.
2. In **Tools → WebSocket Server Settings**, enable the server and keep authentication enabled. Use its local port (normally 4455). Do not expose it on the internet. See the [official OBS guide](https://obsproject.com/kb/remote-control-guide).
3. From Python 3.10+ in the checkout, install the optional adapter dependency in a virtual environment: `python -m pip install "websockets>=16,<17"`.
4. Run `python tools/obs_export.py "C:\Videos\Supreme" "SSC-evidence.zip"`. Enter the OBS WebSocket password at the hidden prompt. It is not stored.
5. After **Ready**, start OBS recording normally, play one run, then stop OBS recording. Confirm the displayed recording path to export. Auto-split or paused recordings and recordings already active before **Ready** are not accepted as a complete run. The existing [manual exporter](MANUAL_EXPORT.md) remains available.

The export contains the original recording bytes and optionally a DAT via `--replay`. Any region, difficulty and time entered via the CLI remain unverified. Check playback and audio before submitting manually. No release or competition eligibility is implied.

Developers: run `python tests/test_obs_recording.py -v`. The two loopback tests require the optional dependency and use a fake OBS endpoint. Real OBS and a real Community Launcher Time Attack are separate manual gates. Protocol: [OBS WebSocket 5](https://github.com/obsproject/obs-websocket/blob/master/docs/generated/protocol.md).
