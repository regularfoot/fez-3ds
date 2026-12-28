# FEZ³DS 1.0.3 — From ledge to ledge

**Updated 1.0.3 builds** bring back **Help & Options → Game Settings → Language**. Switch with Left, Right or A and press B to save. The English and Russian PC editions we tested offer nine languages each. Choose the other edition in the optional third field of the importer for all ten.

The jump to the high shelf in the lighthouse works again. And when a door leads to a distant island, you can follow the camera all the way across and see where you landed.

## Movement and puzzles

- Gomez grabs ledges more reliably during a jump and hangs on the visible edge outside his house. Fixed false landings on wall seams at the lighthouse, in the sewers, at the lava fork and along the rails.
- Ladders, vines and corners keep Gomez in place as the world turns. Picking up, carrying, setting down and throwing objects now follow his animations more closely.
- Solved tuning forks stop supporting Gomez when they disappear. The hidden support in the sewer QR room no longer blocks the anti-cube. Both fixes also apply when you return to a solved room.
- Fixed the point where the green sewer pipe hides Gomez as he climbs inside.

## Camera, 3D and text

- Doors between distant islands now take you across the gap in one camera move. **Original** joins the camera scale options. The default stays at **1×**.
- Restored missing floors and walls in first-person view with the sunglasses. QUANTUM blocks have their top and bottom faces back. Reduced texture flicker around the lighthouse and adjusted the owl statue’s rendering in the right eye.
- A dedicated **1.4×** pixel font makes dialogue, hints and letters easier to read. **1×** remains available. New installations start with stereo depth at **50% in front** of the screen and **100% behind** it.

## Performance and sound

- Reduced the work needed to move the little blocks with eyes in VISITOR and animate cube shards flying to the counter. Warp gates render faster, and picking up an item takes less time to update the map and counters on the lower screen.
- Cut down on duplicate geometry in QUANTUM and scenes with black holes. The sunglasses still show the extra surfaces you see when looking up or down.
- Improved audio buffering in the industrial district and the water tower. Fixed the timing of footsteps, climbing and interactions with objects.

## Tested through both endings

A full controller replay on Mac covered 153 locations, collected all 32 cubes and 32 anti-cubes, found all four owls and turned all 138 map nodes gold without a fall. The test reloaded 1,210 automatic saves along the way.

During development, a physical Old 3DS passed 1,968 campaign checkpoints and 321 shorter routes. The final movement and performance changes were tested locally on Mac and in Azahar with the Old 3DS profile. These tests do not establish a fixed frame rate on hardware.

**Known issue.** An Old 3DS recorded rare pauses in CODE_MACHINE and STARGATE_RUINS during regular play. This build separates the timing of the two screens. We could not reproduce these pauses in the emulator. A new hardware check is still needed.

## Updating from 1.0.2 or the first 1.0.3 build

Back up `3ds/fez`. To enable language selection, download the revised 1.0.3 files and reimport your copy of FEZ. Replace `3ds/fez/fez.3dsx` for Homebrew Launcher or install the new `FEZ-Mini.cia` with FBI for HOME Menu. The standalone installer copies both to the card. You still need FBI to install the Mini CIA.

Your saves carry over. Older data packs (formats 12–15) still work in their original language. A fresh import also gives you the original textures on the top and bottom faces of QUANTUM blocks.

First-time players need their own copy of FEZ 1.12 for PC. The downloads contain no game data. [Installation guide](https://github.com/regularfoot/fez-3ds/blob/main/README.md#install)
