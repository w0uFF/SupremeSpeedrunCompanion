"""Use OBS hotkeys normally, then confirm a local manual-submission export."""

import argparse
from getpass import GetPassWarning, getpass
import json
import os
from pathlib import Path
import sys
import warnings

from manual_export import DIFFICULTIES, REGIONS, VIDEO_TYPES, export_recording, reject_links
from obs_recording import RecordingError, wait_for_recording


def recording_in_folder(reported, folder):
    if not reported.is_absolute() or reported.suffix.lower() not in VIDEO_TYPES:
        raise RecordingError("OBS must report an absolute MP4 or MKV recording.")
    reject_links(reported)
    resolved = reported.resolve(strict=True)
    if not resolved.is_relative_to(folder) or not resolved.is_file():
        raise RecordingError("OBS reported a recording outside the selected folder.")
    return resolved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recordings", type=Path, help="Local output directory already configured in OBS")
    parser.add_argument("output", type=Path, help="A new ZIP path")
    parser.add_argument("--port", type=int, default=4455)
    parser.add_argument("--timeout", type=int, default=900, help="Seconds to wait for a new complete recording")
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--region", choices=REGIONS)
    parser.add_argument("--difficulty", choices=DIFFICULTIES)
    parser.add_argument("--time", dest="displayed_time", metavar="M:SS.xx")
    args = parser.parse_args()
    try:
        if not sys.stdin.isatty():
            raise RecordingError("Run this adapter in a terminal to enter the password and confirm the file.")
        folder = args.recordings.absolute()
        reject_links(folder)
        folder = folder.resolve(strict=True)
        if not folder.is_dir() or args.output.suffix.lower() != ".zip" or os.path.lexists(args.output):
            raise RecordingError("Choose a local OBS folder and a new ZIP filename.")
        with warnings.catch_warnings():
            warnings.simplefilter("error", GetPassWarning)
            try:
                password = getpass("OBS WebSocket password (not saved): ")
            except GetPassWarning:
                raise RecordingError("The terminal cannot safely hide the password.") from None
        def ready():
            nonlocal password
            password = None
            print("Ready. Start and stop a NEW recording in OBS; check the game and audio in its preview.", flush=True)
        reported = wait_for_recording(args.port, password, args.timeout, ready)
        video = recording_in_folder(reported, folder)
        print(f"Finished recording: {str(video)!r}")
        if input("Type y to package this recording, or Enter to leave it untouched: ").strip().lower() != "y":
            print("Nothing exported.")
            return
        report = export_recording(video, args.output, replay=args.replay, region=args.region,
                                  difficulty=args.difficulty, displayed_time=args.displayed_time)
        print(json.dumps(report, indent=2))
    except (EOFError, KeyboardInterrupt):
        parser.exit(2, "\nSSC: Cancelled. Check OBS for any recording still running.\n")
    except (ValueError, RecordingError) as exc:
        parser.exit(2, f"SSC: {exc}\n")
    except OSError:
        parser.exit(2, "SSC: Could not read the recording or write a new ZIP. Check OBS and the destination.\n")


if __name__ == "__main__":
    main()
