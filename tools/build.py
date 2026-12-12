"""Build Pocket Stereo with Python 3 and GNU Arm Embedded binutils/GCC."""
import argparse
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import wave
from sequence import ending
from covers import COVERS, rgb15

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
FINAL = ROOT / "dist" / "Pocket Stereo.gba"
BASE = 0x08000000
LIMIT = 32 * 1024 * 1024
ASSETS = ROOT / "assets"
# The native mixer and shared banks contain fixed GBA addresses. Individual
# song sequences are relocatable and are appended in manifest order.
AUDIO_SEGMENTS = (
    (0x2df04c, "mixer"), (0x2e7080, "bios"), (0x2e70d0, "runtime"),
    (0x2e7540, "division"), (0x2e93d4, "memory"), (0x6759e0, "engine-tables"),
    (0x6a0154, "instrument-banks"), (0x6b5d00, "samples"), (0x8d4a18, "samples-extra"),
)

def audio_image():
    image = bytearray()
    gaps = []
    for offset, name in AUDIO_SEGMENTS:
        if len(image) > offset:
            raise ValueError(f"Audio segments overlap at {name}")
        gaps.append((len(image), offset))
        image.extend(b"\xff" * (offset - len(image)))
        image.extend((ASSETS / "audio" / (name + ".bin")).read_bytes())
    # The original BGM work area holds ten sequencer channels. Give it a
    # separate 16 x 80-byte area in free IWRAM for larger scores (Mother 3 #119).
    struct.pack_into("<IH", image, 0x6b49c0+4, 0x03000800, 16)
    return image, gaps

def manifests(folder):
    return sorted([*folder.glob("*.json"), *folder.glob("*/album.json")],
                  key=lambda path: path.relative_to(folder).as_posix())

def relocate(data, offsets, origin, path):
    for at, in struct.iter_unpack("<I", offsets):
        if at+4 > len(data):
            raise ValueError(f"{path}: relocation outside asset")
        target, = struct.unpack_from("<I", data, at)
        if target >= len(data):
            raise ValueError(f"{path}: pointer outside asset")
        struct.pack_into("<I", data, at, origin+target)

def collect_samples(bank, offsets, origin, start, samples, path):
    # sample_offset is relative to the M4B1 payload, after its relocation list.
    # Keep the instrument tables together. Each PCM sample can move independently.
    if type(start) is not int or not 0 < start < len(bank) or start % 4:
        raise ValueError(f"{path}: invalid sample offset")
    refs = {}
    for at, in struct.iter_unpack("<I", offsets):
        if at + 4 > start:
            raise ValueError(f"{path}: relocation inside sample data")
        target = struct.unpack_from("<I", bank, at)[0] - origin
        if target >= start:
            refs.setdefault(target, []).append(origin - BASE + at)
    pos = start
    while pos < len(bank):
        if pos not in refs or pos + 16 > len(bank):
            raise ValueError(f"{path}: invalid sample boundary at {pos}")
        length, = struct.unpack_from("<I", bank, pos + 12)
        # 16-byte wave header, PCM, four guard bytes and word alignment.
        end = (pos + 16 + length + 4 + 3) & ~3
        if end > len(bank):
            raise ValueError(f"{path}: truncated sample at {pos}")
        samples.setdefault(bytes(bank[pos:end]), []).extend(refs.pop(pos))
        pos = end
    if refs:
        raise ValueError(f"{path}: pointer into the middle of a sample")
    del bank[start:]

def pack_samples(image, gaps, samples):
    # The linked player already occupies the beginning of the first gap.
    # Fit large samples first, then use smaller ones to fill the remaining space.
    for data in sorted(samples, key=len, reverse=True):
        for i, (pos, end) in enumerate(gaps):
            if pos + len(data) <= end:
                image[pos:pos+len(data)] = data
                gaps[i] = (pos + len(data), end)
                break
        else:
            align(image)
            pos = len(image)
            image.extend(data)
        for at in samples[data]:
            struct.pack_into("<I", image, at, BASE + pos)

