# Skies

What stands around the sectors of a cluster (sun, planets, nebulae, stars) and how X4Kit shows and changes it.

## Status

| What | How sure |
| --- | --- |
| What a sky is made of, sizes, distances, materials | **data**: all skies of the game and its DLCs read |
| How planets, their air, gas giants, suns and star fields are painted | **data**: the game's shader sources; the preview leaves out what moves, clouds' relief and lens effects |
| Changing a sky of the game | offline: patches apply, taking back leaves nothing behind. Not tried in the running game |
| Own skies: copy, move, recolour, own pictures, own planets and models | offline: written, read back, patches without errors. **In game** (9.00): own planets, a 3D model, a picture and moved parts show as built |

## What the game has

There is no skybox. A cluster's macro names a component (`assets/environments/cluster/<cluster>.xml`), and that one has ordinary parts, metres large:

- **background**: a shell of radius 4.5e8 to 6e8 m (`p1_simple_unlit`, colours in the vertices);
- **stars**: a mesh with repeated pictures (`p1_starfield`) and 9 000 to 26 000 single `<star>` entries among the lights of the component's layer;
- **nebulae**: meshes with pictures that add their light (radius 4e8 to 8e8 m), all around or as single clouds;
- **planets and moons**: globes of radius 1.5e7 to 5e7 m, 0.7e8 to 3e8 m away, with the shaders `p1_planet_*`. They are put together from masks: ground, detail, height colours, climate, ice, water, city lights, clouds;
- **atmospheres**: a slightly larger globe that reckons scattered light (S. O'Neil's method, `planet_atmosphere_scattering`); **rings**: flat meshes with transparency;
- **sun**: a point light 3.5e8 to 4.3e8 m away with a lens effect, plus one ambient light.

All sectors of a cluster share its sky. Nothing in it can be reached. X4Kit accepts places up to 1e10 m; the game's farthest reach 9e8 m.

## Own skies

An own sky is a component `sky_own_<id>` in the mod with its folder of models and pictures, written by `core/src/sky.cpp`. It always begins as a copy, which brings
its own materials along: changes never reach the cluster it came from. A cluster gets it like any other sky ([MAP.md](MAP.md), `set_sky`).

- **Place, turn, size** of a part; what hangs on it goes along. A new size is written into the mesh and the bounds.
- **Look**: `base_hue_shift`, `base_saturation_shift`, `base_brightness_shift` of the material, `color_atmo` of air, `color_emissive` of what shines.
  Two shaders need care (**in game** and their code): `p1_stars` (star clouds) lists the shifts and `color_emissive` but uses neither, so a coloured part gets
  `p1_complex_unlit`; air uses `color_atmo` only while red is below 255, at full red it turns white, so X4Kit writes 254.
- **Picture**: another texture for the ground of a planet or a nebula (PNG, JPG, BMP, DDS). What a planet of the game has beside it (climate, height colours) no longer fits then
  and goes: the globe takes the plain surface shader.
- **Added**: parts of another sky; a planet from a picture twice as wide as high, with lights at night, relief and air if wanted; a picture in the sky (black is clear); a picture all around;
  a 3D model (GLB, glTF, FBX, OBJ).
- **Light**: colour, brightness and place of the suns, colour and brightness of the light in the shade; the single stars can go.

A sky a cluster still has cannot be removed.

## Changing a sky of the game

The same edits work on a sky of the game (or of another mod): X4Kit then writes a patch of its component, so the cluster keeps its sectors, gates and scripts, and every
cluster that shows this component changes along. "Reset to game" (`sky remove`) takes all of it back.

- Moves, lights and removals need nothing but the patch. A size, look, picture or addition needs meshes and materials of its own: the component's `<source geometry>` then
  names the mod's folder `sky_own__<id>_data`, which holds all of its meshes (about 5 MB, 40 at most), and the material library gets a collection `sky_own__<id>`.
- `project_diff_options` replaces the element with the lights whole once more than 100 of them change: without its single stars a sky is one operation, not 9 000 to 35 000.
- `libraries/mapdefaults.xml` keeps naming a planet that was taken out: the game's code only logs "Could not find a world matching part". Scripts that show or hide a part
  (terraforming) find nothing to change then.

## In the editor

"Universe" > "Skies" (`frontend/src/sky/`). `skyScene.ts` draws two scenes one after the other: what lies all around goes with the camera, the rest has its place.
"As in the game" looks from the middle, "From outside" flies round. `skyMaterials.ts` has the shaders;
they give linear light into a 16-bit picture, and a last pass turns that into the screen's colours (exposure 1.35 and an ACES curve, set by comparison with screenshots of
the game). The game's eye adapts to dark and bright views, the preview's does not. Moves and looks wait for Save; what is added is written at once, because it brings files.

"What gets written" (the `</>` button, `sky.preview`, `preview_sky`) shows the patches before they are saved and what the mod already has; each file opens in "Game files" from
there. Long texts are cut at 100 000 characters.

Command line: `sky list | show | copy | edit | add | remove` ([CLI.md](CLI.md)); host and MCP: `sky.*`.
