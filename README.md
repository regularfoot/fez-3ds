<p align="center"><img src="docs/fez-3ds.svg" width="460" alt="FEZ³DS"></p>

# FEZ³DS

[Русская инструкция](README.ru.md) · [Controls](#controls) · [Build from source](#build-from-source)

An unofficial native C++ port of FEZ for Nintendo 3DS. Stereoscopic 3D works during regular play, turns and first-person exploration with the sunglasses. The lower screen shows your progress, map information and treasure maps.

Use Settings to adjust depth independently in 10% steps. The defaults are 50% in front of the screen and 100% behind it. The 3DS slider still controls overall strength.

**Version 1.0.3 · 64 cubes.** A continuous controller replay reaches both endings, collects 32 cubes, 32 anti-cubes, 3 heart pieces, 4 artifacts and 9 maps, and turns all 138 map nodes gold. The clock tower test simulates time with the lid closed.

The full campaign replay passed on Mac with **all 138 map nodes gold** and no falls. During development, a physical Old 3DS passed 1,968 campaign checkpoints and 321 shorter routes. The final fixes were checked locally. These accelerated tests do not measure gameplay FPS. [Release notes](https://github.com/regularfoot/fez-3ds/blob/main/docs/release-1.0.3.md) · [Test coverage](docs/testing.md)

The controller replay visits 153 scenes. Three additional scenes in the source data have no known incoming route and are loaded separately. The [local coverage report](docs/testing.md#сводка-по-локациям) lists each scene, its rewards and the evidence collected for it.

Version 1.0.3 reads F3S2 and F3S3 saves and writes F3S3. Keep a backup for use with earlier versions.

**Bring your own PC copy of FEZ 1.12.** The executable and desktop importer ship without game data. Conversion runs locally on your computer. Keep both the original packs and the converted files private.

## More RAM with Mini CIA

**Install `FEZ-Mini.cia` and launch it from the HOME Menu for more memory.** On a physical Old 3DS, we measured a 64 MiB application budget for the `.3dsx` in Homebrew Launcher and 80 MiB for the installed CIA. That gives the game an extra **16 MiB (+25%)**.

| Console | Mini CIA application memory | Increase over 64 MiB |
| --- | ---: | ---: |
| Old 3DS / 2DS | 80 MiB | +16 MiB |
| New 3DS / New 2DS XL | 178 MiB | +114 MiB |

We verified the 178 MiB New 3DS mode in Azahar. The `.3dsx` budget depends on how Homebrew Launcher starts. The program itself uses part of that budget. Extra room for level data, graphics and audio does not guarantee a higher frame rate. Both versions use the same imported data and saves.

## Install

Go to the [v1.0.3 downloads](https://github.com/regularfoot/fez-3ds/releases/tag/v1.0.3) and choose one of the two installation methods. Both use the same save slots. Back up `3ds/fez` first and allow 1.5 GiB free on the card.

**Language selection is back in 1.0.3.** Open **Help & Options → Game Settings → Language**. Press Left or Right to switch, or A to cycle forward. Press B to save. The setting applies to all save slots.

The importer reads the languages in your copy of FEZ 1.12. The English and Russian editions we tested each contain nine languages. To get all ten, select one edition in the first field and the other in the optional third field. The first folder sets the initial language. The game remembers your choice after that.

The combined set includes English, Russian, French, Italian, German, Spanish, Portuguese, Japanese, Korean and Chinese.

**Already on 1.0.3?** Download the updated files and reimport your game to create `languages.bin`. Replace the 3DSX or reinstall the updated Mini CIA with FBI, depending on how you play. The standalone importer copies both files to the card. Your saves stay in place.

### Standalone installer

1. Download the **FEZ-Importer** ZIP for Windows x64, macOS arm64 (Apple Silicon) or macOS x86_64 (Intel). Extract the entire archive and open **FEZ-Importer**. The app has no verified publisher signature or Apple notarization. Windows needs the built-in tar.exe with CAB support.
2. Check the detected FEZ and SD folders or choose them manually. Use your FEZ 1.12 installation or its Content folder and the **root** of the SD card. On Mac, you can drop the Content folder from FEZ.app/Contents/MacOS into the folder picker.
3. Click **Install** and confirm the destination. Once verification finishes, eject the card. Launch through Homebrew Launcher or install `/cias/FEZ-Mini.cia` with FBI for HOME Menu.

This option includes the 3DSX and Mini CIA. Python and the conversion tools run locally without a separate installation. **Verify SD** checks the data files only.

### Python importer

Use `fez-3ds-v1.0.3.zip` for the Python workflow on macOS, Windows or Linux. For HOME Menu, download the separate `FEZ-Mini.cia` and install it with FBI.

**Compatibility.** Data formats 12–15 still load with their original language. Reimport to enable the language menu (format 16). Format 15 and later include the original textures on the top and bottom faces of QUANTUM blocks in first person. Format 14 and later include distant island views.

1. Use the executable and importer from the same release archive or [build both from source](#build-from-source). The published **v0.1.0-alpha** ends at the four-cube door. Back up `3ds/fez` and reimport the data when upgrading from that release.
2. Open your FEZ installation. Its `Content` directory must contain `Essentials.pak`, `Updates.pak`, `Other.pak` and `Music.pak`. Keep `Sounds/SoundLevels.sdl` if present for the original mix. We tested the Russian Windows and English macOS editions. On macOS, look inside FEZ.app under `Contents/MacOS/Content`.
3. Install **Python 3.9+**, **FFmpeg** and **bsdtar** with CAB support. Make sure the commands are on your PATH. The window uses Tkinter. If Tkinter is unavailable, use the [command line](#command-line). No pip packages or 3DS SDK are needed to play.
4. Close the game and insert the SD card into your computer. Allow **1.5 GiB free** for a fresh conversion, including when updating. Open a terminal in the extracted release folder and run the command for your system.

   | System | Open the importer |
   | --- | --- |
   | Windows | `py -3 import.pyz` |
   | macOS or Linux | `python3 import.pyz` |

5. Choose the **FEZ installation** or its **Content** directory in the first field. In the second, select the **SD card root**. Click **Import** and wait for **Verified 328 files**. Conversion can take several minutes.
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
            ├── boot.bin
            ├── languages.bin
            ├── vistas.bin
            ├── perspective.bin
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

To include English and Russian together, add `--extra-language` with the second installation path. For example, run `python3 import.pyz "/Games/FEZ" --extra-language "/Games/FEZ-RU" --sd "/Volumes/SD"`.

On Windows the importer can also use a libarchive-compatible `tar.exe`. GNU tar cannot decode the required CAB streams. On macOS, `/usr/bin/bsdtar` is suitable. On Debian or Ubuntu, the relevant packages are `python3`, `python3-tk`, `ffmpeg` and `libarchive-tools`. With liblz4, the tested data packs occupy about 450 MiB. Without this optional library, the importer stores larger uncompressed blocks.

## Updates and troubleshooting

### Updating an existing SD card

Back up the entire `3ds/fez` folder. For Homebrew Launcher, replace `3ds/fez/fez.3dsx` with the one in `fez-3ds-v1.0.3.zip`. For HOME Menu, install the new `FEZ-Mini.cia` with FBI. If you use both, update both. The 1.0.2 data pack still works. For a Four Cubes installation or data older than format 12, use the new importer to rebuild the pack from your copy of FEZ.

### Troubleshooting

- **Game data required** — check the directory above. Choosing `3ds/fez` as the SD root creates a second nested path. Raw PAK files cannot be loaded by the console.
- **Incomplete data or version mismatch** — run **Verify SD** or `--verify`, then import again with the matching release. The console checks the index and sizes at startup. The desktop verifier checks all contents.
- **Keeping your saves** — the importer replaces `data` only after verification. Save slots `slot1.a` through `slot3.b` and preferences in `settings.v1` and `language.v1` live beside it. If an interruption left `data.previous`, keep a backup and inspect it before trying again.
- **No audio** — sound requires a working DSP setup. Firmware is not bundled. The game can continue silently.
- **Reporting a bug** — include the version, console model or emulator version, scene, 3D slider position and reproduction steps. Please omit game packs, converted data and saves.

## Controls

| Action | Input |
| --- | --- |
| Move, climb, enter a door | Circle Pad or D-pad, Up at a door |
| Jump or drop through a platform | A or Down + A |
| Talk, read a sign, advance dialogue | B |
| Interact, read mail, use telescope, lift or throw a block | X |
| Finish typing a letter, then dismiss | A or B, pressed separately |
| Rotate after receiving the fez | L / R |
| Look around | Drag and hold on the touch screen. On New 3DS you can also use the C Stick and press ZR to recenter |
| Inventory | Y, L / R to rotate |
| Inspect an item, open the book, turn pages, return | A, then X for the cover, L / R for pages, B to return |
| First-person view once unlocked | Press B to toggle the glasses. Step away from people and signs first. New 3DS also supports ZL. Drag to look around or use the Circle Pad or C Stick |
| World map after the tutorial | SELECT to open, Circle Pad to pan, drag horizontally to rotate or vertically to tilt on the touch screen. The C Stick also rotates and tilts. ZL / ZR or X / A to zoom |
| Pause | START |
| World scale | Settings → World Scale. Use Left / Right or A, then back out with B. |
| Language | In Game Settings, highlight the last row. Use Left, Right or A to switch and B to save. Requires a fresh import with the updated 1.0.3 importer. |
| Text size | Settings → Text Size. Choose 1× or 1.4× (default) for dialogue, hints and letters. The larger font uses a dedicated pixel grid. |

World Scale defaults to **1×**. Press Left once from 1× to select **Original**. This follows the camera scale set by each level, including interiors. Levels without their own setting inherit the previous camera scale.

The five fixed options from 1× to 2× in 0.25× steps apply outdoors. At 1×, a texture pixel fills one screen pixel in a straight view. At 2×, it fills a 2×2 square. With these options, interiors keep their handheld framing. Scripted camera moves and the first-person view keep their own controls in every mode.

The lower-screen counters stay on the left before and after the map tutorial.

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
