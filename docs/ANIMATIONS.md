# Animations: the game's, and one's own

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21, Blender 5.3.

- The files: **offline, proven**, byte for byte over all 73 526 (formats/xsm.md).
- Game motion -> glTF -> game motion: **offline, proven**. `x4kit-cli motion check --roundtrip`: 1006 of 1037 motions the
  game's characters use come back within 0.022 degrees, 0.01 cm and 0.002 of a face shape (16-bit quaternions and float
  rounding); the other 31 are for characters without a body here (2), or move face shapes no current head has (15), or
  scaled helper tracks of Paranid and Teladi bodies (14, written as they are). Through **Blender 5.3** (import, export,
  X4Kit import) the walk comes back within 0.03 degrees and 0.03 cm, a smile exactly.
- Another rig: **offline, measured**. The game's walk moved by Blender onto a rig with Mixamo's names, T-pose, 25 % larger,
  other proportions and bone axes, then back: arms, spine and head follow within 0.01 degrees, hips within 0.7 cm, legs
  within 2 to 8 degrees (they give way so that the feet keep where the file puts them), planted feet slide 0.08 cm a second
  more than in the file. Mixamo's own files, Rigify and VRM rigs: **not tried** with real files (names from the NPC import,
  CHARACTERS.md).
- Into a mod: **offline**. Replacement and a new name for scripts are patches of `libraries/character_components.xml` that
  apply without errors (`check`), and removal leaves nothing. The way is that of Egosoft's DLCs: ego_dlc_terran names 383
  animations as `extensions/ego_dlc_terran/assets/...`.
- **Not tried in the running game**: everything. A test mod is in "In the game" below.

