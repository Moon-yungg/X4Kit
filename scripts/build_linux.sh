#!/bin/bash
# Builds, tests and packs X4Kit for Linux: build/linux/X4Kit-x86_64.AppImage (docs/LINUX.md).
#   scripts/build_linux.sh [--number N] [--no-updates] [--no-pack]
#     --number N      the release's running number (scripts/deploy.py); without it a build of one's own, which never updates itself
#     --no-updates    a package that does not look for updates at all (Nexus Mods)
# Needs GCC 15 or Clang 19 (CC, CXX), CMake 3.26, Ninja, Python 3, Node 22.12 or newer, git; to pack mksquashfs.
# Build it on the oldest system it is to run on: its glibc is the oldest one the program starts with.
set -euo pipefail
cd "$(dirname "$0")/.."
number=0 updates=true pack=true
while [ $# -gt 0 ]; do
  case "$1" in
    --number) number=$2; shift ;;
    --no-updates) updates=false ;;
    --no-pack) pack=false ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
  shift
done
[[ $number =~ ^[0-9]+$ ]] || { echo "bad number" >&2; exit 2; }

[ -d third_party/pugixml ] || python3 scripts/setup_deps.py
if ! cmp -s linux/package-lock.json linux/node_modules/.x4kit-lock; then
  (cd linux && npm ci --no-audit --no-fund && node node_modules/electron/install.js && cp package-lock.json node_modules/.x4kit-lock)
fi
out=build/linux bin=build/linux/bin
cmake -S . -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build $out
ctest --test-dir $out --output-on-failure -j 8
(cd linux && node --test)
$pack || exit 0

# --- the AppImage: AppRun, Electron, bin/ (the programs and web/), the window's own files
version=$(sed -nE 's/^project\(X4Kit VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
dir=$out/X4Kit.AppDir
rm -rf "$dir"
mkdir -p "$dir"
cp -r linux/node_modules/electron/dist/. "$dir"/
rm -rf "$dir"/resources/default_app.asar "$dir"/chrome-sandbox  # (an AppImage cannot hold the setuid helper; the kernel's own way is used)
for pak in "$dir"/locales/*.pak; do  # (Chromium answers with the system's language only where it has the file)
  case "$(basename "$pak" .pak)" in en-US|de|fr|it|es|es-419|pt-BR|pt-PT|pl|cs|ru|uk|bg|tr|zh-CN|zh-TW|ja|ko) ;; *) rm "$pak" ;; esac
done
mv "$dir"/electron "$dir"/x4kit
mkdir -p "$dir"/bin "$dir"/resources/app
cp $bin/x4kit-host $bin/x4kit-cli "$dir"/bin/
strip "$dir"/bin/x4kit-host "$dir"/bin/x4kit-cli
cp -r $bin/web "$dir"/bin/
cp linux/{main,preload,frames,icons,graphics,again,updates}.cjs linux/package.json linux/icon.png "$dir"/resources/app/
$updates || cp linux/updates_none.cjs "$dir"/resources/app/updates.cjs
printf '{"version":"%s","build":%s,"updates":%s}\n' "$version" "$number" "$updates" > "$dir"/resources/app/version.json
# (what a package without updates must not hold, as in scripts/deploy.py; Electron's own files are not X4Kit's)
if ! $updates && grep -rlaiE 'latest\.json|x4kit-replaced|x4kit-update|x4kit_update_feed|x4kit-releases' "$dir"/bin "$dir"/resources; then
  echo "this package still holds the updater" >&2; exit 1
fi
cp linux/AppRun "$dir"/AppRun
cp linux/x4kit.desktop "$dir"/x4kit.desktop
cp linux/icon.png "$dir"/x4kit.png
ln -s x4kit.png "$dir"/.DirIcon
cp LICENSE LICENSE-MODS.md CHANGELOG.md "$dir"/
chmod 755 "$dir"/AppRun "$dir"/bin/x4kit-*
for needed in x4kit bin/web/index.html bin/web/licenses.json bin/web/locales/de.json LICENSES.chromium.html; do
  [ -e "$dir/$needed" ] || { echo "the build has no $needed" >&2; exit 1; }
done

# the small program at the head of every AppImage, pinned; the rest of the file is the folder above as a squashfs
runtime=$out/runtime-20251108
hash=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
[ -f $runtime ] || curl -fsSL -o $runtime https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
echo "$hash  $runtime" | sha256sum -c --quiet
rm -f $out/X4Kit.squashfs
mksquashfs "$dir" $out/X4Kit.squashfs -root-owned -noappend -comp zstd -Xcompression-level 19 -b 1M -quiet -no-progress
cat $runtime $out/X4Kit.squashfs > $out/X4Kit-x86_64.AppImage
rm -f $out/X4Kit.squashfs
chmod 755 $out/X4Kit-x86_64.AppImage
ls -la $out/X4Kit-x86_64.AppImage
