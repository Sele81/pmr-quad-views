# PMR Quad Views

Quad views with eye tracking for **Project Motor Racing** in VR.

The game itself draws four views instead of two: two for the surroundings at low resolution, and two sharp ones where you look. This makes DLAA affordable at a high headset resolution.

![Launcher](docs/launcher.png)

> [!IMPORTANT]
> - **Offline only.** The mod replaces a file of the game and changes the running game in memory. Do not use it for online races.
> - **NVIDIA RTX only.** It relies on DLSS / DLAA.
> - **Tested on one headset only: the Pimax Dream Air** (Pimax OpenXR, 72 Hz, RTX 3080 Ti). Other headsets may work, but nobody has tried them yet.
> - Made for game version **2.4.0.1** (Steam). With any other version the quad views stay off.

## Based on the PMR VR Fix by MJFox

This mod is built on top of the **PMR VR Fix 1.2 by MJFox** (MIT License) and contains it. Many thanks! The quad views, the depth correction, the colour correction and the launcher were added to it.

Version 1.1 also takes over ideas and code from the quad views part of his PMR VR Fix 1.5: assigning the four pictures by view, skipping mirrors that a view does not show, and measuring the distance in the eye on the side of the gaze.

Please do not report problems with this mod to MJFox.

## Features

- Four views drawn by the game, with a soft, hardly visible edge
- The sharp area follows your eyes, with an adjustable dead zone
- Depth correction: both sharp areas meet at the distance you look at (dashboard or track)
- Separate resolution for the sharp area and the surroundings
- Mirrors: full, full only where you look, reduced or off
- DLAA, DLSS Quality, Balanced, Performance and Ultra Quality
- Separate DLSS models for the focus and the surroundings
- Exposure, brightness, contrast, saturation and sharpness
- Preview in the launcher that shows the areas and the number of pixels
- The sharp area can be highlighted in colour and its corners can be rounded
- Nearly all settings can be changed while driving

## New in version 1.1

- The surroundings have their own resolution (**Outside**)
- The four pictures are always matched to the right view, so each keeps its own DLSS history and motion data
- New mirror settings. Mirrors that a view does not show are skipped.
- When eye tracking drops out for a moment, the sharp area stays at its last position
- The game can use its own image database again, which it ignored before. This shortens the start.
- New launcher with a preview, corner radius and focus highlight

## Performance

One measured setup: RTX 3080 Ti, Pimax Dream Air, DLAA, focus 25 x 23 %, low graphics settings. About 71.7 fps on average at 72 Hz in a race at Monza. The graphics card has no headroom left there.

On the same PC, all mirrors together cost about 2 ms per frame. **Reduced** mirrors are the first thing to try when you need more fps.

## Requirements

- Windows 10 or 11
- Project Motor Racing on Steam, version 2.4.0.1
- An NVIDIA RTX graphics card
- An OpenXR headset. Eye tracking has to be available to OpenXR games. Without it, the sharp area stays in the middle.

## Settings

| Setting | Default | What it does |
|---|---|---|
| Focus width / height | 25 % / 23 % | Size of the sharp area. Larger costs a lot of performance. Needs a restart of the game. |
| Focus resolution | 100 % | Resolution inside the sharp area, 100 % is the full resolution of the headset. Needs a restart. |
| Outside | auto | Resolution outside the sharp area. Auto uses as many pixels as the sharp area at 100 %. Needs a restart. |
| Soft edge | 20 % | How gently the sharp area blends into the surroundings |
| Corner radius | square | Rounds the corners of the sharp area |
| Dead zone | 1.5° | How far your gaze can move before the sharp area follows |
| Eye tracking | on | Off: the sharp area stays in the middle |
| Depth correction | on | Moves the sharp area in each eye to match the distance you look at |
| Warning sound | on | Three low tones when eye tracking freezes |
| Highlight focus area | off | Shows the sharp area in magenta, red or green |
| Mirrors | full | Full, full only where you look, reduced or off |
| Mode | DLAA | DLAA, Ultra Quality (77 %), Quality, Balanced, Performance |
| Model in focus / outside | K / F | DLSS model for the sharp area and for the surroundings |
| Exposure, Brightness, Contrast, Saturation | 0 | Colour correction, on track only. 0 means unchanged. |
| Sharpness | 0 | Sharpens the focus only |

