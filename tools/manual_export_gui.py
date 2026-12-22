"""Small standalone front end for manual evidence export; no game or launcher access."""
import logging
from pathlib import Path
from queue import Empty, Queue
from threading import Thread
import tkinter as tk
from tkinter import filedialog, ttk

from manual_export import DIFFICULTIES, REGIONS, export_recording


class ManualExportWindow:
    def __init__(self, root):
        self.root = root
        self.root.title('SupremeCompanion · Local export')
        self.root.minsize(580, 355)
        self.root.columnconfigure(0, weight=1)
        self.root.protocol('WM_DELETE_WINDOW', self.close)
        self.video, self.replay, self.output = (tk.StringVar() for _ in range(3))
        self.region, self.difficulty, self.time = (tk.StringVar() for _ in range(3))
        self.status = tk.StringVar(value='Choose a finished recording to begin.')
        self.pending = False
        self.results = Queue()
        form = ttk.Frame(root, padding=18)
        form.grid(sticky='nsew')
        form.columnconfigure(1, weight=1)
        ttk.Label(form, text='Export a recorded run', font=('TkDefaultFont', 14, 'bold')).grid(
            row=0, columnspan=3, sticky='w', pady=(0, 6))
        ttk.Label(form, text='Creates a ZIP on your PC. Nothing is uploaded.').grid(
            row=1, columnspan=3, sticky='w', pady=(0, 12))
        self.file_row(form, 2, 'Recording', self.video, (('Video', ('*.mp4', '*.mkv')),))
        self.file_row(form, 3, 'Replay (optional)', self.replay, (('Replay', '*.dat'),))
        self.file_row(form, 4, 'Save ZIP as', self.output, (('ZIP', '*.zip'),), save=True)
        for row, label, var, values in ((5, 'Region (optional)', self.region, REGIONS),
                                        (6, 'Difficulty (optional)', self.difficulty, DIFFICULTIES)):
            ttk.Label(form, text=label).grid(row=row, column=0, sticky='w', pady=4)
            ttk.Combobox(form, state='readonly', values=('', *values), textvariable=var).grid(
                row=row, column=1, sticky='ew', padx=8)
        ttk.Label(form, text='Finish time (optional)').grid(row=7, column=0, sticky='w', pady=4)
        ttk.Entry(form, textvariable=self.time).grid(row=7, column=1, sticky='ew', padx=8)
        ttk.Label(form, text='e.g. 1:07.34').grid(row=7, column=2, sticky='w')
        self.action = ttk.Button(form, text='Export locally', command=self.start)
        self.action.grid(row=8, column=2, sticky='e', pady=(12, 4))
        ttk.Label(form, textvariable=self.status, wraplength=530).grid(
            row=9, columnspan=3, sticky='w', pady=(3, 0))

    def file_row(self, parent, row, label, variable, types, save=False):
        ttk.Label(parent, text=label).grid(row=row, column=0, sticky='w', pady=4)
        ttk.Entry(parent, textvariable=variable).grid(row=row, column=1, sticky='ew', padx=8)
        def select():
            if save:
                name = filedialog.asksaveasfilename(parent=self.root, initialfile='SSC-evidence.zip',
                                                     defaultextension='.zip', filetypes=types)
            else:
                name = filedialog.askopenfilename(parent=self.root, filetypes=types)
            if name:
                variable.set(name)
        ttk.Button(parent, text='Browse…', command=select).grid(row=row, column=2, sticky='ew')

    def start(self):
        if self.pending:
            return
        video, output = self.video.get().strip(), self.output.get().strip()
        if not video or not output:
            self.status.set('Choose a recording and a new ZIP destination.')
            return
        self.action.state(['disabled'])
        self.pending = True
        self.status.set('Copying and verifying…')
        options = dict(video=video, output=output, replay=self.replay.get().strip() or None,
                       region=self.region.get() or None, difficulty=self.difficulty.get() or None,
                       displayed_time=self.time.get().strip() or None)
        options.update(self.extra_export_options())
        Thread(target=self.run_export, args=(options,), daemon=True).start()
        self.root.after(70, self.check_results)

    def extra_export_options(self):
        return {}

    def run_export(self, options):
        try:
            export_recording(**options)
            message = 'ZIP saved: ' + Path(options['output']).name + '. Footage and eligibility are not verified.'
        except ValueError as exc:
            message = str(exc)
        except OSError:
            message = 'Could not save. Check the destination, available space and filesystem. No file was replaced.'
        except Exception:
            logging.exception('Unexpected local export error')
            message = 'Export failed. See the terminal for diagnostic details.'
        self.results.put(message)

    def check_results(self):
        try:
            message = self.results.get_nowait()
        except Empty:
            self.root.after(70, self.check_results)
            return
        self.status.set(message)
        self.pending = False
        self.action.state(['!disabled'])

    def close(self):
        if not self.pending:
            self.root.destroy()


if __name__ == '__main__':
    window = tk.Tk()
    ManualExportWindow(window)
    window.mainloop()
