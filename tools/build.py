"""Build Pocket Stereo with Python 3 and GNU Arm Embedded binutils/GCC."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import wave
import zipfile
from sequence import ending
from covers import COVERS, make_cover, rgb15

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
FINAL = ROOT / "dist" / "Pocket Stereo.gba"
BASE = 0x08000000
LIMIT = 32 * 1024 * 1024
END = 0x9A2A34
SHA1 = "f3ae088181bf583e55daf962a92bb46f4f1d07b7"

# Preserve the engine's absolute pointers. Gaps contain erased bytes.
REGIONS = [
    (0x2DF04C, 0x2E185C),  # m4a, mixer, sequencer
    (0x2E7080, 0x2E708C), (0x2E70D0, 0x2E710C),  # BIOS and interworking calls
    (0x2E7540, 0x2E75D4), (0x2E93D4, 0x2E9488),  # division and memory routines
    (0x6759E0, 0x69DCF4), (0x6A0154, 0x746704),  # tables, instruments, samples
    (0x8D4A18, 0x8FC03C), (0x903A8C, END),  # remaining instruments and music
]

def read_cart(path):
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as archive:
            members = [n for n in archive.namelist() if n.lower().endswith(".gba")]
            if len(members) != 1:
                raise ValueError("Expected exactly one GBA image in the ZIP")
            data = archive.read(members[0])
    else:
        data = path.read_bytes()
    if hashlib.sha1(data).hexdigest() != SHA1:
        raise ValueError("Expected unmodified English Emerald, SHA-1 " + SHA1)
    return data

def compiler(name, directory):
    candidates = [directory, os.environ.get("ARM_BIN"), None]
    if os.environ.get("DEVKITARM"):
        candidates.append(Path(os.environ["DEVKITARM"]) / "bin")
    candidates.append(Path.home() / ".platformio/packages/toolchain-gccarmnoneeabi-teensy/bin")
    for folder in candidates:
        exe = shutil.which("arm-none-eabi-" + name, path=str(folder) if folder else None)
        if exe:
            return exe
    raise ValueError("Cannot find arm-none-eabi-" + name + ". Supply --arm-bin.")

def align(data):
    data.extend(bytes(-len(data) % 4))

def append_wave(image, path):
    # Fixed-rate Direct Sound voices consume one sample per mixer tick.
    with wave.open(str(path), "rb") as wav:
        width, channels, rate = wav.getsampwidth(), wav.getnchannels(), wav.getframerate()
        if width not in (1, 2) or channels not in (1, 2):
            raise ValueError(f"{path}: expected 8/16-bit mono/stereo PCM WAV")
        count = wav.getnframes()
        samples = math.ceil(count * 13379 / rate)
        if not samples or len(image) + samples + 128 > LIMIT:
            raise ValueError(f"{path}: empty track or cartridge capacity exceeded")
        raw = wav.readframes(count)
    def mono(frame):
        offset = frame * width * channels
        if width == 1:
            return sum(raw[offset:offset+channels]) / channels - 128
        return sum(struct.unpack_from("<" + "h" * channels, raw, offset)) / (256 * channels)
    align(image)
    wave_ptr = BASE + len(image)
    image.extend(struct.pack("<4I", 0, 13379 * 1024, 0, samples))
    for n in range(samples):
        frame, fraction = divmod(n * rate, 13379)
        a, b = mono(frame), mono(min(count - 1, frame + 1))
        value = round(a + (b - a) * fraction / 13379)
        image.append(min(127, max(-128, value)) & 255)
    image.extend(bytes(4))
    align(image)
    bank = BASE + len(image)
    image.extend(struct.pack("<4BI4B", 8, 60, 0, 0, wave_ptr, 255, 255, 255, 0))
    seq = BASE + len(image)
    image.extend(bytes([0xBD, 0, 0xBE, 127, 0xCF, 60, 127, 0xB0, 0xB2]))
    image.extend(struct.pack("<I", seq + 7))
    align(image)
    header = BASE + len(image)
    image.extend(struct.pack("<4BII", 1, 0, 0, 0, bank, seq))
    return header, math.ceil(samples / 224)

def label(value, max_length):
    if not isinstance(value, str) or not value.strip() or len(value) > max_length:
        raise ValueError(f"Use a display title of 1 to {max_length} characters: {value!r}")
    extra = set(value) - set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,:-/+'()!?#&[]<>*=_%")
    if extra:
        raise ValueError(f"Unsupported display characters {extra} in {value!r}")
    return json.dumps(value)

def catalog(image, cart, folder):
    albums, tracks, keys = [], [], set()
    track_names, album_names = [], []
    cover_addresses = {}
    for path in sorted(folder.glob("*.json")):
        album = json.loads(path.read_text(encoding="utf-8"))
        rows = album["tracks"]
        if not rows:
            raise ValueError(f"{path}: empty album")
        cover, address = album.get("cover"), 0
        if cover is not None:
            if cover not in COVERS:
                raise ValueError(f"{path}: unknown cover {cover!r}")
            if cover not in cover_addresses:
                align(image)
                cover_addresses[cover] = BASE + len(image)
                image.extend(make_cover(cart, cover))
            address = cover_addresses[cover]
        accent = album.get("accent", "#90fc98")
        if not isinstance(accent, str) or len(accent)!=7 or not accent.startswith("#"):
            raise ValueError(f"{path}: use #RRGGBB for the album accent")
        slot = COVERS.index(cover) if cover else 0
        albums.append(f'{{{label(album["title"], 25)}, {len(tracks)}, {len(rows)}, '
                      f'{rgb15(accent[1:])}, {slot}, (const Cover *){address:#x}}}')
        album_names.append(album["title"])
        for row in rows:
            key = row["key"]
            if type(key) is not int or not 0 <= key < 2048 or key in keys:
                raise ValueError(f"{path}: duplicate or invalid save key {key}")
            keys.add(key)
            if ("song" in row) == ("wav" in row):
                raise ValueError(f"{path}: specify one of song or wav")
            if "wav" in row:
                ptr, frames = append_wave(image, path.parent / row["wav"])
                mode, ticks = "WAVE", 0
            else:
                song = row["song"]
                if type(song) is not int or not 350 <= song <= 558:
                    raise ValueError(f"{path}: unsupported Emerald music index {song}")
                ptr, = struct.unpack_from("<I", cart, 0x6B49F0 + 8 * song)
                seconds = row.get("seconds", 120)
                if not isinstance(seconds, (int, float)) or not 1 <= seconds <= 3600:
                    raise ValueError(f"{path}: seconds must be in the range 1..3600")
                frames = round(seconds * 16777216 / 280896)
                mode, ticks, frames = ending(cart, ptr, frames)
            tracks.append(f'{{{label(row["title"], 60)}, (void *){ptr:#x}, {key}, {frames}, {ticks}, {mode}}}')
            track_names.append(row["title"])
    if not tracks:
        raise ValueError("No albums found")
    (BUILD / "counts.h").write_text(f"#define ALBUM_COUNT {len(albums)}\n#define TRACK_COUNT {len(tracks)}\n")
    (BUILD / "catalog.c").write_text('#include "player.h"\nconst Album albums[]={\n'
        + ",\n".join(albums) + "\n};\nconst Track tracks[]={\n" + ",\n".join(tracks) + "\n};\n")
    with (BUILD / "catalog.c").open("a") as out:
        for name, names in (("track_alpha", track_names), ("album_alpha", album_names)):
            ranks = [0]*len(names)
            for rank, index in enumerate(sorted(range(len(names)), key=lambda i: names[i].casefold())):
                ranks[index] = rank
            out.write(f'const uint16_t {name}[] = {{' + ','.join(map(str, ranks)) + '};\n')
    return len(albums), len(tracks)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emerald", type=Path, required=True, help="English Emerald .gba or .zip")
    parser.add_argument("--arm-bin", type=Path)
    parser.add_argument("--albums", type=Path, default=ROOT / "albums")
    parser.add_argument("--output", type=Path, default=FINAL)
    args = parser.parse_args()
    cart = read_cart(args.emerald)
    BUILD.mkdir(exist_ok=True)
    image = bytearray(b"\xff") * END
    for start, end in REGIONS:
        image[start:end] = cart[start:end]
    counts = catalog(image, cart, args.albums)
    elf, binary = BUILD / "player.elf", BUILD / "player.bin"
    sources = ["boot.s", "divide.s", "player.c", "display.c", "save.c", "seek.c"]
    subprocess.run([compiler("gcc", args.arm_bin), "-mcpu=arm7tdmi", "-mthumb", "-mthumb-interwork",
        "-ffreestanding", "-fno-builtin", "-fno-jump-tables", "-nostdlib", "-Os", "-Wall", "-Wextra", "-Werror",
        "-Isrc", "-Ibuild", "-Tsrc/cart.ld", *["src/"+s for s in sources], "build/catalog.c",
        "-o", elf], cwd=ROOT, check=True)
    subprocess.run([compiler("objcopy", args.arm_bin), "-O", "binary", elf, binary], check=True)
    app = binary.read_bytes()
    image[:len(app)] = app
    image[4:160] = cart[4:160]  # GBA boot logo
    image[160:172] = b"POCKETSTEREO"
    image[172:178] = b"BPSTHB"
    image[178] = 0x96
    image[189] = (-sum(image[160:189]) - 0x19) & 255
    align(image)
    if len(image) > LIMIT:
        raise ValueError("The ROM exceeds 32 MiB")
    final = args.output
    final.parent.mkdir(parents=True, exist_ok=True)
    temporary = final.with_suffix(".tmp")
    temporary.write_bytes(image)
    temporary.replace(final)
    print(f"{final}\n{counts[0]} albums, {counts[1]} tracks, {len(image):,} bytes")

if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
