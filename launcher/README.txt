PMR Quad Views 1.1.0
====================

Quad views with eye tracking for Project Motor Racing in VR. The game itself
draws four views: two for the surroundings at low resolution and two sharp
ones where you look.

This mod is built on top of the PMR VR Fix by MJFox (MIT License, see
LICENSE_vrpatch.txt) and also uses ideas and code from his version
1.5. The quad views, the colour correction and the launcher were added to it.

OFFLINE ONLY: the mod replaces a file of the game and changes the running game.
Do not use it for online races.

What you need
- Windows 10 or 11 and the Steam version of the game, version 2.4.0.1.
  With any other version the quad views stay off.
- An NVIDIA RTX graphics card (DLSS / DLAA)
- An OpenXR headset. Without eye tracking the sharp area stays in the middle.
- Turn off other quad views or foveated rendering tools for this game.

Install
1. Extract this folder to a permanent place.
2. If you already use the PMR VR Fix, keep a copy of your openxr_loader.dll.
   The launcher also saves it in its "Backup" folder. An existing
   pmr_vr_fix.ini is kept.
3. Open "PMR Quad Views.exe" and click "Install".
4. Start Steam, then always start the game with "Start game".
   Started directly from Steam, the quad views are off.

Windows may warn about an unknown program because the launcher is not signed.

Update from 1.0
Close the game, extract the new files over the old ones and click "Install"
again. Keep your quadviews.ini if you want to keep your settings.

Uninstall
Click "Uninstall". This restores the original file of the game. If you used the
PMR VR Fix before, put your own copy back afterwards.

What to expect
- Switching to VR can take up to about 40 seconds. Please be patient.
- On track, the picture starts in low resolution. The quad views are loaded
  after about 2 to 3 seconds, then the picture becomes sharp.
- It is not perfect yet. You may see some artefacts.

Adjust it to your PC
The defaults are only a starting point, and the sharp area is deliberately
small to save performance. If your graphics card has headroom, raise width and
height step by step (restart the game after each change). If the frame rate is
too low, set the mirrors to "Reduced" first, then change the mode from DLAA to
Ultra Quality or a DLSS mode.

Good to know
- Tested on one PC only so far: RTX 3080 Ti, Pimax Dream Air, Pimax OpenXR,
  72 Hz. About 71 fps with DLAA. Other headsets are untested.
- Sharpness is tested in the headset, the other colour controls only on the PC.
- Depth correction: both sharp areas meet at the distance you look at, for
  example the dashboard. It can be turned off in the launcher.
- Three low tones mean that eye tracking has frozen. This can be turned off.
- If something goes wrong, the button "Logs" opens the log files. The line
  "Quad Views V2 stage 1: active" shows that the mod fits your game version.
