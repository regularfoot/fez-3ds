<p align="center"><img src="docs/fez-3ds.svg" width="460" alt="FEZ³DS"></p>

# FEZ³DS

[Русская инструкция](README.ru.md) · [Controls](#controls) · [Build from source](#build-from-source)

An unofficial native C++ port of FEZ for Nintendo 3DS. Explore the village, earn the fez, rotate the world and open the four-cube door. Stereoscopic 3D works during regular play and turns. The lower screen shows your progress, map information and treasure maps.

**v0.1.0-alpha · Four Cubes** covers 33 scenes. The full story, later puzzles and endings are still in development. See [known issues](CHANGELOG.md).

**Bring your own PC copy of FEZ 1.12.** The executable and desktop importer ship without game data. Conversion runs locally on your computer. Keep both the original packs and the converted files private.

## Install

1. Download `fez-3ds-v0.1.0-alpha.zip` from **Releases** and extract it on your computer. GitHub’s automatic source archives are for developers.
2. Open your FEZ installation. Its `Content` directory must contain `Essentials.pak`, `Updates.pak`, `Other.pak` and `Music.pak`. Keep `Sounds/SoundLevels.sdl` if present for the original mix. The importer uses the default text table from your copy. This alpha was tested with the Russian PC 1.12 data set.
3. Install **Python 3.9+**, **FFmpeg** and **bsdtar** with CAB support. Make sure the commands are on your PATH. The window uses Tkinter. If Tkinter is unavailable, use the [command line](#command-line). No pip packages or 3DS SDK are needed to play.
4. Close the game and insert the SD card into your computer. Allow **350 MiB free** for a fresh conversion, including when updating. Open a terminal in the extracted release folder and run the command for your system.

   | System | Open the importer |
   | --- | --- |
   | Windows | `py -3 import.pyz` |
   | macOS or Linux | `python3 import.pyz` |

5. Choose the **FEZ installation** or its **Content** directory in the first field. In the second, select the **SD card root**. Click **Import** and wait for **Verified 74 files**. Conversion can take several minutes.
6. Copy just `3ds/fez/fez.3dsx` from the release into the matching folder on the card. Preserve your existing `3ds` folder. Eject the card safely, put it back in the console and open **FEZ³DS** in Homebrew Launcher.

The resulting layout should look like this.

```text
SD/
└── 3ds/
    └── fez/
        ├── fez.3dsx
        └── data/
            ├── manifest.f3d
            ├── audio.bin
            ├── room.bin
            └── … other converted files
```

**Azahar** — select the emulator’s `sdmc` directory as the SD root, then open `fez.3dsx` in Azahar. The game always reads `sdmc:/3ds/fez/data/`, regardless of where you open the executable.

## Command line

Run from the extracted release folder. Replace the example paths with your own. The first command imports the data. The second checks every converted file against its SHA-256 digest without modifying it. Copy the executable as in step 6.

**Windows PowerShell**

```powershell
py -3 import.pyz "C:\Games\FEZ\Content" --sd E:/
py -3 import.pyz --verify --sd E:/
```

**macOS or Linux**

```sh
python3 import.pyz "/path/to/FEZ/Content" --sd "/path/to/SD"
python3 import.pyz --verify --sd "/path/to/SD"
```

On Windows the importer can also use a libarchive-compatible `tar.exe`. GNU tar cannot decode the required CAB streams. On macOS, `/usr/bin/bsdtar` is suitable. On Debian or Ubuntu, the relevant packages are `python3`, `python3-tk`, `ffmpeg` and `libarchive-tools`. Optional liblz4 reduced the tested installation from 287 to 168 MiB.

## Updates and troubleshooting

- **Game data required** — check the directory above. Choosing `3ds/fez` as the SD root creates a second nested path. Raw PAK files cannot be loaded by the console.
- **Incomplete data or version mismatch** — run **Verify SD** or `--verify`, then import again with the matching release. The console checks the index and sizes at startup. The desktop verifier checks all contents.
- **Updating** — back up `3ds/fez` first. Replace only `fez.3dsx` for a compatible build. Reimporting replaces only `data` after verification. Save slots `slot1.a` through `slot3.b` and `settings.v1` live beside it. If an interruption left `data.previous`, keep a backup and inspect it before trying again.
- **No audio** — sound requires a working DSP setup. Firmware is not bundled. The game can continue silently.
- **Reporting a bug** — include the version, console model or emulator version, scene, 3D slider position and reproduction steps. Please omit game packs, converted data and saves.

## Controls

| Action | Input |
| --- | --- |
| Move, climb, enter a door | Circle Pad or D-pad, Up at a door |
| Jump or drop through a platform | A or Down + A |
| Talk, read a sign, advance dialogue | B |
| Interact or read mail | X |
| Finish typing a letter, then dismiss | A or B, pressed separately |
| Rotate after receiving the fez | L / R |
| Look around on New 3DS | C Stick, ZR to recenter |
| Inventory | Y, L / R to rotate |
| World map after the tutorial | SELECT, ZL / ZR or X / A to zoom |
| Pause | START |

## Build from source

Use a POSIX shell, Python 3.9+ and devkitPro with devkitARM, libctru, citro3d, picasso, smdhtool and 3dsxtool. Set `DEVKITPRO` if installed outside `/opt/devkitpro`. Host tests use a C++17 compiler.

```sh
sh tools/build.sh
sh tests/run.sh
python3 tools/release.py
```

The build produces `build/fez.3dsx` and `build/import.pyz`. The release script writes the distributable archive and checksums to `dist/`. These steps work without FEZ. Optional gameplay tests need your own data. The full regression suite uses the tested Russian text and font metrics.

```sh
python3 tools/import_game.py "/path/to/FEZ/Content" --output build/data
sh tests/run.sh --game
```

[Project and third-party notices](NOTICE.md)
