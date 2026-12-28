"""Optional desktop front end. All conversion lives in import_game and data_pack."""
from pathlib import Path
from queue import Empty, Queue
from threading import Thread
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from data_pack import DESTINATION


def choose(run, failure, desktop=None):
    try:
        root = tk.Tk()
    except tk.TclError as exc:
        raise RuntimeError(str(exc)) from exc

    root.title("FEZ³DS  |  Import game data")
    root.resizable(True, False)
    root.columnconfigure(0, weight=1)
    frame = ttk.Frame(root, padding=22)
    frame.grid(sticky="ew")
    frame.columnconfigure(0, weight=1)
    ttk.Label(frame, text="FEZ³DS", font=("Helvetica", 22, "bold")).grid(sticky="w")
    ttk.Label(frame, text="Convert your local copy of FEZ 1.12 for Nintendo 3DS.").grid(sticky="w")
    controls = []
    events = Queue()
    busy = False
    result = 0

    def entry(label):
        var = tk.StringVar()
        def browse():
            folder = filedialog.askdirectory(parent=root, title=label, mustexist=True)
            if folder:
                var.set(folder)
        row = frame.grid_size()[1]
        ttk.Label(frame, text=label).grid(row=row, columnspan=2, sticky="w", pady=(16, 5))
        box = ttk.Entry(frame, textvariable=var, width=52)
        box.grid(row=row + 1, column=0, sticky="ew")
        button = ttk.Button(frame, text="Choose…", command=browse)
        button.grid(row=row + 1, column=1, padx=(8, 0))
        controls.extend((box, button))
        return var

    game = entry("1. FEZ game folder or Content")
    sd = entry("2. Root of the SD card or Azahar’s sdmc folder")
    extra = entry("Optional second FEZ folder for both English and Russian")
    if desktop:
        game_path, sd_path = desktop.discover()
        game.set(game_path)
        sd.set(sd_path)
    hint = ("Installs game data, fez.3dsx and cias/FEZ-Mini.cia. Saves are kept." if desktop
            else "Only 3ds/fez/data will be updated. Saves stay in 3ds/fez.")
    ttk.Label(frame, text=hint).grid(
        columnspan=2, sticky="w", pady=(6, 16))
    status = tk.StringVar(value="Check both folders before installing." if desktop else "After importing, copy fez.3dsx to 3ds/fez on the same SD card.")
    bar = ttk.Progressbar(frame, mode="indeterminate")
    bar.grid(columnspan=2, sticky="ew")
    ttk.Label(frame, textvariable=status, wraplength=480).grid(
        columnspan=2, sticky="w", pady=(8, 16))
    buttons = ttk.Frame(frame)
    buttons.grid(columnspan=2, sticky="e")

    def change(active):
        nonlocal busy
        busy = active
        for widget in controls:
            widget.configure(state="disabled" if busy else "normal")
        if busy:
            bar.start(16)
        else:
            bar.stop()

    def poll():
        nonlocal result
        try:
            while True:
                kind, message = events.get_nowait()
                if kind == "progress":
                    status.set(message)
                    continue
                change(False)
                result = int(kind == "error")
                status.set("Check the selected folders and try again." if result else message)
                dialog = messagebox.showerror if result else messagebox.showinfo
                dialog("FEZ³DS", message, parent=root)
                return
        except Empty:
            root.after(100, poll)

    def start(check):
        if busy:
            return
        if not sd.get().strip() or not Path(sd.get()).expanduser().is_dir():
            messagebox.showerror("FEZ³DS", "Choose the root of your SD card.", parent=root)
            return
        if not check and (not game.get().strip() or not Path(game.get()).expanduser().is_dir()):
            messagebox.showerror("FEZ³DS", "Choose the FEZ installation or Content folder.", parent=root)
            return
        path = Path(sd.get()).expanduser().absolute() / DESTINATION
        source = None if check else Path(game.get())
        second = None if check or not extra.get().strip() else Path(extra.get().strip())
        if second and not second.expanduser().is_dir():
            messagebox.showerror("FEZ³DS", "Choose a second FEZ folder or leave the optional field empty.", parent=root)
            return
        if desktop and not check:
            if not messagebox.askokcancel("FEZ³DS", f"Install to {path.parents[2]}?\n\nExisting FEZ data, 3ds/fez/fez.3dsx and cias/FEZ-Mini.cia will be replaced. Saves are kept.", parent=root):
                return
        elif not check and path.exists() and not messagebox.askokcancel(
                "FEZ³DS", f"Replace imported game data in\n{path}?\n\nSaves and settings are kept.", parent=root):
            return

        def worker():
            try:
                def progress(msg):
                    events.put(("progress", msg))
                def convert(game, folder, report):
                    return run(game, folder, report, second)
                text = desktop.install(convert, source, path, progress) if desktop else convert(source, path, progress)
            except Exception as exc:
                events.put(("error", failure(exc)))
            else:
                events.put(("ok", text))
        change(True)
        Thread(target=worker).start()
        root.after(100, poll)

    for label, check in (("Verify SD", True), ("Install" if desktop else "Import", False)):
        button = ttk.Button(buttons, text=label, command=lambda flag=check: start(flag))
        button.pack(side="left", padx=(8, 0))
        controls.append(button)

    def close():
        if busy:
            messagebox.showinfo("FEZ³DS", "Please wait for the SD operation to finish.", parent=root)
        else:
            root.destroy()
    root.protocol("WM_DELETE_WINDOW", close)
    root.mainloop()
    return result
