"""Package an explicitly selected recording, without claiming verified gameplay."""
import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import stat
import tempfile
from uuid import uuid4

from archive_publish import create_run
from baseline_snapshot import linked
from evidence_archive import MAX_TOTAL
from evidence_inventory import safe_name

REGIONS = ('Alpine', 'Forest', 'Village')
DIFFICULTIES = ('Easy', 'Medium', 'Hard')
VIDEO_TYPES = ('.mp4', '.mkv')
REPLAY_LIMIT = 32 * 1024**2
CHUNK = 1024 * 1024


def displayed_time_ms(text):
    if text is None:
        return None
    match = re.fullmatch(r'([0-9]{1,3}):([0-5][0-9])[.,]([0-9]{1,3})', text)
    if not match:
        raise ValueError('Enter the displayed time as M:SS.xx, or leave it blank.')
    minutes, seconds, fraction = match.groups()
    return (int(minutes) * 60 + int(seconds)) * 1000 + int(fraction.ljust(3, '0'))


def reject_links(path):
    if any(linked(part) for part in (path, *path.parents)):
        raise ValueError('Choose a file or folder that is not redirected through a link.')


def copy_selected(source, target, maximum, expected_signature=None):
    reject_links(source)
    before = source.stat()
    if not stat.S_ISREG(before.st_mode) or not 1 <= before.st_size <= maximum:
        raise ValueError('Selected file is empty, oversized, or not a regular file.')
    expected = signature(before)
    if expected_signature is not None and expected != expected_signature:
        raise ValueError('Selected recording changed after review. Refresh and review it again.')
    transferred = 0
    with source.open('rb') as original, target.open('xb') as copy:
        if signature(os.fstat(original.fileno())) != expected:
            raise ValueError('File changed before copying. Close your recorder and try again.')
        while block := original.read(CHUNK):
            transferred += len(block)
            if transferred > before.st_size or transferred > maximum:
                raise ValueError('File grew during copying. Close your recorder and try again.')
            copy.write(block)
        if transferred != before.st_size or signature(os.fstat(original.fileno())) != expected:
            raise ValueError('File changed during copying. Close your recorder and try again.')
    if signature(source.stat()) != expected:
        raise ValueError('File changed during copying. Close your recorder and try again.')
    return transferred


def signature(info):
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns


def export_recording(video, output, *, replay=None, region=None, difficulty=None, displayed_time=None, expected_video_signature=None):
    """Use a private working directory; expose only a complete, verified ZIP."""
    video, output = Path(video).absolute(), Path(output).absolute()
    if video.suffix.lower() not in VIDEO_TYPES:
        raise ValueError('Choose an MP4 or MKV recording.')
    if output.suffix.lower() != '.zip':
        raise ValueError('The destination must be a ZIP file.')
    safe_name(output.name)
    reject_links(output.parent)
    if not output.parent.is_dir() or os.path.lexists(output):
        raise ValueError('Choose an existing folder and a new ZIP filename.')
    if (region is None) != (difficulty is None) or (region is not None and
            (region not in REGIONS or difficulty not in DIFFICULTIES)):
        raise ValueError('Choose a region and difficulty together, or leave both blank.')
    time_ms = displayed_time_ms(displayed_time)
    if replay is not None:
        replay = Path(replay).absolute()
        if replay.suffix.lower() != '.dat':
            raise ValueError('Choose an optional replay in DAT format.')
    origin = {'run_id': uuid4().hex, 'session_id': uuid4().hex,
              'created_utc': datetime.now(timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'),
              'mod_build': 'ssc-manual-export/1', 'origin': 'imported',
              'recording_mode': 'manual', 'attempt_status': 'finished' if time_ms is not None else 'unknown',
              'capture_status': 'unknown', 'track_name': region, 'difficulty': difficulty,
              'igt_final_ms': time_ms,
              'warnings': ['Recording imported by the player; media playback and menu evidence were not checked.']}
    with tempfile.TemporaryDirectory(prefix='.ssc-local-', dir=output.parent) as tmp:
        work = Path(tmp)
        stage = work / 'files'
        stage.mkdir()
        video_name = 'recording' + video.suffix.lower()
        remaining = MAX_TOTAL - copy_selected(video, stage / video_name, MAX_TOTAL, expected_video_signature)
        entries = {video_name: 'video'}
        if replay is not None:
            copy_selected(replay, stage / 'replay.dat', min(REPLAY_LIMIT, remaining))
            entries['replay.dat'] = 'replay'
        verified = work / 'export.zip'
        report = create_run(stage, entries, verified, origin)
        # Work and destination share a filesystem. Never overwrite an existing export.
        os.link(verified, output)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('video', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--replay', type=Path)
    parser.add_argument('--region', choices=REGIONS)
    parser.add_argument('--difficulty', choices=DIFFICULTIES)
    parser.add_argument('--time', metavar='M:SS.xx', dest='displayed_time')
    args = parser.parse_args()
    try:
        report = export_recording(**vars(args))
    except ValueError as exc:
        parser.exit(2, f'SSC: {exc}\n')
    except OSError:
        parser.exit(2, 'SSC: Could not read the recording or create a new export. '
                    'Check the destination, free space and filesystem. No existing export was replaced.\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
