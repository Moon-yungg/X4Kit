#!/bin/bash
# Runs scripts/build_linux.sh from Windows, in WSL as root, inside an Ubuntu 22.04 of its own (/srv/jammy): the program then
# starts wherever glibc is 2.35 or newer. The first run sets that Ubuntu up; the sources are copied to Linux' own disk, which
# is many times faster than Windows' from there.
#   wsl -d Ubuntu-24.04 -u root -- bash scripts/linux_in_wsl.sh <where the AppImage goes> [arguments of build_linux.sh]
set -euo pipefail
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin DEBIAN_FRONTEND=noninteractive
repo="$(cd "$(dirname "$0")/.." && pwd)"
to="$(cd "$1" && pwd)"
shift
root=/srv/jammy node=v24.24.0
node_hash=e18f625c59096773a08eabc889e41a9b44a265478ca3ad36441b66f8216dde17

if [ ! -e $root/.x4kit-ready ]; then
  echo "setting up an Ubuntu 22.04 in $root"
  apt-get update -qq
  apt-get install -y -qq debootstrap rsync curl xz-utils gpg >/dev/null
  [ -x $root/bin/bash ] || debootstrap --variant=minbase jammy $root http://archive.ubuntu.com/ubuntu >/dev/null
  printf 'deb http://archive.ubuntu.com/ubuntu jammy main universe\ndeb http://archive.ubuntu.com/ubuntu jammy-updates main universe\ndeb http://security.ubuntu.com/ubuntu jammy-security main universe\n' > $root/etc/apt/sources.list
  # GCC 15 for this Ubuntu: the "Toolchain test builds" of Ubuntu's own GCC maintainers
  mkdir -p $root/usr/share/keyrings
  curl -fsSL "https://keyserver.ubuntu.com/pks/lookup?op=get&search=0x60C317803A41BA51845E371A1E9377A2BA9EF27F" | gpg --dearmor --yes -o $root/usr/share/keyrings/toolchain.gpg
  echo 'deb [signed-by=/usr/share/keyrings/toolchain.gpg] http://ppa.launchpadcontent.net/ubuntu-toolchain-r/test/ubuntu jammy main' > $root/etc/apt/sources.list.d/toolchain.list
fi
cp /etc/resolv.conf $root/etc/resolv.conf
mountpoint -q $root/proc || mount -t proc proc $root/proc
mountpoint -q $root/dev || mount --bind /dev $root/dev
if [ ! -e $root/.x4kit-ready ]; then
  chroot $root /bin/bash -c "export DEBIAN_FRONTEND=noninteractive; apt-get update -qq && apt-get install -y -qq ca-certificates g++-15 ninja-build python3 python3-pip git curl squashfs-tools >/dev/null && pip3 install -q cmake==3.31.6"
  file=node-$node-linux-x64.tar.xz
  curl -fsSL -o /tmp/$file https://nodejs.org/dist/$node/$file
  echo "$node_hash  /tmp/$file" | sha256sum -c --quiet
  tar -xJf /tmp/$file -C $root/usr/local --strip-components=1
  rm /tmp/$file
  touch $root/.x4kit-ready
fi

work=$root/root/x4kit
mkdir -p $work
rsync -a --delete --exclude /build --exclude /scratch --exclude node_modules --exclude .git --exclude /.claude "$repo"/ $work/
chroot $root /usr/bin/env CC=gcc-15 CXX=g++-15 HOME=/root bash /root/x4kit/scripts/build_linux.sh "$@"
cp $work/build/linux/X4Kit-x86_64.AppImage "$to"/
