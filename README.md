# Sample Synth (placeholder name)

Prisma Audio. Four samples played together from the keys. Features are added one at a time; each is approved by ear before the next.

**Step 1 (this version):** choose the sound of each slot from a folder, mix with LEVEL.

- Key 60 plays a sample at its own pitch; other keys play it faster or slower. A sample plays to its end while the key is held.
- Sounds: four built in (synthesised for this project), then the wav, aif, flac, ogg and mp3 files of the chosen folder and its subfolders (up to 995, first two minutes of each).
- A project stores the path of each file, not the audio.
- `S88/` holds the pages for the Kontrol S88 screens in Flow (drawn by `tools/s88.html`).
- Tests: `cmake -B build -DBUILD_TESTS=ON`, then run `ss_test <folder>`.

Font: Carlito (SIL OFL 1.1).
