# Manual evidence export — development tool

With Python 3 and Tk installed, run `python tools/manual_export_gui.py` from the repository. Choose an existing MP4 or MKV recording, an optional native DAT replay, and a new ZIP destination. Player-entered course, difficulty and finish time are optional and remain unverified.

The command-line adapter uses the same exporter:

```text
python tools/manual_export.py "my race.mp4" "SSC-evidence.zip" --region Alpine --difficulty Hard --time 1:07.34
```

The exporter works with an explicit finished recording and builds a ZIP using the existing evidence archive format. It preserves the input files, omits original paths and filenames from the ZIP manifest, does not overwrite an existing ZIP, and commits only after integrity verification. Use an owner-controlled destination on a local filesystem that supports hardlinks. The existing 1 GiB archive limit applies, with up to 32 MiB for an optional DAT. Temporary staging may require roughly twice the input size in free space.

Nothing is uploaded. This tool neither records gameplay nor checks playback, track, timing or competition eligibility. Keep the original video and follow the current submission rules. No launcher, installation, game changes or game data is shipped.

Tests: `python tests/test_manual_export.py -v` or CTest `P0_manual_export`.
