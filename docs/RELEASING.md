# Releases and updates

How a release is made and how X4Kit updates itself. After CDKit's (its docs/RELEASING.md), smaller: one zip for Windows, one
AppImage for Linux (docs/LINUX.md).

## Making a release

1. Raise `project(X4Kit VERSION X.Y.Z)` in `CMakeLists.txt`.
2. Play random sequences on the game's data: `x4kit-soak --seconds 60 --seed N` with a few seeds side by side (target `x4kit-soak`, not in ctest; `--kind ship` for one kind). It changes,
   copies, saves again, resets and removes in a temporary mod and checks that a change arrives, reaches nothing else and leaves nothing behind. It must end in "all good".
3. Let it meet strangers: `x4kit-strangers --seed N` (target `x4kit-strangers`, a few seconds, not in ctest). It takes some of each kind from the game, gives them names, folders and
   shared files that say nothing, as a mod may, and checks that X4Kit still lists them, with the same values, sizes and slots. It must end in "all good". With `--keep` it leaves
   the folder, and `x4kit-soak --with <folder>` plays with these things.
   Real mods are the better strangers: `x4kit-foreign <mod folder> [<mods it needs>...]` (target `x4kit-foreign`, some seconds, writes nothing) says what of a mod X4Kit does not list,
   open or allow ("!"), and apart from it what the mod itself names and nobody has. A finding is no proof: look in the game's data and code before X4Kit is changed for a mod.
   The folder must have the name the mod has in the game, its index names it.
4. Write what is new for modders in `CHANGELOG.md` under `## [X.Y.Z]`: it becomes the release's text and what X4Kit shows.
5. Commit and push to `main`: only a clean `origin/main` is released.
6. `python scripts/deploy.py --dry-run`, look at `build/deploy/vX.Y.Z/`, then without `--dry-run`.

The script checks the UI, builds into its own folder (`build/deploy/build`), runs the tests and `verify --roundtrip` against
the installed game, packs `X4Kit.exe`, `x4kit-cli.exe`, `web/` and the changelog into `X4Kit.Windows.zip`, refuses a package with a
path of the computer's user in it, and publishes in `Moon-yungg/X4Kit-Releases`. The release is a draft until every
file is up with the SHA-256 it has here; then it is published. A broken upload is continued by running it again: what the
same commit built is not built anew.

Meanwhile `scripts/linux_in_wsl.sh` builds and tests `X4Kit.Linux.AppImage` in WSL. GitHub makes dots of spaces and brackets in
file names, so the page's "X4Kit X.Y.Z (Windows)" and "(Linux)" are labels.

The release's number (`X4KIT_BUILD_NUMBER`) is one more than the newest release's; editor and feed must carry the same one.
A build of one's own has 0: it can look, but never offers an update to itself.

## Nexus Mods

`--nexus` builds in the release's folder, so only the updater's file is compiled anew; the finished packages are then searched for what
only the updater has (`UPDATER` in `deploy.py`, the same in `build_linux.sh`), and one hit ends the script.

Nexus takes no program that updates itself ("auto update" does not count as crucial, File Submission Guidelines, read 23 Dec
2026). `python scripts/deploy.py --nexus` builds without it (`-DX4KIT_UPDATES=OFF`: `host/updater_none.cpp` in place of
`updater.cpp`, no WinHTTP, no update section in the settings), checks that nothing of it is left, and writes
`build/deploy/nexus/X4Kit X.Y.Z (Windows).zip` and `(Linux).zip` (it empties that folder first). The page has to carry the tag "AI-Generated Content".

`python scripts/nexus_upload.py --key-file <file> --mod 2699` says what is on the page; with `--send` it uploads both packages as the
new main files, archives the ones before and adds the version's section of the changelog. The key is the page owner's personal one,
in a file outside the repository; no program prints it.

## How X4Kit updates

`host/updater.*` (WinHTTP, a worker thread), `host/update_feed.*` (what is accepted), `host/update_install.*` (the files);
page: `frontend/src/shell/updates.tsx`.

- Looks on its own unless switched off (setting `updates`, in the settings), every six hours at most, at the
  start. It sends the program's name and nothing else. A failed look of its own stays silent.
- The feed is `releases/latest/download/latest.json`. Accepted are only addresses of X4Kit's own releases, a size below
  1 GB and a SHA-256; the zip must match both.
- Windows' `tar.exe` unpacks it into `%TEMP%\X4Kit-update\<process>`. "Restart and install" asks about unsaved work, closes
  the window, moves each replaced file to `.x4kit-replaced-N` beside the exe (a running file can be renamed, not
  overwritten), puts the new ones in and starts X4Kit again with the same arguments. On a failure everything goes back and
  the next start says why. An install cut short (power gone) is
  undone at the next start. The replaced files go at the next start; those an AI program's `x4kit-cli mcp` still runs from, later.
- It refuses while another window of the same X4Kit is open, and in a folder it may not write to.

AI programs cannot reach any of it (`update.*` is not in `host/mcp_methods.cpp`).

Test without the network: `X4KIT_UPDATE_FEED=file:///C:/.../latest.json` with a `url` of `file:///...`; a build with number 0
then counts as number 1. Tried that way on a copy of the editor (23 Dec 2026): question, notice, wrong checksum refused,
download, restart, old files gone. The way through GitHub itself is untried until there is a second release.

On Linux `linux/updates.cjs` does the same with the feed's `"linux"` part: the AppImage is loaded beside the running one, checked,
put in its place once the window has closed, and started. `X4KIT_UPDATE_FEED=http://127.0.0.1:<port>/latest.json` tries it
locally; done 23 Dec 2026. A release without a `"linux"` part is no update for Linux.
