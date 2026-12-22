"""Find new local recordings for a real, manually recorded Supreme session.

The recorder (OBS, Streamlabs or another tool) remains under the player's
control. A new file is a candidate, not proof of completion or gameplay.
"""
from pathlib import Path
import stat

from baseline_snapshot import linked
from evidence_archive import MAX_TOTAL
from manual_export import VIDEO_TYPES, reject_links, signature


def recording_snapshot(folder):
    folder = Path(folder).absolute()
    reject_links(folder)
    folder = folder.resolve(strict=True)
    if not folder.is_dir():
        raise ValueError("Choose the recording output folder.")
    entries = {}
    for path in folder.iterdir():
        if path.suffix.lower() not in VIDEO_TYPES:
            continue
        try:
            if linked(path):
                continue
            info = path.stat()
        except FileNotFoundError:
            continue
        if stat.S_ISREG(info.st_mode):
            entries[path.name] = signature(info)
    return entries


def new_recordings(folder, baseline):
    """Only brand-new filenames, never old recordings that were edited."""
    now = recording_snapshot(folder)
    return sorted(((name, info) for name, info in now.items()
                   if name not in baseline and 0 < info[2] <= MAX_TOTAL),
                  key=lambda row: (row[1][3], row[0]), reverse=True)


def confirmed_recording(folder, name, expected):
    folder = Path(folder).absolute()
    reject_links(folder)
    if Path(name).name != name or Path(name).suffix.lower() not in VIDEO_TYPES:
        raise ValueError("Invalid selected recording.")
    path = folder / name
    reject_links(path)
    if not path.is_file() or signature(path.stat()) != expected:
        raise ValueError("The recording changed. Stop recording, then refresh the list.")
    return path
