# FEZ³DS v0.1.0-alpha · Four Cubes

The first public preview covers the opening of the game through the four-cube door. Explore 33 scenes, collect cube bits and use the fez to rotate the world. The full story and all puzzles are still in development.

## Download and play

Download **fez-3ds-v0.1.0-alpha.zip** and extract it on your computer. Read **README.md** or **README.ru.md** inside. You need your own installed PC copy of FEZ 1.12, Python 3.9+, FFmpeg and bsdtar.

Run `python3 import.pyz` or `py -3 import.pyz` on Windows. Select the game folder and SD root, import the data and copy `3ds/fez/fez.3dsx` to the same location on the SD card. For Azahar, choose the emulator’s `sdmc` folder as the SD root.

The archive contains no game data. The accompanying `SHA256SUMS` covers the release ZIP.

## Included

- Native ARM11 build with stereoscopic rendering during movement and rotation.
- Three save slots, lower-screen counters, world map and treasure map views.
- Desktop importer with folder selection, command-line mode and file verification.

## Known issues

- Lighting during the fez descent still needs adjustment.
- The title glitch after gaining powers differs from the original.
- The title zoom can stutter.
- Gomez can show through scenery during Dot’s flyover.

The importer was tested with Russian PC 1.12 data on macOS. Other editions and host systems have not been independently verified for this release.
