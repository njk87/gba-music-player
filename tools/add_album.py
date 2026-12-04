"""Copy tracks into an album. Run again with more files to extend it."""
import argparse
import json
import filecmp
from pathlib import Path
import re
import shutil
import sys
from tempfile import TemporaryDirectory
from build import ROOT, label, manifests

def import_tracks(title, source, directory):
    slug = re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")
    if not slug:
        raise ValueError("Use at least one letter or number in the album title")
    folder = None
    album = {"title": title, "tracks": []}
    used = set()
    for path in manifests(directory):
        existing = json.loads(path.read_text(encoding="utf-8"))
        used.update(row["key"] for row in existing["tracks"])
        if existing["title"].casefold() == title.casefold():
            if path.name != "album.json":
                raise ValueError(f"Move {path} into its own album folder first")
            folder, album = path.parent, existing
    if folder is None:
        folder = directory / slug
        if (folder / "album.json").exists():
            raise ValueError(f"Album folder already in use: {folder}")
    manifest = folder / "album.json"
    files = sorted((p for p in source.iterdir() if p.is_file() and
                    p.suffix.lower() in (".wav", ".m4seq")), key=lambda p: p.name.casefold())
    if not files:
        raise ValueError("No WAV or M4S1 sequence files in that folder")
    indexed = {str(row.get("wav", row.get("sequence", ""))).casefold() for row in album["tracks"]}
    free = iter(i for i in range(2048) if i not in used)
    with TemporaryDirectory(dir=directory) as tmp:
        stage = Path(tmp)
        for file in files:
            dest = folder / "tracks" / file.name
            rel = dest.relative_to(folder).as_posix()
            if dest.exists() and not filecmp.cmp(file, dest, shallow=False):
                raise ValueError(f"A different track already uses {dest.name}")
            if rel.casefold() in indexed and dest.exists():
                continue
            if not dest.exists():
                shutil.copyfile(file, stage / file.name)
            if rel.casefold() not in indexed:
                key = next(free, None)
                if key is None:
                    raise ValueError("Album exceeds available favorite IDs")
                name = file.stem.replace("_", " ")
                label(name, 60)
                field = "wav" if file.suffix.lower() == ".wav" else "sequence"
                album["tracks"].append({"key": key, "title": name, field: rel})
                indexed.add(rel.casefold())
        (folder / "tracks").mkdir(parents=True, exist_ok=True)
        for asset in stage.iterdir():
            asset.replace(folder / "tracks" / asset.name)
        pending = stage / "album.json"
        pending.write_text(json.dumps(album, indent=2) + "\n", encoding="utf-8")
        pending.replace(manifest)
    print(f"{manifest} ({len(album['tracks'])} tracks)")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("title")
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    label(args.title, 25)
    directory = ROOT / "albums"
    # Imports share the save-key namespace across all albums.
    lock = directory / ".import-lock"
    try:
        lock.mkdir()
    except FileExistsError:
        raise ValueError(f"Another import is in progress ({lock})") from None
    try:
        import_tracks(args.title, args.folder, directory)
    finally:
        lock.rmdir()

if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
