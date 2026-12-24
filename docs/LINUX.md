# X4Kit on Linux

## Status

Tried 23 Dec 2026 in WSL2 (Ubuntu 24.04, no real desktop, on an invisible X screen) against the game's Windows files: unit
tests, fuzzing, `verify --roundtrip` with every DLC, the editor (search, a ship in 3D with and without a graphics card,
save, close, file icons, camera rule), MCP alone and through the window, the self-update from a local feed, starting the game
through an imitated Steam. **Not tried:** a real Linux desktop (Wayland, KDE, GNOME, Steam Deck), a real webcam, the real game.

## What a user gets

One file, `X4Kit.Linux.AppImage`: allow it to run as a program and start it. 64-bit x86, glibc 2.35 or newer (Ubuntu 22.04,
Debian 12, Fedora 36, SteamOS 3.5 ...), FUSE as every AppImage (`--appimage-extract-and-run` works without). The command line
and the MCP server are the same file: `X4Kit.Linux.AppImage cli <arguments>`, `X4Kit.Linux.AppImage mcp`.

- Settings and data: `$XDG_CONFIG_HOME/x4kit`, usually `~/.config/x4kit`.
- The game: Steam (usual folders, Flatpak, Snap, every library), GOG, Heroic; else chosen in the start page.
- The game's own folder (saves, extensions, log): `~/.config/EgoSoft/X4`, or Proton's `Documents/Egosoft/X4`.
- "Test in the game": Linux' `X4` by itself or through Steam; Windows' `X4.exe` through Steam only, which has Proton.

## 3D

Chromium's own way to the graphics card fails on some desktops: "Error creating WebGL context" was reported from Bazzite 45 (24 Dec 2026, cause
not known). `linux/graphics.cjs` looks after the start whether the page gets WebGL 2. If not, X4Kit starts itself again, first with X11 (XWayland), then
drawn by the processor, and keeps what worked in `graphics.json` of its data folder until Electron's version changes. By hand:
`X4Kit.Linux.AppImage --graphics default|x11|software`. Started in a terminal it prints what Chromium says about the card. To try it: `X4KIT_TEST_NO_3D=default,x11`
makes those ways count as failed (done in WSL; whether it helps on the reporter's computer is open).

## How it is made

| Part | Windows | Linux |
| --- | --- | --- |
| window | `host/main.cpp`, `host_window.cpp` (Win32, WebView2) | `linux/main.cjs` (Electron, version pinned in `linux/package.json`) |
| requests | same process | `x4kit-host` (`host/linux/host_main.cpp`), a child of the window: JSON lines in, length-prefixed frames out (`linux/frames.cjs`) |
| page | WebView2's host mapping | the same addresses, served by `main.cjs`; the network is off for the page |
| link for `x4kit-cli mcp` | named pipe | socket in `$XDG_RUNTIME_DIR`, for the user only (`host/linux/editor_socket.cpp`) |
| file icons | shell | desktop's icon theme (`linux/icons.cjs`) |
| updates | `host/updater.cpp` | `linux/updates.cjs`; Nexus: `updates_none.cjs` |

`frontend/`, `host/backend` and `core/` are the same on both. File names: the game's files are found whatever their case, as on
Windows (`x4::in_folder`); use it for every path that comes from a mod or the game.

## Building

`scripts/build_linux.sh` builds, tests and packs `build/linux/X4Kit-x86_64.AppImage`. It needs GCC 15 or Clang 19 or newer: the
code relies on C++23's longer life of temporaries in range-based `for` (P2718), which older compilers leave out without a word;
CMake refuses them. From Windows: `wsl -d Ubuntu-24.04 -u root -- bash scripts/linux_in_wsl.sh <folder>`, in an Ubuntu 22.04 of
its own that the first run sets up. `node --test` in `linux/` runs the window's own tests.

The editor in the background, without a screen: `xvfb-run -a node scripts/ui/drive.mjs --exe <AppImage> <steps.json>`.
