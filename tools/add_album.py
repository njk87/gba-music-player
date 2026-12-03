"""Create an album manifest from a folder of PCM WAV tracks."""
import argparse
import json
import os
from pathlib import Path
import re
import sys
from build import ROOT, label

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("title")
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    label(args.title, 25)
    directory = ROOT / "albums"
    slug = re.sub(r"[^a-z0-9]+", "-", args.title.lower()).strip("-")
    path = directory / (slug + ".json")
    files = sorted((p for p in args.folder.iterdir() if p.is_file() and p.suffix.lower()==".wav"),
                   key=lambda p: p.name.casefold())
    if not files:
        raise ValueError("No WAV tracks in that folder")
    used = {row["key"] for manifest in directory.glob("*.json")
            for row in json.loads(manifest.read_text(encoding="utf-8"))["tracks"]}
    free = [i for i in range(2048) if i not in used]
    if len(files)>len(free):
        raise ValueError("Album exceeds available favorite IDs")
    tracks = []
    for file, key in zip(files, free):
        name = file.stem.replace("_", " ")
        label(name, 60)
        tracks.append({"key":key, "title":name, "wav":Path(os.path.relpath(file, directory)).as_posix()})
    with path.open("x", encoding="utf-8") as out:
        json.dump({"title":args.title, "tracks":tracks}, out, indent=2)
        out.write("\n")
    print(f"{path.name} ({len(tracks)} tracks)")

if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