def append_bank(image, path, samples, sample_offset):
    raw = path.read_bytes()
    if len(raw) < 8 or raw[:4] != b"M4B1":
        raise ValueError(f"{path}: invalid instrument bank")
    count, = struct.unpack_from("<I", raw, 4)
    begin = 8 + 4*count
    if begin >= len(raw):
        raise ValueError(f"{path}: incomplete instrument bank")
    align(image)
    origin = BASE + len(image)
    bank = bytearray(raw[begin:])
    relocate(bank, raw[8:begin], origin, path)
    if sample_offset is not None:
        collect_samples(bank, raw[8:begin], origin, sample_offset, samples, path)
    image.extend(bank)
    return origin, len(bank)

def append_sequence(image, path, bank=None):
    raw = path.read_bytes()
    if len(raw) < 12 or raw[:4] not in (b"M4S1", b"M4S2"):
        raise ValueError(f"{path}: invalid music sequence")
    header, count = struct.unpack_from("<II", raw, 4)
    begin = 12 + 4*count
    score = bytearray(raw[begin:])
    if header+8 > len(score) or not 1 <= score[header] <= 16 or header+8+4*score[header] > len(score):
        raise ValueError(f"{path}: invalid song header")
    align(image)
    origin = BASE + len(image)
    relocate(score, raw[12:begin], origin, path)
    if raw[:4] == b"M4S2":
        offset, = struct.unpack_from("<I", score, header+4)
        if bank is None or offset+12 > bank[1]:
            raise ValueError(f"{path}: missing or incompatible album instrument bank")
        struct.pack_into("<I", score, header+4, bank[0]+offset)
    image.extend(score)
    return origin+header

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
    extra = set(value) - set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,:-/+'()!?#&[]<>*=_%♪")
    if extra:
        raise ValueError(f"Unsupported display characters {extra} in {value!r}")
    return json.dumps(value).replace(r"\u266a", r"\205")  # NOTE font tile

def append_portrait(image, path):
    data = path.read_bytes()
    if len(data) < 42:
        raise ValueError(f"{path}: incomplete portrait")
    columns, rows, frames, hold, idle = struct.unpack_from("<5H", data)
    if not (1 <= columns <= 28 and 1 <= rows <= 15 and frames and hold
            and idle + (frames-1)*hold > 0 and len(data) == 42+columns*rows*frames*32):
        raise ValueError(f"{path}: invalid portrait dimensions or timing")
    align(image)
    address = BASE + len(image)
    image.extend(data)
    return address

