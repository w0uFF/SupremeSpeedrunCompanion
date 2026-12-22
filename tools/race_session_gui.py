"""Private first-course workflow for the player's existing recorder."""
import os
from pathlib import Path
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, ttk

from manual_export_gui import ManualExportWindow
from manual_export import signature
from race_session import recording_snapshot, new_recordings, confirmed_recording


class RaceSessionWindow(ManualExportWindow):
    def __init__(self, root):
        super().__init__(root)
        root.title("Supreme Speedrun Companion | Race session")
        root.minsize(630, 640)
        self.folder = tk.StringVar()
        self.candidate = tk.StringVar()
        self.baseline = None
        self.armed_folder = None
        self.candidates = {}
        self.reviewed = tk.BooleanVar()
        form = root.grid_slaves(row=0, column=0)[0]
        # Shift the existing exporter intact beneath the real-course workflow.
        for widget in form.grid_slaves():
            widget.grid_configure(row=int(widget.grid_info()["row"]) + 7)
            if isinstance(widget, ttk.Label):
                label = widget.cget("text")
                if label in ("Region (optional)", "Difficulty (optional)", "Finish time (optional)"):
                    widget.configure(text=label.replace(" (optional)", ""))
        ttk.Label(form, text="Record a real Time Attack", font=("TkDefaultFont", 16, "bold")).grid(
            row=0, columnspan=3, sticky="w", pady=(0, 6))
        ttk.Label(form, text="1. Choose your Streamlabs / OBS recording folder.").grid(
            row=1, columnspan=3, sticky="w")
        ttk.Entry(form, textvariable=self.folder).grid(row=2, column=0, columnspan=2, sticky="ew", pady=4)
        ttk.Button(form, text="Browse…", command=self.browse_folder).grid(row=2, column=2, sticky="ew")
        ttk.Button(form, text="Arm next run", command=self.arm).grid(row=3, column=0, sticky="ew")
        ttk.Label(form, text="2. Start recording, select track, race, show result, then stop.").grid(
            row=3, column=1, columnspan=2, sticky="w", padx=8)
        ttk.Button(form, text="Find new recording", command=self.scan).grid(row=4, column=0, sticky="ew", pady=4)
        self.selector = ttk.Combobox(form, state="readonly", textvariable=self.candidate)
        self.selector.grid(row=4, column=1, sticky="ew", padx=8)
        self.selector.bind("<<ComboboxSelected>>", self.select_candidate)
        ttk.Button(form, text="Play / review", command=self.open_video).grid(row=4, column=2, sticky="ew")
        ttk.Checkbutton(form, text="3. I checked the track selection, finish time and game audio in playback.",
                        variable=self.reviewed).grid(row=5, columnspan=3, sticky="w", pady=4)
        ttk.Separator(form).grid(row=6, columnspan=3, sticky="ew", pady=8)
        self.video.trace_add("write", lambda *_: self.reviewed.set(False))
        self.status.set("Arm before starting your recording. You can also browse an existing video.")

    def browse_folder(self):
        if self.pending:
            return
        path = filedialog.askdirectory(parent=self.root)
        if path:
            self.folder.set(path)
            self.baseline = None
            self.candidates = {}
            self.selector.configure(values=())
            self.candidate.set("")

    def arm(self):
        if self.pending:
            return
        try:
            if not self.folder.get().strip():
                raise ValueError("Choose your recorder's output folder first.")
            folder = Path(self.folder.get()).absolute()
            baseline = recording_snapshot(folder)
        except (ValueError, OSError) as exc:
            self.status.set(f"Cannot arm: {exc}")
            return
        self.armed_folder = folder
        self.baseline = baseline
        self.candidates = {}
        self.selector.configure(values=())
        self.candidate.set("")
        self.video.set("")
        self.reviewed.set(False)
        self.status.set("Armed. Start recording BEFORE selecting the track, then play and stop recording.")

    def scan(self):
        if self.pending:
            return
        try:
            if self.baseline is None or Path(self.folder.get()).absolute() != self.armed_folder:
                raise ValueError("Arm this recording folder first.")
            self.candidates = dict(new_recordings(self.armed_folder, self.baseline))
        except (ValueError, OSError) as exc:
            self.status.set(str(exc))
            return
        self.selector.configure(values=tuple(self.candidates))
        self.candidate.set("")
        self.video.set("")
        if len(self.candidates) == 1:
            self.candidate.set(next(iter(self.candidates)))
            self.select_candidate()
        elif self.candidates:
            self.status.set("Multiple new videos. Select your completed recording explicitly.")
        else:
            self.status.set("No new MP4/MKV found. Stop recording first, then try again.")

    def select_candidate(self, _event=None):
        if self.pending:
            return
        try:
            name = self.candidate.get()
            path = confirmed_recording(self.armed_folder, name, self.candidates[name])
        except (ValueError, OSError, KeyError) as exc:
            self.status.set(f"Select a finished recording: {exc}")
            return
        self.video.set(str(path))
        if not self.output.get().strip():
            self.output.set(str(path.with_suffix(".ssc.zip")))
        self.status.set("Review the original video and enter the actual course, difficulty and finish time.")

    def open_video(self):
        if self.pending:
            return
        try:
            path = Path(self.video.get()).absolute()
            if not self.video.get().strip() or not path.is_file():
                raise ValueError("Select a finished recording first.")
            if sys.platform == "win32":
                os.startfile(path)
            elif sys.platform == "darwin":
                subprocess.Popen(["open", str(path)])
            else:
                subprocess.Popen(["xdg-open", str(path)])
        except (ValueError, OSError) as exc:
            self.status.set(str(exc))

    def start(self):
        if self.pending:
            return
        if not self.reviewed.get():
            self.status.set("Check the original video, including game audio, before exporting.")
            return
        if not all(v.get().strip() for v in (self.region, self.difficulty, self.time)):
            self.status.set("Enter the actual region, difficulty and displayed finish time.")
            return
        # The manually browsed path is also allowed. A session candidate must
        # still match the exact file selected after stopping the recorder.
        name = self.candidate.get()
        if name and self.armed_folder is not None:
            try:
                selected = self.armed_folder / name
                if Path(self.video.get()).absolute() == selected:
                    confirmed_recording(self.armed_folder, name, self.candidates[name])
            except (ValueError, OSError, KeyError) as exc:
                self.status.set(f"Recording changed: {exc}")
                return
        try:
            self.expected_video_signature = signature(Path(self.video.get()).stat())
        except OSError:
            self.status.set('Select a readable recording.')
            return
        super().start()

    def extra_export_options(self):
        return {'expected_video_signature': self.expected_video_signature}


if __name__ == "__main__":
    root = tk.Tk()
    RaceSessionWindow(root)
    root.mainloop()
