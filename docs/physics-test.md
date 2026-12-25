# Physics and rendering checks on Nintendo 3DS

Build with `sh tools/build.sh --physics` and copy `build/fez-physics.3dsx` into `/3ds/fez-physics/` on the SD card. The default game data directory is `sdmc:/3ds/fez/data`. To use another existing data pack, set `FEZ_TEST_DATA` to its SD path without spaces when building. The test ignores `fez-test.cfg` and uses in-memory progress. Each completed benchmark keeps a copy of the physics, rendering and trial logs for its launch method.

Launch **FEZ³DS Physics** from Homebrew Launcher. Leave the controls idle. The loading bar stays near the end during scene checks. Wait for the FPS table on the lower screen and press START to exit.

For the installed test, run `sh home/mini.sh --physics` after the Physics build with `C` pointing to the makerom and banner utilities. Install `build/FEZ-Physics.cia` using FBI. Its title ID is `000400000F3E4300`. It reads the same SD data as the test 3DSX and uses the same diagnostic filenames. After both runs reach the FPS table, use the updated FEZ-Sync.command once. The latest run is in the report directory. The other launch’s most recent completed logs are in its 3dsx or cia subdirectory, which may contain an earlier build if only one format was retested. Both CIA packages request 80 MB on Old and 178 MB on New. Compare the reported heap sizes, cache usage and trial times on the console. The emulator can supply different memory sizes and report an installed launch for a directly loaded 3DSX.

* `fez-physics.log` records a sample jump from a clear static floor in each eligible view, a held valve and raft test, and the collectible, bomb, door and ladder checks. Scenes with no eligible floor report zero jumps. The checks use isolated starting states, including solved puzzles for collectible checks. They do not measure continuous campaign completion.
* `fez-physics.log` also reports heap sizes and the 321 button sequences from `tests/approaches.txt`. A successful replay ends with `diverged=0`.
* `fez-render.log` records 120 measured frames per trial after 30 warmup frames. Compare full-screen and bounded at the same eye count and sampling rate. Each group includes a baseline without holes, full-screen and bounded effects, an anaglyph trial and a return to the default display. The first three trials use fixed 4× sampling. With anaglyph1x=1, active red-cyan trials must use 1× for both eyes and disable native stereo. The locked mono control stays at 4×. The last trial (adaptive) uses the in-game sampling budget. Check x1, x2 and x4 to see how many frames used each rate. Older reports without anaglyph1x use 4× for red-cyan. Reports without adaptive label the final trial restored and use 4× throughout. Groups cover static rails in mono and stereo, then rotating waterfall and rails in stereo. Check peakVolumes, holeClipped, missed, p95 (microseconds), atlasSlots and atlasHits. CHECK on the lower screen indicates unexpected coverage or a display mode mismatch.
* If startup fails, look for `fez-error.txt`. A partial run can leave an incomplete report.
* Each completed trial is also saved immediately to `fez-trials.log`. If a frame stalls, check `fez-stall.log` for the frame and stage. The stall log appends across runs.

Run the same build with 3DS Test Lab on macOS using `python3 -B tests/lab_physics.py /path/to/3ds-test-lab build/fez-physics.3dsx build/data /path/to/new-report`. This uses a temporary Azahar profile, the Lab launcher and its FEZ completion check. It verifies all twenty trials, the incremental report and the final memory balance. Emulator FPS cannot predict Old 3DS performance.

The host entry point is `tests/physics_test.cpp`. Link it with the same game sources as `tests/world_test.cpp` and pass the data directory as its only argument.

## Wi-Fi transfers

Build the standalone receiver with `sh tools/build.sh --sync`. On the SD card put `fez-sync.3dsx` in `/3ds/fez-sync/`, create `/cias/` and install the Physics 3DSX as above. Run `python3 -B tools/sync/FEZ-Sync.command --pair "/Volumes/SD NAME"` once with the card mounted. Keep both copies of pair.bin private.

Copy `FEZ-Sync.command` into a Mac folder with the same relative `3ds/fez-physics/fez-physics.3dsx` and `cias/FEZ-Physics.cia` paths. Launch FEZ Sync from Homebrew Launcher on a trusted local network. Run the Mac script and enter the displayed address. Reports go into a new directory under `reports/`. By default the script replaces the Physics 3DSX. Use `--logs` for reports alone or `--cia` to transfer the test CIA and then install it manually via FBI. The receiver accepts one connection. Transfers are authenticated but unencrypted.

## Continuous campaign on Old 3DS

After the native game tests generate `build/test-objects/atlas.bin`, run `sh tools/build.sh --atlas` with the same `FEZ_TEST_DATA` as Physics. The resulting `build/fez-atlas.3dsx` includes the cold-boot input recording in RomFS. It reads installed game data, uses in-memory saves and ignores the SD diagnostic config. Every physics tick runs. The LCD renders near checkpoints, so jumps between scenes are expected. This mode does not measure FPS. START stops the replay early.

Place `fez-atlas.3dsx` beside `FEZ-Sync.command` on the Mac. Run `./FEZ-Sync.command --atlas` while the receiver is open. It fetches the current logs and uses the existing Physics 3DSX slot for Atlas. Exit Sync, launch Atlas in Homebrew Launcher and let it return automatically. Reopen Sync and run the ordinary Mac command to retrieve logs and restore Physics. The installed CIA stays in place. Retrieve any previous Physics reports before launching Atlas, as the tests share the SD trace and rendering logs.

Verify the downloaded logs with the matching build and native trace.

```sh
python3 -B tests/check_atlas.py build/test-objects /path/to/report --telemetry-only --embedded build/fez-atlas.3dsx
```