The settings are stored in `quadviews.ini` next to the launcher. **Reset all** restores the defaults.

The log file contains your settings and measured times. Nothing is sent anywhere.

## What it changes

- In the `x64` folder of the game, `openxr_loader.dll` is replaced by the mod. The original is kept there as `openxr_loader_orig.dll`, and the mod passes all calls on to it.
- `pmr_vr_fix.ini` is added if it does not exist yet, and the mod writes `pmr_vr_fix.log`.
- The program file of the game is not changed on disk. The mod changes game code only in memory while the game runs.
- The launcher does not connect to the internet.

## How it works

- The mod hooks the OpenXR display of the game engine and adds two focus views to the two eye views.
- The surroundings are drawn with coarser shading (2x2), and objects outside a view are skipped for that view.
- Each view has its own DLSS history. A filter removes invalid pixels in the surroundings before DLSS.
- The focus images are sent to the headset as a second projection layer with a transparent edge.
- The distance for the depth correction is read from the depth image of the game at the point you look at.
- The sharpness is a simple filter written for this mod. It is not AMD CAS.

## Install

1. Download the ZIP from the releases and extract it to a permanent place.
2. If you already use the PMR VR Fix, keep a copy of your `openxr_loader.dll`.
3. Open `PMR Quad Views.exe` and click **Install**. The original file of the game is kept.
4. Start Steam, then always start the game with **Start game**. Started directly from Steam, the quad views are off.

Turn off other quad views or foveated rendering tools for this game. Windows may warn about an unknown program because the launcher is not signed.

**Update from 1.0:** close the game, extract the new files over the old ones and click **Install** again. Keep your `quadviews.ini` if you want to keep your settings.

**Uninstall** restores the original file of the game.

## What to expect at the start

- **Switching to VR can take up to about 40 seconds.** Version 1.1 should shorten this, but the game may still need that long until the picture appears in the headset. Please be patient and do not close it.
- **On track, the picture starts in low resolution.** The quad views are loaded after about 2 to 3 seconds, then the picture becomes sharp. The same happens when you return from the menu.
- **It is not perfect yet.** You may see some artefacts, see [Known limits](#known-limits).

## Adjust it to your PC

The defaults are only a starting point. They were chosen for one PC, and **the sharp area is deliberately small** to save performance.

1. Drive with the defaults first and watch your frame rate.
2. If your graphics card has headroom, raise **Focus width** and **Focus height** step by step and restart the game after each change.
3. If the frame rate is too low, set **Mirrors** to Reduced first. If that is not enough, change **Mode** from DLAA to Ultra Quality, Quality, Balanced or Performance.
4. Then set the soft edge, the dead zone, the sharpness and the colours to your taste.

## Known limits

- This is an early version. Some artefacts are still visible now and then.
- When you look from the cockpit to the track, the focus needs a moment to follow. Part of this is the delay of eye tracking itself.
- Trees and bushes can change their shape now and then. The game does this too.
- Distant trees are flat pictures that change as you get closer. That is how the game draws them.
- Rare short white flickers are possible, and trees in front of the sky can shimmer in a few places.
- A game update will probably break the quad views until the mod is adapted.
- Sharpness has been tested in the headset, the other colour controls only on the PC so far.

## Troubleshooting

- **No quad views:** start the game with the launcher, not from Steam. The line `Quad Views V2 stage 1: active` in the log shows that the mod fits your game version.
- **Too few fps:** choose Ultra Quality or lower the graphics settings of the game.
- **Edges shimmer:** lower the sharpness.
- **The sharp area does not follow your eyes:** turn eye tracking off and on again in the software of your headset.
- **After a game update:** click **Install** again. If the quad views stay off, the mod has to be adapted.

The button **Logs** opens the log files. Please attach the newest one when you report a problem.

## Build

Visual Studio C++ build tools are needed. Run `build.ps1` in an "x64 Native Tools" prompt. The comments in the added code are in German.

## License

MIT, see [LICENSE](LICENSE). The original license of the PMR VR Fix is in [LICENSE_vrpatch.txt](LICENSE_vrpatch.txt).

Not affiliated with the makers of the game, Pimax or NVIDIA.
