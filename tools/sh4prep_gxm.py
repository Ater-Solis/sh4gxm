#!/usr/bin/env python3
"""
Silent Hill 4 Vita (native sceGxm) Data Preparer — GUI + CLI.
Zero external Python dependencies (Python 3 stdlib only).

Verifies the PC GOG v5 (80750) installation of Silent Hill 4, copies
SILENT HILL 4.exe, data/, demo/, movie/, and sound/ into <out>/sh4/,
generates the SH4FILES1 files.idx inventory, cleans stale legacy cache files,
and writes sh4vita.json.
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import threading
from pathlib import Path

EXE_NAME = "SILENT HILL 4.exe"
EXE_SHA256 = "cf7081a6c78dbe51f6dc2e1c9bd978d8486f1d7b59d7a3b88e027c9b39f21dd0"
DIRS = ["data", "demo", "movie", "sound"]
LANGUAGES = ["English", "French", "German", "Italian", "Spanish"]
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
VERSION = "1.0.0-gxm"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def safe_index_path(rel_posix: str) -> bool:
    if not rel_posix or len(rel_posix) > 440:
        return False
    if any(ord(c) < 32 or ord(c) == 127 or c in ("\\", ":") for c in rel_posix):
        return False
    if any(part in ("", ".", "..") for part in rel_posix.split("/")):
        return False
    return rel_posix == EXE_NAME or any(rel_posix.startswith(f"{d}/") for d in DIRS)


def encode_files_idx(files: list[tuple[Path, Path]]) -> tuple[str, int]:
    if not files or len(files) > 8192:
        raise ValueError("Invalid game file inventory")
    lines: list[str] = []
    total = 0
    has_exe = False
    for src, rel in files:
        name = rel.as_posix()
        if not safe_index_path(name):
            raise ValueError(f"Unsafe inventory path: {name}")
        size = src.stat().st_size
        total += size
        if total > (1 << 40):
            raise ValueError("Total game size overflow")
        if name == EXE_NAME:
            has_exe = True
        lines.append(f"{size}\t{name}\n")
    if not has_exe:
        raise ValueError(f"Missing {EXE_NAME} in inventory")
    payload = "".join(lines)
    h = FNV_OFFSET
    mask = 0xFFFFFFFFFFFFFFFF
    for b in payload.encode("utf-8"):
        h = ((h ^ b) * FNV_PRIME) & mask
    return f"SH4FILES1\n{payload}END\t{len(files)}\t{total}\t{h:016x}\n", total


def check_installation(game_dir: Path) -> dict:
    exe = game_dir / EXE_NAME
    if not exe.is_file():
        raise FileNotFoundError(f"{EXE_NAME} not found in {game_dir}")
    digest = sha256_file(exe)
    if digest != EXE_SHA256:
        raise ValueError(
            f"Unsupported version (SHA-256 {digest}).\n"
            f"Use the PC GOG release 1.0 gog v5 (80750): {EXE_SHA256}"
        )
    files: list[tuple[Path, Path]] = [(exe, Path(EXE_NAME))]
    for d in DIRS:
        root = game_dir / d
        if not root.is_dir():
            raise FileNotFoundError(f"Missing folder '{d}' in {game_dir}")
        for cur, dirs, fnames in os.walk(root):
            dirs.sort()
            fnames.sort()
            cur_p = Path(cur)
            rel_root = cur_p.relative_to(game_dir)
            for fn in fnames:
                files.append((cur_p / fn, rel_root / fn))
    total_bytes = sum(src.stat().st_size for src, _ in files)
    return {"files": files, "bytes": total_bytes}


def cleanup_legacy_caches(dst_root: Path) -> None:
    """Remove stale vitaGL or old writable shader caches; GXM shaders live in app0:."""
    p = dst_root / "shaders.bin"
    if p.is_file():
        p.unlink(missing_ok=True)
    stale_dir = dst_root / "gxmcache"
    if stale_dir.is_dir():
        shutil.rmtree(stale_dir, ignore_errors=True)


def prepare(
    plan: dict,
    out_dir: Path,
    language: str = "English",
    progress=None,
) -> Path:
    if language not in LANGUAGES:
        raise ValueError(f"Unsupported language '{language}' (choose from {', '.join(LANGUAGES)})")

    dst_root = out_dir / "sh4"
    dst_root.mkdir(parents=True, exist_ok=True)
    cleanup_legacy_caches(dst_root)

    index_text, indexed_bytes = encode_files_idx(plan["files"])
    if indexed_bytes != plan["bytes"]:
        raise RuntimeError("Game files changed since selection; please re-run check.")

    done = 0
    total = plan["bytes"]
    for src, rel in plan["files"]:
        dst = dst_root / rel
        size = src.stat().st_size
        if progress:
            progress(done, total, rel.as_posix())
        same = dst.is_file() and dst.stat().st_size == size
        if same and rel == Path(EXE_NAME):
            same = sha256_file(dst) == EXE_SHA256
        if not same:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
        done += size

    if done != indexed_bytes:
        raise RuntimeError("Game files changed during preparation; please run again.")

    (dst_root / "files.idx").write_text(index_text, encoding="utf-8", newline="\n")
    if progress:
        progress(done, total, "files.idx")

    manifest = {
        "format": 1,
        "backend": "gxm",
        "exe_sha256": EXE_SHA256,
        "language": language,
        "file_index": "files.idx",
        "files": len(plan["files"]),
        "bytes": plan["bytes"],
        "created_by": f"sh4prep_gxm {VERSION}",
    }
    (dst_root / "sh4vita.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    if progress:
        progress(total, total, "sh4vita.json")
    return dst_root


def run_gui() -> int:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    root = tk.Tk()
    root.title(f"Silent Hill 4 Vita (GXM) Preparer {VERSION}")
    root.resizable(False, False)

    game_var = tk.StringVar()
    out_var = tk.StringVar()
    lang_var = tk.StringVar(value="English")
    status_var = tk.StringVar(
        value="Select your Silent Hill 4 PC (GOG v5) folder and an output folder (copy result to ux0:data/sh4/)."
    )

    frm = ttk.Frame(root, padding=14)
    frm.grid(sticky="nsew")

    ttk.Label(frm, text="SH4 PC folder (containing SILENT HILL 4.exe):").grid(row=0, column=0, sticky="w")
    ttk.Entry(frm, textvariable=game_var, width=52).grid(row=1, column=0, padx=(0, 6))
    ttk.Button(
        frm, text="Browse...",
        command=lambda: game_var.set(filedialog.askdirectory(title="Select SH4 PC folder") or game_var.get()),
    ).grid(row=1, column=1)

    ttk.Label(frm, text="Output folder (creates sh4/ inside it):").grid(row=2, column=0, sticky="w", pady=(8, 0))
    ttk.Entry(frm, textvariable=out_var, width=52).grid(row=3, column=0, padx=(0, 6))
    ttk.Button(
        frm, text="Browse...",
        command=lambda: out_var.set(filedialog.askdirectory(title="Select Output folder") or out_var.get()),
    ).grid(row=3, column=1)

    opt = ttk.Frame(frm)
    opt.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(10, 4))
    ttk.Label(opt, text="Game language:").pack(side="left")
    ttk.Combobox(opt, textvariable=lang_var, values=LANGUAGES, state="readonly", width=12).pack(side="left", padx=(6, 0))

    bar = ttk.Progressbar(frm, length=460, mode="determinate")
    bar.grid(row=5, column=0, columnspan=2, pady=(10, 4), sticky="ew")
    ttk.Label(frm, textvariable=status_var, wraplength=460).grid(row=6, column=0, columnspan=2, sticky="w")

    btn = ttk.Button(frm, text="Prepare ux0:data/sh4/")
    btn.grid(row=7, column=0, columnspan=2, pady=(10, 0))

    def start():
        g, o = game_var.get().strip(), out_var.get().strip()
        if not g or not o:
            messagebox.showerror("Missing folder", "Please choose both the SH4 PC folder and an output folder.")
            return
        btn.config(state="disabled")
        status_var.set("Checking SILENT HILL 4.exe and game files...")

        def worker():
            try:
                plan = check_installation(Path(g))
                def cb(done, total, cur):
                    pct = (done * 100.0 / total) if total else 100.0
                    root.after(0, lambda p=pct, c=cur: (bar.config(value=p), status_var.set(f"Preparing: {c}")))
                dst = prepare(plan, Path(o), lang_var.get(), cb)
                msg = (
                    f"Done! Prepared {dst}\n"
                    f"Copy the 'sh4' folder to ux0:data/sh4/ on your PS Vita and install sh4.vpk."
                )
                root.after(0, lambda: (bar.config(value=100), status_var.set("Done!"), messagebox.showinfo("Complete", msg)))
            except Exception as exc:
                root.after(0, lambda e=exc: (status_var.set(f"Error: {e}"), messagebox.showerror("Error", str(e))))
            finally:
                root.after(0, lambda: btn.config(state="normal"))

        threading.Thread(target=worker, daemon=True).start()

    btn.config(command=start)
    root.mainloop()
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Silent Hill 4 Vita (GXM) data preparer")
    ap.add_argument("--game", type=Path, help="Path to SH4 PC installation (containing SILENT HILL 4.exe)")
    ap.add_argument("--out", type=Path, help="Output directory (creates <out>/sh4/)")
    ap.add_argument("--lang", default="English", choices=LANGUAGES, help="Initial game language")
    ap.add_argument("--check", action="store_true", help="Verify installation only without copying")
    args = ap.parse_args()

    if not args.game:
        return run_gui()

    plan = check_installation(args.game)
    print(f"Verified {EXE_NAME}: {len(plan['files'])} files ({plan['bytes'] / (1024**3):.2f} GiB)")
    if args.check:
        return 0
    if not args.out:
        ap.error("--out is required unless --check is set")

    last_pct = [-1]
    def cli_progress(done: int, total: int, cur: str) -> None:
        pct = int(done * 100 / total) if total else 100
        if pct != last_pct[0] or cur in ("files.idx", "sh4vita.json"):
            last_pct[0] = pct
            print(f"[{pct:3d}%] {cur}", flush=True)

    dst = prepare(plan, args.out, args.lang, cli_progress)
    print(f"Prepared {dst} ({len(plan['files'])} files + files.idx + sh4vita.json)")
    print("Copy the 'sh4' folder to ux0:data/sh4/ on your PS Vita and install sh4.vpk.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