def catalog(image, folder):
    albums, tracks, keys = [], [], set()
    samples = {}
    track_names, album_names = [], []
    cover_addresses = {}
    for path in manifests(folder):
        album = json.loads(path.read_text(encoding="utf-8"))
        rows = album["tracks"]
        bank = None
        if "bank" in album:
            bank = append_bank(image, path.parent / album["bank"], samples, album.get("sample_offset"))
        module_bank = module_count = 0
        if "soundbank" in album:
            source = path.parent / album["soundbank"]
            data = source.read_bytes()
            if len(data)<12 or data[4:12]!=b"*maxmod*":
                raise ValueError(f"{source}: invalid Maxmod soundbank")
            sample_count, module_count = struct.unpack_from("<HH", data)
            if len(data)<12+4*(sample_count+module_count):
                raise ValueError(f"{source}: incomplete Maxmod soundbank")
            align(image)
            module_bank = BASE+len(image)
            image.extend(data)
        if not rows:
            raise ValueError(f"{path}: empty album")
        cover, address = album.get("cover"), 0
        if cover is not None:
            if cover not in COVERS:
                raise ValueError(f"{path}: unknown cover {cover!r}")
            if cover not in cover_addresses:
                align(image)
                cover_addresses[cover] = BASE + len(image)
                image.extend((ASSETS / "covers" / (cover + ".bin")).read_bytes())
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
            if sum(field in row for field in ("song", "sequence", "wav", "module")) != 1:
                raise ValueError(f"{path}: specify one sequence, wav or module")
            if "wav" in row:
                ptr, frames = append_wave(image, path.parent / row["wav"])
                mode, ticks = "WAVE", 0
            elif "module" in row:
                ticks = row["module"]
                if type(ticks) is not int or not 0 <= ticks < module_count:
                    raise ValueError(f"{path}: missing soundbank or invalid module ID")
                ptr, frames, mode = module_bank, row["frames"], "MODULE"
                if type(frames) is not int or not 1 <= frames <= 215015:
                    raise ValueError(f"{path}: invalid module length")
            else:
                if "sequence" in row:
                    source = path.parent / row["sequence"]
                else:
                    # Accept older manifests that used Emerald song numbers.
                    song = row["song"]
                    if type(song) is not int or not 350 <= song <= 558:
                        raise ValueError(f"{path}: invalid legacy song number {song!r}")
                    matches = list((ROOT / "albums").glob(f"*/tracks/{song}-*.m4seq"))
                    if len(matches) != 1:
                        raise ValueError(f"{path}: cannot resolve legacy song number {song}")
                    source = matches[0]
                ptr = append_sequence(image, source, bank)
                seconds = row.get("seconds", 120)
                if not isinstance(seconds, (int, float)) or not 1 <= seconds <= 3600:
                    raise ValueError(f"{path}: seconds must be in the range 1..3600")
                frames = round(seconds * 16777216 / 280896)
                mode, ticks, frames = ending(image, ptr, frames)
            art = [append_portrait(image, path.parent / row[field]) if field in row else 0
                   for field in ("portrait", "alternate_portrait")]
            tracks.append(f'{{{label(row["title"], 60)}, (void *){ptr:#x}, {key}, {frames}, {ticks}, {mode}, '
                          f'(const TrackPortrait *){art[0]:#x}, (const TrackPortrait *){art[1]:#x}}}')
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
    return len(albums), len(tracks), samples

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emerald", type=Path, help=argparse.SUPPRESS)  # Older build commands.
    parser.add_argument("--arm-bin", type=Path)
    parser.add_argument("--albums", type=Path, default=ROOT / "albums")
    parser.add_argument("--output", type=Path, default=FINAL)
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    image, gaps = audio_image()
    albums, tracks, samples = catalog(image, args.albums)
    elf, binary = BUILD / "player.elf", BUILD / "player.bin"
    sources = ["boot.s", "divide.s", "player.c", "display.c", "save.c", "seek.c"]
    maxmod = sorted((ROOT / "src/maxmod").glob("*.s"))
    subprocess.run([compiler("gcc", args.arm_bin), "-mcpu=arm7tdmi", "-mthumb", "-mthumb-interwork",
        "-ffreestanding", "-fno-builtin", "-fno-jump-tables", "-nostdlib", "-Os", "-Wall", "-Wextra", "-Werror",
        "-Isrc", "-Ibuild", "-Isrc/maxmod", "-DSYS_GBA", "-DUSE_IWRAM", "-Tsrc/cart.ld",
        *["src/"+s for s in sources], "build/catalog.c", "-x", "assembler-with-cpp", *maxmod,
        "-o", elf], cwd=ROOT, check=True)
    subprocess.run([compiler("objcopy", args.arm_bin), "-O", "binary", elf, binary], check=True)
    app = binary.read_bytes()
    if len(app) > gaps[0][1]:
        raise ValueError("Player overlaps the native mixer")
    image[:len(app)] = app
    gaps[0] = ((len(app) + 3) & ~3, gaps[0][1])
    pack_samples(image, gaps, samples)
    image[4:160] = (ASSETS / "gba-logo.bin").read_bytes()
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
    print(f"{final}\n{albums} albums, {tracks} tracks, {len(image):,} bytes, "
          f"{(LIMIT - len(image)) / 2**20:.2f} MiB free")

if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
