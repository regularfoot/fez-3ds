# FEZ³DS 1.0.2 — Time to head back to the village

**FEZ on 3DS has come a long way in the last few days.** After a ton of bug fixes, it finally feels right to play.

I rushed the last release. Since then, I’ve checked jumps across the whole game and gone back over the trickiest routes, especially the sewers and the climb to the owl. If the physics made you put the game down, **now’s a good time to give it another go**.

## What’s changed

- **Better footing for Gomez.** Fixed false ledges along brick walls and on the way up the pyramid. Gomez no longer slips behind the ledge by the village clothesline. I also fixed how he grabs hanging ladders when the world turns.
- **Water and platforms move together.** Turn a valve and the raft follows the water as it drains. I also fixed cases where the water level dropped too far.
- **A livelier village.** The windmill spins again as Dot flies over the rooftops. Dialogue bubbles are smaller, and Geezer’s letter opens on the left in the same font as the dialogue.
- **Less shimmer.** Fixed layering around pipes and the waterfall during turns, adjusted the camera zoom at the top of the pyramid, and refined the ending effects.
- **Smoother on Old 3DS.** I optimized black holes and `QUANTUM`. In a stereo test of that room, average performance went from 20.7 to 24.8 FPS, up nearly 20%. I also turned up the volume on the built-in speakers.

## First-person view, stereoscopic 3D and anaglyph

**Gomez’s sunglasses.** New Game+ lets you see the world through Gomez’s eyes. Stronger stereoscopic depth makes the distance between the nearest rooftop and the faraway islands much easier to see.

**The sky feels alive.** Clouds and stars no longer stay fixed on the screen or follow your gaze. As you look around in first person, clouds drift by at their own pace and the stars hold their positions in the sky.

Press **B** to put the sunglasses on or take them off. Look around with the stylus, the Circle Pad, or the C Stick on New 3DS.

**Stereoscopic 3D.** You can now adjust how far blocks pop out of the screen and how deep the background goes. Both settings work in first person too. They each default to **50%**, and the 3DS slider still controls overall strength.

**Red/cyan anaglyph.** You can now see FEZ in 3D even on a **2DS**. After the 64-cube ending, start New Game+ and get the glasses again. You’ll find **Anaglyph** in Settings. You’ll need a physical pair of 3D glasses with red over your left eye and cyan over your right. The built-in stereoscopic display switches off while anaglyph is active.

## From the first jump to both endings

**All 1,968 checkpoints matched on a physical Old 3DS.** The accelerated playthrough covered 153 locations, reached both endings and collected all 32 cubes and 32 anti-cubes. All 138 map nodes turned gold. Gomez finished without a single fall.

The Old 3DS rendered 31,120 stereo frames with no fallback to mono. This run compared gameplay data with the Mac reference at each checkpoint. It used the Atlas test build and skipped frames between checkpoints. I also checked 321 routes to pickups and doors on Mac.

## Updating from 1.0.1

Back up `3ds/fez` first. For Homebrew Launcher, replace `3ds/fez/fez.3dsx`. For HOME Menu, install the updated `FEZ-Mini.cia` with FBI. Keep your saves and imported data.

First-time players need their own copy of FEZ 1.12 for PC. The public port downloads contain no game data. See the [installation guide](https://github.com/regularfoot/fez-3ds/blob/v1.0.2/README.md#install) for the desktop installer and Python options.
