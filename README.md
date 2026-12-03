# Pocket Stereo

a little music player for the gba. it starts with pokémon emerald and firered/leafgreen. you can play an album in order, shuffle everything, or save your favorites to liked songs.

**controls**

- A to open a song or pause it, B to go back
- Start to shuffle an album or liked songs
- Select to like or unlike a song, L/R to skip

**build**

with Python 3 and ARM GCC installed, put your English Emerald dump in `imports/emerald.gba` and run this from the project folder.

```sh
python tools/build.py --emerald imports/emerald.gba
```

the rom is `dist/Pocket Stereo.gba`. it uses a 1 Mbit flash save.

to add an album, put its PCM WAV files in a folder and run `python tools/add_album.py "Album Name" imports/my-album`, then rebuild. track names and order live in `albums/`.
