## FEZ³DS 1.0.3

- Restored the in-game language selector for up to ten languages. Update your launcher and reimport with the revised 1.0.3 importer. An optional second FEZ installation lets you keep English and Russian together. Your choice is saved across restarts.
- Restored the jump to the high shelf at the lighthouse. Fixed false ledges, corner hangs, ladder and vine transitions, pipe clipping and handling of carried objects.
- Removed invisible supports left by solved tuning forks and the sewer QR puzzle, including after a reload.
- Added camera flyovers to distant islands, an original camera scale option and a dedicated 1.4× font for dialogue, hints and letters. The default world scale remains 1×. New stereo defaults are 50% in front and 100% behind the screen.
- Restored first-person surfaces, reduced shimmer and optimized QUANTUM, black holes, moving eye blocks, warp gates, cube shard animations and lower-screen updates.
- Improved industrial audio streaming and the timing of movement and interaction sounds.

The full local controller replay reached both endings with 64 cubes, four owls and all 138 map nodes gold. The 1.0.2 game data still works. Reimport to get the original QUANTUM top and bottom textures. [Full notes](https://github.com/regularfoot/fez-3ds/blob/main/docs/release-1.0.3.md) · [На русском](https://github.com/regularfoot/fez-3ds/blob/main/docs/release-1.0.3.ru.md)

## FEZ³DS 1.0.2

- Fixed false landings on the pyramid and sewer walls, corner grabs in the village and transitions onto hanging ladders. Rafts follow water as you turn the valve.
- Added separate depth settings in front of and behind the screen, both at 50% by default. Improved first-person stereo, cloud movement and the star field. Added unlockable red/cyan anaglyph.
- Reduced texture shimmer, fixed pipe and waterfall layering, adjusted the summit camera and ending effects, and restored the village windmill during Dot’s flyover.
- Made dialogue more compact and moved Geezer’s letter to the left. Increased speaker volume and optimized black holes and QUANTUM.
- Mini CIA requests 80 MiB on Old 3DS and 178 MiB on New 3DS.

The accelerated Atlas run on a physical Old 3DS matched all 1,968 checkpoints in 153 locations with no falls. It reached both endings and collected all 64 cubes. [Full notes](https://github.com/regularfoot/fez-3ds/blob/v1.0.2/docs/release-1.0.2.md) · [На русском](https://github.com/regularfoot/fez-3ds/blob/v1.0.2/docs/release-1.0.2.ru.md)

To update from 1.0.1, back up `3ds/fez` and replace `3ds/fez/fez.3dsx` or install `FEZ-Mini.cia` with FBI. Keep your existing imported data.

## FEZ³DS 1.0.1

- Improved ladder transfers after rotating the world and fixed several false ledges and missed landings in the mines.
- Fixed bomb placement, flashing and access to blocked doors. Improved pickup checks through walls.
- Fixed X placement in the four-socket puzzle and adjusted Gomez’s visibility during door openings and ledge climbs.

Existing 1.0.0 installations can replace `3ds/fez/fez.3dsx` or install the updated `FEZ-Mini.cia` with FBI. Keep your imported data and back up your saves first.

New installations require your own copy of FEZ 1.12. See the [installation guide](https://github.com/regularfoot/fez-3ds/blob/v1.0.1/README.md). No original game data is included.

Targeted gameplay tests passed. A full two-ending replay has not been repeated for this patch.

# FEZ³DS 1.0.0

- Includes a public Mini CIA for HOME Menu and a 3DSX for Homebrew Launcher. Both require a local import from FEZ 1.12.
- Updated movement timing, camera transitions, touch controls and the two endings. The latest visual adjustments to the 32-cube ending still need hardware verification.

- B41 adds a hand-drawn loading illustration and a light progress meter. Both endings use the revised summit camera. The 32-cube finale now reveals a cyan cube inside the white shell. Later color transitions still differ from the Mac version.
- Startup progress follows the loading stages. Format 14 batches scene headers in `boot.bin` and stores distant views in `vistas.bin`. The loader also accepts formats 12 and 13.
- Options now include a world scale from 1× to 2× in 0.25× steps. The initial setting is 1.5×. Indoor and scripted framing stay fixed. Bottom-screen counters start in the same position they occupy beside the map.
- Dark scenes use a dithered light around Gomez and his guide. Cloud layers, liquid surfaces, animated planes, door tints and sky lighting have been revised using comparisons with the Mac version.
- Offline reports cover 156 locations at four times of day. The optional screen comparison covers all five scales, both eyes, the first-person camera and turns.
- The campaign replay now reaches all 138 gold map nodes, both endings, New Game Plus and the Temple of Love reboot.
- The importer reads the 156 scene files, including three without a known entrance from the campaign. The earlier preview requires a fresh import.
- F3S2 slots are read on upgrade. Back up your saves before the first F3S3 write if you plan to use the previous version again.
- Character checks cover 65 residents, 304 animals and 9 owls. The importer keeps their original animation frames, timings, motion settings and sound assignments.
- Gomez steps into reading position before a close conversation. The replay checks speech timing at the school and at four owl roosts.
- Entry scripts now set the hour in six scenes, correct the tree orientation in TREE_OF_DEATH and position the screw lifts when returning from above.
- The upper LAVA checkpoint waits for safe ground. A second rise starts after two seconds, and a submerged respawn point triggers a fade and checkpoint restart.
- The 32-cube ending uses the original boot image from the opening atlas. This fixes an invalid sprite lookup in HEX_REBUILD on Old 3DS.
- The sound mixer adapts to available memory. Short effects stay in RAM and all other sounds use the existing stream cache.
- The full-run save ledger checks the source of every gold cube and anti-cube, including shared QR rewards. The mixer test replays the same inputs with the handheld buffer size.
- Data format 13 adds a private, locally generated perspective bundle. First-person mode uses a rectilinear stereo projection and meshes for horizontal surfaces. Reimport to see the new geometry.
- The menu and inventory animate focus changes. The two FEZ title sequences use GPU geometry. The ceremony, the handoff to the hat and the village flyover have updated lighting and depth.
- Gomez can traverse adjoining vines, stays visible against grass at a ledge and keeps his depth during turns. Rain impacts use the actual extents of the supporting surfaces.
- Indoor movement now accounts for furniture collision masks. First-person views use the original eye height and keep walls and floor decals visible while turning. Existing format 13 data works without another import.
- The glasses use an independent antialiasing budget. The first regular frame restores the previous quality in 2D and stereo. Both eye-specific terrain lists stay in memory while looking around when the full pool fits. Reopening the glasses in the same room reuses the loaded geometry.
- Dynamic antialiasing and overlapping stereo submissions target the refresh rate of Old 3DS. First-person views and complex outdoor scenes can still drop frames. The diagnostic build includes frame timing, title, first-person, grip and selection tests.
- An earlier ARM test client passed all four scenarios in Azahar and on a physical Old 3DS over Wi-Fi. The accelerated hardware run matched 1,968 campaign checkpoints. Real-time device playtesting and scene-by-scene visual comparison remain ongoing. See [test coverage](docs/testing.md).

## FEZ³DS v0.1.0-alpha · Four Cubes

The first public preview covers the opening of the game through the four-cube door. Explore 33 scenes, collect cube bits and use the fez to rotate the world. The full story and all puzzles are still in development.

### Download and play

Download **fez-3ds-v0.1.0-alpha.zip** and extract it on your computer. Read **README.md** or **README.ru.md** inside. You need your own installed PC copy of FEZ 1.12, Python 3.9+, FFmpeg and bsdtar.

Run `python3 import.pyz` or `py -3 import.pyz` on Windows. Select the game folder and SD root, import the data and copy `3ds/fez/fez.3dsx` to the same location on the SD card. For Azahar, choose the emulator’s `sdmc` folder as the SD root.

The archive contains no game data. The accompanying `SHA256SUMS` covers the release ZIP.

### Included

- Native ARM11 build with stereoscopic rendering during movement and rotation.
- Three save slots, lower-screen counters, world map and treasure map views.
- Desktop importer with folder selection, command-line mode and file verification.

### Known issues

- Lighting during the fez descent still needs adjustment.
- The title glitch after gaining powers differs from the original.
- The title zoom can stutter.
- Gomez can show through scenery during Dot’s flyover.

The importer was tested with Russian PC 1.12 data on macOS. Other editions and host systems have not been independently verified for this release.
