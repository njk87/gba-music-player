# Pocket Stereo

a little music player for the GBA. for the rare occasion where your phone dies and you want to listen to music on your gameboy instead. or if you just want to play GB / GBA music on original hardware with modern convenient music playing features. you can play an album in order, shuffle everything, or save your favorites to liked songs.

comes with 459 tracks from pokémon emerald, firered/leafgreen, and mother 3.

**controls**

- tap A to play a song, or hold it for two seconds on an album track to open now playing
- Start to shuffle an album or liked songs
- Select to like or unlike a song, L/R to skip
- L + R together to change the sort order in a list
- in now playing, A pauses or resumes and left/right skips 10 seconds
- B to go back

- L + R together on home or now playing for a secret ;)

**build**

with Python 3 and ARM GCC installed, run this from the project folder. the soundtracks are already in `albums/`.

```sh
python tools/build.py
```

the rom is `dist/Pocket Stereo.gba`. it fits on a 32 MB cart and uses a 1 Mbit flash save.

to add an album, run `python tools/add_album.py "Album Name" path/to/tracks` with a folder of PCM WAV files, then rebuild. the importer copies the tracks into the album folder. [more on album files](albums/FORMAT.md)
