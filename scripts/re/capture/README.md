# Face recorder research scripts

How the face recorder's mapping (`frontend/src/capture`) was measured and how exact it is (docs/ANIMATIONS.md, "Webcam").
Everything runs in a headless Edge of its own (`lab.mjs`: own profile, no window, no camera) on game heads exported to a
scratch folder with `x4kit-cli character export <head.xac> -o <name>.glb`; nothing touches the game folder.

| Script | What |
| --- | --- |
| `lab.mjs <heads folder> <script.js>` | serves `lab.html`, three.js and the pinned MediaPipe files, runs the script in the page, saves what it posts into the heads folder |
| `lab.html` | a head posed with known face shapes (and turned), rendered at 512 px; `look()` is what the tracker says (52 scores, 478 landmarks) |
| `build_table.mjs <x4kit-cli> <work> [--keep]` | exports every human and Split head, runs `table.js`, writes `frontend/src/capture/table.json`: per head and shape where the tracked points go, how far its blink shuts the eyes, and the directions turning the head moves them (left out by the mapping) |
| `samples.js` | `samples.json`: per head the rest, every shape alone, 150 mixtures as speech has them (two sounds, a blink, a smile or a brow), a third of them turned |
| `evaluate.mjs <samples.json>` | the shipping mapping against those mixtures: how much of the mouth's movement it explains, how far the blink is off; with each head's own shapes and with the other heads' only |
| `clip.js` | 120 pictures of a head speaking with known shapes: `ffmpeg ... -f yuv4mpegpipe` makes the camera clip for automated runs (`X4Kit.exe --fake-camera`) |
| `responses.js` | the tracker's 52 scores per shape (the first look; the landmarks proved better) |

Rerun after a game update that brings new heads: `build_table.mjs`, then `evaluate.mjs` on a new `samples.json`.
