# Adding music

From the project root, run `python tools/add_album.py "Mother 3" "path/to/tracks"`, then `python tools/build.py`. The importer copies the files into the album's `tracks/` folder. Run it again to add more. Edit `album.json` to rename or reorder songs. Keep each song's numeric `key` so existing saves still recognize it.

- **WAV** accepts mono or stereo, 8- or 16-bit PCM. Each minute takes about 0.77 MiB in the built ROM. The player advances at the end of the recording.
- **M4S1** (`.m4seq`) stores a native score. The Pokémon albums use instrument banks and samples in `assets/audio/`. Sequences keep their original loop and end commands. Another game's native music needs conversion and compatible instruments.

An M4S1 file starts with the four bytes `M4S1`, then the song-header offset and relocation count as little-endian 32-bit integers. Next come that many 32-bit offsets, followed by the score. All offsets are relative to the start of the score. At each relocation offset the builder adds the score's GBA load address to the stored pointer. The song header's instrument-bank pointer already addresses the shared bank.

Mother 3 uses `M4S2` sequences. These have the same layout, with the instrument offset relative to the album's `bank` file. The `M4B1` bank contains a 32-bit relocation count, that many pointer offsets, and the instruments and samples they reference. Keep the bank with the album when moving its tracks.

Geometry Dash Advance uses a Maxmod `soundbank` built from its XM files. Each track specifies a zero-based `module` ID from that bank and an estimated length in GBA display `frames`. The player advances when Maxmod signals the end.

Tracks can set `portrait` and `alternate_portrait` to artwork files relative to the album folder. The alternate appears when the shiny roll succeeds or when toggled with L + R on Now Playing. A portrait starts with five little-endian 16-bit values for tile columns (up to 28), tile rows (up to 15), frame count, animation frame length, and idle length. A 16-color GBA palette and the 4bpp tiles for each frame follow. Frame zero is the standing pose. All timing values are in GBA display frames.
