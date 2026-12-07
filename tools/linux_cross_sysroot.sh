#!/bin/sh
# Makes a Linux sysroot for cross-compiling the engine from macOS with clang and lld (docs/after-finishing/windows-linux-port.md,
# the Linux build): the headers and libraries of Debian 12 (bookworm) that a C++20 program needs, from pinned packages whose
# SHA-256 is checked before anything is unpacked. Only headers and libraries are taken; nothing is run.
#
#   tools/linux_cross_sysroot.sh <sysroot folder>      (default: engine/build-linux-sysroot)
#
# It then builds with engine/cmake/linux-clang-x86_64.cmake:
#   cmake -S engine -B engine/build-linux -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/engine/cmake/linux-clang-x86_64.cmake \
#         -DZD_LINUX_SYSROOT=<sysroot folder>
# Needs curl, ar, tar, shasum and xz (macOS has them but xz: `brew install xz`; tar reads .xz through it). Ours, not the original's.
# The pinned versions were current in bookworm's archive on 2026-12-07; if a file has left the archive, take its successor's name
# and SHA-256 from https://deb.debian.org/debian/dists/bookworm/main/binary-amd64/Packages.xz.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
sysroot=${1:-$root/engine/build-linux-sysroot}
mkdir -p "$sysroot"
sysroot=$(cd "$sysroot" && pwd)  # (an absolute path: the unpacking below changes folder)
mirror=https://deb.debian.org/debian

# <path under the mirror> <SHA-256>
packages="
pool/main/g/glibc/libc6_2.36-9+deb12u14_amd64.deb ba4f88f73dbc3ae9055f3c20f4523bfdbaf1ad13ff95e258924f77d20b4fbedf
pool/main/g/glibc/libc6-dev_2.36-9+deb12u14_amd64.deb 0218fc2befcd784c1b0c6292c0a137ce89fad054efaa579ad083bee0f2c01aae
pool/main/l/linux/linux-libc-dev_6.1.176-1_amd64.deb 8bb258735b9dffbb111da778ebdd024750878e435ffd9dfcadcb6762ede6b4cf
pool/main/g/gcc-12/libgcc-12-dev_12.2.0-14+deb12u1_amd64.deb d720259380a84f2ffc6fe516eff5cbe9c8a005138e8d6a5748747ba4b3404a82
pool/main/g/gcc-12/libstdc++-12-dev_12.2.0-14+deb12u1_amd64.deb d28def6c23630432b57cb38a4c2fd67a79d4e0484027386ca6e8d6005c3d7a73
pool/main/g/gcc-12/libgcc-s1_12.2.0-14+deb12u1_amd64.deb 3016e62cb4b7cd8038822870601f5ed131befe942774d0f745622cc77d8a88f7
pool/main/g/gcc-12/libstdc++6_12.2.0-14+deb12u1_amd64.deb 5cd3171216d4ab0fc911cfe9c35509bf2dd8f47761c43b7f6a4296701551a24d
pool/main/libx/libxcrypt/libcrypt1_4.4.33-2_amd64.deb f5f60a5cdfd4e4eaa9438ade5078a57741a7a78d659fcb0c701204f523e8bd29
pool/main/libx/libxcrypt/libcrypt-dev_4.4.33-2_amd64.deb 81ccd29130f75a9e3adabc80e61921abff42f76761e1f792fa2d1bb69af7f52f
"

if [ -e "$sysroot/.complete" ]; then
    echo "sysroot already made: $sysroot"
    exit 0
fi

download=$sysroot/download
mkdir -p "$download"

echo "$packages" | while read -r path hash; do
    [ -n "$path" ] || continue
    file=$download/$(basename "$path")
    if [ ! -f "$file" ]; then
        echo "downloading $(basename "$path")"
        curl -sS -L -o "$file" "$mirror/$path"
    fi
    actual=$(shasum -a 256 "$file" | cut -d' ' -f1)
    if [ "$actual" != "$hash" ]; then
        echo "SHA-256 mismatch for $file: got $actual, wanted $hash" >&2
        rm -f "$file"
        exit 1
    fi

    # a .deb is an ar archive whose data.tar.* holds the files
    unpack=$download/unpack-$(basename "$file" .deb)
    rm -rf "$unpack"
    mkdir -p "$unpack"
    (cd "$unpack" && ar x "$file" && tar -xf data.tar.* -C "$sysroot")
    rm -rf "$unpack"
done

# The packages' symbolic links name absolute paths (/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2), which on this machine lead out of the
# sysroot: each is made relative, so the linker finds what it points to inside the folder
python3 - "$sysroot" <<'PYTHON'
import os, sys
root = os.path.realpath(sys.argv[1])
for folder, folders, files in os.walk(root):
    for name in folders + files:
        path = os.path.join(folder, name)
        if os.path.islink(path):
            target = os.readlink(path)
            if os.path.isabs(target):
                os.remove(path)
                os.symlink(os.path.relpath(root + target, folder), path)
PYTHON

touch "$sysroot/.complete"
echo "sysroot made: $sysroot"
