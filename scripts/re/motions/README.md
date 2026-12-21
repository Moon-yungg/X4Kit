# Motions: checks with Blender

Used for docs/ANIMATIONS.md ("Status"). Inputs come from `x4kit-cli motion export`; nothing of the game is kept here.

| Script | What |
| --- | --- |
| `pass.py` | `blender --background --python pass.py -- in.glb out.glb`: Blender's import and export, nothing changed (does an edit in Blender keep the game's skeleton?) |
| `foreign.py` | `... -- walk.glb foreign.glb`: the motion on a rig of its own: Mixamo's names, T-pose, 25 % larger, other proportions and bone axes |
| `wave.py` | `... -- walk.glb wave.glb`: a new action on the game's skeleton that raises the right arm and waves (the test mod's idle) |
| `cmpglb.py` | `python cmpglb.py a.glb b.glb [seconds]`: limb directions, joint places and turns, foot speeds of two animated scenes with the game's bone names |

```
x4kit-cli motion export walking01 -o walk.glb --no-textures
blender --background --python foreign.py -- walk.glb foreign_walk.glb
x4kit-cli motion import foreign_walk.glb --replace walking01 --way keep --dry-run -o back_walk.glb
python cmpglb.py walk.glb back_walk.glb
```