Code: `core/src/motion.cpp` (files), `core/src/motion_rig.cpp` (clips, glTF, another rig, trimming), `core/src/animation.cpp`
(the game's uses, the mod), `apps/x4kit/motion.cpp`, `host/animations.*`, `frontend/src/animation/`; tests
`tests/test_motion.cpp`.

## How the game plays them

```
libraries/character_components.xml   a component (kind of character: character_argon_male_01 ...) has
  <animations><animation name="anim_stand_idle_01" ref="assets/characters/animations/anim_a-a_ar_generic_01"/>
  <sequences><sequence type="idle" behavior="stand"><transitions><transition start="standing" end="standing" animation="anim_stand_idle_01" weight=".."/>
  <emotions><emotion name="smile" ref="assets/characters/animations/emote_smile_ar_ma_01" blendintime="3"/>
                     <emotion name="nod01" ref="...anim_mix_nod_ar_01" mix="1"/>
assets/characters/animations/*.xsm   bones;   *.xpm   face shapes
voice-lNNN/<page>/lipsync/<id>.xpm   the lip sync of each spoken line
```

- **Sequences** are what the game and scripts ask for: `type` (idle, busy, conversation, walking, running, sitdown,
  standup, turnleft90, marshalling_*, 1htool_use ...) and `behavior` (stand, sit, sit_pilot, stand_terminal_forward,
  generic ...). A sequence picks one of its transitions whose start state fits, by `weight`; the transition names an
  animation. 2046 sequences, 5492 transitions in all components.
- **Emotions** lie over what the body does: moods of the face (smile, angry, sad, fear, blink ...: `.xpm`) and gestures
  of the upper body (nod01, shrug01, facepalm01, gesticulate01 ...: `.xsm` with `mix="1"`). Scripts and spoken lines
  start them (`set_actor_emotion`, `<speak emotion="[0.1, 'smile']">`).
- Names the engine asks for itself: `blink01` ("used by Martin to let characters blink", a comment says), `eyesclosed01`,
  `walking01`, `walkingslow01`, `running01`, the turn animations, and the sequences above.
- One file serves many: `anim_a-a_ar_generic_01` is the idle, the conversation and a dozen stand-bys of 11 kinds of
  character. `x4kit-cli motion list` shows each file with its names and the sequences that ask for it; `motion show` who.

What X4.exe 9.00 does with them (**code** unless marked; the sums are in formats/xsm.md, "In the game"):

- **Defaults** of `<animation>` (`3758d0`): `reposition` 1, `retargetanim` 1, `mix` 0, `lookat` 1, `<offset initial>` 0; `carry` 0. Without `ref`, `type` is the name and `name` the file. The second `<animation>` of a name is skipped;
  `<overrideanimations>` replaces one.
- **Bodies of other sizes**: the lengths of the bones are the character's, the angles the file's, unless `retargetanim="false"`.
  The height of the hips stays the file's.
- **Blending** (`15c54d0`, `15c5660`): a sequence fades in over the transition's `blendtime`, or 0.5 s when that is **missing**; an explicit 0
  is a hard cut (`3741f0`, `380ef0`). The weight grows in a straight line; positions and scales are mixed linearly, rotations as a
  normalized mix. It is a hard cut, too, when no sequence plays yet, when `reposition` is off, when the new animation has an
  `<offset initial="1">` that is not zero, and when the one before had an offset without `initial` (`37b7d0`, `37d310`, `12a4c20`). An
  `<emotion>` fades in and out over `blendintime` and `blendouttime`, 0.5 s each when not given.
- **The end**: one that is not looped stays on its last frame, a gesture (`.xsm` emotion) as well: it does not fade out by itself, but goes when
  the next animation of the body has its full weight. So an own gesture ends in the pose it began with. A loop jumps from its
  last frame to its first (`15c5880`): both must be the same, which `loop_clip` does.
- `mix` of an `<animation>` does **not** count when a sequence
  plays it (`37b7d0`), only for tentacles (`380ef0`). An `<emotion>`'s `mix` counts for `.xpm`; an `.xsm` emotion is always mixed.
- **Mixed** means that the bones the file names are overwritten, resting ones too. So a gesture must hold only the bones it moves.
- **Faces**: lip sync (priority 110) lies over emotions (90; the ones the game picks at random 80) and leaves the shapes it does
  not name.
- **Travel over the floor**: with `reposition="false"` it moves the character, so a walk's speed comes from its file, played as much
  faster or slower as the speed wanted differs from that of the race in `libraries/races.xml` (`6c2cf0`, `6be560`; Argon, Split and Terran: 0.8,
  1.15 and 2.6 m/s for a slow walk, a walk, a run): a replaced walk is as fast as meant only when its file travels at that speed. Else it
  stays in the pose, and `<offset>` (in cm) moves the character.
- `carry="0"` with something in the hand: a looped, mixed hand animation is laid over it (`37b7d0`). `lookat` sets a mark on the
  body; what reads it was not followed.

## Replacing one of the game's

X4Kit writes the new file into the mod (`assets/characters/animations/own/<id>.xsm`, a folder of its own so that no
name of the game's can be taken) and patches every `ref` that names the game's file to
`extensions/<mod>/assets/characters/animations/own/<id>`. So **a replacement plays wherever the game uses the file**: for
every kind of character and every name listed. Two animations of one mod cannot replace the same file. Removing it puts
the game's ref back.

What the new file gets beyond the clip:

- the bones the game's file moves that the new one has no counterpart for and that are not part of the body (held
  things, helpers like `Attachment_Helper`, `part_pda`), with their keys stretched to the new length;
- for a mixed animation (a gesture) only the bones the game's file has; else every bone of the skeleton, resting ones at
  their bind pose, as the game's own files do;
- the start place of the game's (for another rig), and, when chosen, as much travel over the floor as the game's (the walk
  goes 1.19 m a second; a walk made on the spot is moved forward evenly; the page says at which speed the feet would
  not slide).

## A name of its own for scripts

A name (a-z, 0-9, _) adds, to the kind of character of the NPC it is made for,

- for a whole-body animation `<animation name=..>` and `<sequence type="<name>" behavior="generic">` with one transition
  standing to standing. A script starts it with
  `<start_actor_sequence actor="$NPC" type="'<name>'" behavior="'generic'" immediate="true"/>`
  (as the game's own scripts start `conversation` / `stand`: `md/*.xml`, `aiscripts/*.xml`);
- for a gesture (upper body: only the bones above the hips that move are written) or a face `<emotion name=.. mix="1"
  blendintime="0.5">`, started with `<set_actor_emotion actor="$NPC" emotion="'<name>'"/>`.

Other kinds of character need a name of their own each (research: the game looks names up in the component).

## Another rig (Mixamo, Blender's own, VRM ...)

`import_clip` (core/src/motion_rig.cpp):

1. **Bones** are matched as for an NPC import (`match_skeleton`, the names of CHARACTERS.md: Mixamo, Unreal, Rigify, VRM,
   3ds Max; `--bone` / the page for the rest). Bones that move in the file without a counterpart are listed; that is the
   only report the page shows.
2. **The same skeleton** (the game's names, every matched bone at the game's rest place within 1 mm and turn within
   0.1 degrees, same parents): the tracks are taken key for key. This is the case for anything exported by X4Kit and
   edited in Blender.
3. **Another rig**: the file's rest pose is turned to face +z (by its thighs or arms). Each frame, every matched bone's
   turn from its rest in the file is put onto the game's rest: for arms, legs, hands and fingers after a turn that aims
   the game's rest bone where the file's points (T-pose against the game's A-pose), with the hand's side from index to
   little finger; trunk, neck, head, shoulders and feet as they stand (every rig puts those joints elsewhere, so their
   direction says nothing). The hips go where the file's go, scaled by the leg length (hips over feet at rest). Each leg is
   then solved (two bones, the knee in the plane it bends in) so that the ball of the foot is where the file's is, scaled:
   what stands still in the file stands still here.
   **Twist helpers** (Split, Teladi: `LUpArmTwist`, `L ForeTwist`, `LThighTwist`, `LCalfTwist`, each with a `...1` below it)
   carry the flesh but are siblings of the limb, so no parent moves them. Measured in the game's own animations: a helper
   points exactly as its limb and takes the limb's turn about its length by thirds (upper arm, thigh, calf: a third, then
   two; forearm: the hand's turn, a third, then two). The import writes them so.
4. Trimming, speed, loop (the last seconds lead over to the beginning: a turn and a shift that grow smoothly; a body that
   travels keeps its travel), travel (as in the file, on the spot, as far as the game's), then keys that lie on the line
   between their neighbours within 0.02 degrees and 0.0001 m are dropped.

Face shapes of the file are mapped to the game's by name, ARKit, Oculus, VRM and VRoid names included (`match_shapes`).

## In the editor

NPCs area, tab "Animations": the game's by what they are for (walking and turning, standing, sitting, sitting down and
getting up, talking, gestures, at work, face, other) with readable names and who has them; own ones on top.

- **An animation of the game**: plays on an NPC that has it (or any other), what it is called, which sequences ask for it,
  who has it; "Export" saves the NPC with it as `.glb`; "Replace with your own" begins an import.
- **Import**: one page, previewed after every change without writing: the file and which of its animations, the NPC, what
  it replaces (only the game's of that kind of character, body or face as fits), a name for scripts and the line a script
  needs, beginning, end, speed, loop, travel; the new one beside the game's, both playing; only the problems.
- **An own animation**: plays it as the mod has it, what it replaces, the script line; edit (with the file read again),
  export, remove.
- "My mod" lists it once with what it replaces and its name; taking it back removes file, patch and notes.

## In the game

Prepared, not installed: `x4kit_animtest`, built with the commands below into the scratch folder
(`...\scratchpad\motions\testmod_built\x4kit_animtest`). Copy that folder to `X4 Foundations\extensions\`, switch it on.

```
x4kit-cli new testmod --id x4kit_animtest
x4kit-cli --project testmod motion import wave.glb --as test_wave --replace anim_a-a_ar_generic_01 --loop 0.3
x4kit-cli --project testmod motion import foreign_walk.glb --as test_walk --replace walking01
x4kit-cli pack testmod testmod_built
```

1. Argon men standing around (idle, conversation, stand-by at a station) wave with the right hand instead of their idle
   (`wave.glb`: made in Blender on the game's skeleton). They do not lie, shrink, T-pose or vanish.
2. Argon men, Argon women and Split men walk as before (`foreign_walk.glb`: the game's walk on a Mixamo-like rig, moved
   back): steps do not slide, they do not walk on the spot or float.
3. The debug log names no missing animation or bone (`x4kit-cli log`).
4. What X4.exe says and the game should show: women with the men's file keep their own bone lengths; a 2 s idle fades into
   the next over the transition's `blendtime`, else 0.5 s; a replaced walk is as fast as its file when that travels at the race's speed.

## Open

- What reads the mark of `lookat`.
- A warning when an own gesture does not end where it began, and when an own walk travels at another speed than its race.
- FBX input: glTF only here; the model import layer is to hand FBX scenes to `import_clip`.
- Motion events (4 old files) are kept, not shown.

## Webcam

Status (2026-12-21, game 8.00): recorder, mapping, files: **offline**, measured on rendered game heads and with a camera
clip in an automated run (below). Lip sync files written: **offline, proven** that they carry what was meant (`voice
--check`: the writer makes 72 172 of the game's 72 175 lip sync files anew with the same movement, within 0.002; the other
three are two dummies and one with a 13th track). **Not tried**: a real camera, a real face, anything in the running game.

The face recorder (NPCs, "Record a face", or on an NPC's page) turns a face into the game's face shapes: from the webcam,
from a video file, or from another program's recording (Live Link Face CSV, glTF with ARKit's or the game's shape names).
The result is either the lip sync of a spoken line of the game, saved into the open mod for its language, or a clip that
the animation pages take over (`startAnimation({clip, like})`, EDITOR.md "Animations").

### Privacy

The face is followed in the page (`capture/track.worker.ts`, MediaPipe Face Landmarker, WebAssembly and model from the
app's own folder). No picture leaves the PC, none is kept (a video file is read where it is, picture by picture), only the
curves are. The page says so. `index.html` allows the page to connect to its own files only. MediaPipe is pinned to
0.10.35: from 1.0.0 on the library reports usage to Google (its README, `odml.pa.googleapis.com` in its code); a newer
version must be looked at for that before it is taken (`scripts/setup_deps.py`).

The camera: the host allows it for X4Kit's own page only, and only within 5 s after the page's button was pressed
(`host/capture.*`, `capture.allow`); nothing is remembered in the profile, and the camera's button does not give the microphone (that is for the recordings of names, `entities/recording.ts`). The page
turns it off when the recording tab is not in front, when the tab closes, and with its button. Messages for no camera, a
camera in use, Windows' privacy switch, and refusal; a list when there are several cameras.

### How the mapping works

A game head has its face shapes as morph targets: sounds of speech (eleven, a bit each: M B P 2, A O 4, I E 8, AU 16, N D
S K 32, IE 64, U 128, F V 256, L 512, W 1024, R 2048) and movements (blink, smile, brows, squint ...; several with left and
right). Their names differ from head to head (`Ter_f_cau.phon_aa`, `arf.arf_phon_AAAAAA`, `arm.phon_aa_ao_ow`);
`capture/shapes.ts` reads them by what they do. Left is the person's own left: the tracker's, ARKit's and the game's
(`arf_emote_lf_blink` shuts the eye on the head's left; measured).

Measured, not judged: every human and Split head of the game (38) was posed with each shape alone at three strengths and
looked at by the same tracker (`scripts/re/capture`). `capture/table.json` (330 KB) holds where 88 tracked points (lips,
chin, cheeks, lids, brows) move for each shape, in the head's own size with place and turning taken out. A recorded
movement is then the mixture of the head's shapes that comes closest (least squares, no shape below 0, a small cost per
shape so that few are used, and one so that alike shapes do not take turns); turning the head is taken out as eight
measured directions. All sounds together stay under one whole mouth (as 99 of 100 moments of the game's own lines).

- Why points and not the tracker's 52 scores: the scores are squashed on game heads (a whole blink scores 0.13 to 0.5) and
  explain the mouth less well (0.88 against 0.96, 0.68 against 0.89 turned).
- Why a sparse mixture: on a game head several sounds are the same shape (cosine 0.98 to 1.00 between A, AU, L, R on the
  blend heads); the eleven span about four directions. Which of two alike sounds is chosen cannot be told and does not
  show; so it is measured by what shows: the mouth.
- Blinks go by how far the lids close against the person's own neutral look, divided by how far that head's blink shuts
  them (from 0.21 to 0.95 of the way, by head): the points alone carried how wide one face's eyes are into another's.
- A spoken line plays on every head that speaks it, so its lip sync is mapped with the average of all heads; a free
  recording with the chosen NPC's own head (or the average, if the head was not measured: the page says so).

How exact, on 1950 pictures of 13 heads with known mixtures (`evaluate.mjs`; "explained": share of the lower face's
movement, 1 is all):

| Mapped with | Front | Turned up to 20 degrees |
| --- | --- | --- |
| the head's own shapes (a free recording for this NPC) | mouth 0.96, blink off by 0.10 | 0.90, 0.12 |
| the other heads' only (a line; a head not measured) | 0.86, 0.10 | 0.82, 0.11 |

Through the whole page with a video of a rendered head (a different head than the NPC's): mouth opening r = 0.97 against
the truth, smile r = 0.98.

Calibration: "Look neutral" (relaxed, mouth closed) or the countdown takes the neutral look; a video file uses its
quietest tenth. Strength per region (mouth, eyes, brows, turning the head) and smoothness (One Euro filter, run forward and
backward over a recording, so nothing comes late; blinks get through quicker) change the whole recording under the edits.

### The page

The NPC at first is the last one chosen, else the first whose face can be seen with the mods that are on, judged by the
models' geometry (`capture.faces`): with the user's Stormtrooper mod the Argon civilians carry its body over the face and
are passed over, as is the pilot whose head model holds a helmet. Closing the tab with an unsaved recording asks, and its
"Save" (and Ctrl+S) saves as the page's button does.

Camera picture mirrored for the person (the NPC moves the side that really moved), the NPC live beside it, countdown with
the line's voice playing (the game's `normal` recording, Ogg Vorbis, plays in the page), record, record again. A line is
found by its words, whose voice it is (the page's title in the game's texts: "Argon NPC Male 6 / Dal Busta / Diplomatic
Mentor") or its number, in any spoken language; or a free recording. Timeline: a curve per shape, click for the time, drag
for a part, Ctrl+click on names for several curves, double click pulls a curve; delete, stronger, weaker, earlier, later,
keep only the chosen part; undo and redo. "Beside the game's own": both side by side and the game's curves grey under
yours. "Start from the game's own" takes the game's lip sync to change it. Saving writes
`subst/voice-lNNN/<page>/lipsync/<id>.xpm` (a file of the game's form: the rest track, eleven sounds, empty ones too,
30 a second, keys that lie on a line dropped); "My mod" lists it once by the spoken words, and taking it back removes the
file and the folders it leaves empty. "Also save blink, brows and smile" adds named tracks for the NPC's head. The game plays
them in a lip sync file, though its own have none, for every shape that is not made for sounds; one that is listens to the
sounds only (`15cc190`; **code**).

Files: export glTF (a small mesh with the game's shapes as `x4kit:<kind>` and ARKit's 52, the animation on them; Blender
5.3 reads it as 66 shape keys with their curves) and CSV as Live Link Face writes it (only when the recording has ARKit
values: camera, video, CSV, ARKit glTF). Import: CSV, glTF/glb (data inside the file), videos the page can play (MP4 with
H.264, WebM). ARKit names become the NPC's shapes through `x4::match_shapes` (`capture.shapes`), the one table of such
names (CHARACTERS.md).

Speed (RTX 5070 Ti PC, tracker on the CPU in a worker): 14 to 16 ms a picture, so a 30 fps camera is followed in full;
a video is read at about 35 pictures a second. Added to the app: 11.2 MB WebAssembly, 3.8 MB model, 0.3 MB loader,
0.38 MB recorder with its table, 1.4 MB licence texts.

Automated runs never use a camera: `X4Kit.exe --automation <port> --fake-camera <clip.y4m>` puts a clip in its place
(Chromium's fake device), and without `--fake-camera` the host refuses the camera to every page. The clip is rendered
from a game head with known shapes (`scripts/re/capture/clip.js`).

### Own voice, new lines (not built; what it would take)

- Files: `voice-lNNN/<page>/<kind>/<id>.ogg`, Ogg Vorbis, 44.1 kHz, mono, about 48 kb/s, in four kinds of the same line:
  `normal` (in the room), `comm` (over the comm), `comm_npc`, `comm_broadcast` (filtered as radio); plus
  `lipsync/<id>.xpm`. 36 000 lines in English (44) and German (49), page = voice, id = the text's id. Each kind for each
  line is a file of its own: a replacement needs all four (the filters would have to be made, e.g. with ffmpeg).
- Replacing a voice: the same paths in the mod's `subst/` (as the lip sync), the lip sync made from the new recording;
  the recorder could record the microphone in the same take (it asks for none today).
- A line is a sound of `libraries/sound_library.xml`, `<page>_<kind>` (a fifth kind there is `normal_npc`); its `<sample start="voice\...">` names the folder,
  where a leading `voice` becomes `voice-lNNN` (`561450`, `128c9c0`, `14ee710`; **code**). A new page needs these entries, or the game writes a line into the
  log and stays silent (`14e9030`).
- A new line: a text on a page with `voice="yes"` (a new id on an existing voice's page, or a page of the mod), its four
  `.ogg` and the lip sync under the mod's own new paths (into `subst_01`: the game asks for the plain path, and files of `ext_01` are only found
  below `extensions/<mod>/`; **code**, `37c760`, `125cc70`), and a script that
  says it: MD `<speak actor="..." page="..." line="..."/>` or `libraries/voicesequences.xml`. The `.ogg` is opened by the same function
  as the lip sync (`14ce190`; **code**).
- Which lip sync file the game takes (**code**, `37c760`, `14ee710`, `125cc70`, `14ce190`): `voice-lNNN/<page>/lipsync/<id>.xpm`, NNN the
  language of the voices. For texts with forms by gender first the name with the suffix `fp`, `fs`, `fr` or `ft` (player, speaker,
  recipient, third), then without; each first with `-lNNN` of the game's language, then without. No other language is tried. The
  lip sync gives the conversation its length.

### Open

- A real camera and a real face: the mapping was measured on rendered game heads; people move differently (wider eyes,
  stronger mouths). The strength sliders are there for that.
- The head cannot turn from a lip sync file: it holds shapes only, and the game starts no motion of the body with it (`37c760`;
  **code**). A nod needs an `.xsm` emotion.
- Non-human heads (Teladi, Paranid, Boron) are not measured: the tracker finds no face in them; they get the human average
  and their own shapes by name.
- The recording of the camera is not kept: a later change of strength works on the curves, a recording made anew needs a
  new take.
