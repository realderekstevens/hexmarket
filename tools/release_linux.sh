#!/bin/bash
# Builds a portable Linux release tarball of the committed HEAD inside an
# Ubuntu 22.04 container (glibc 2.35), so it runs on most current distros.
#   tools/release_linux.sh v0.7.0   ->  dist/hexmarket-v0.7.0-linux-x86_64.tar.gz
set -euo pipefail
VERSION=${1:?usage: tools/release_linux.sh <version>}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=hexmarket-$VERSION-linux-x86_64
WORK=$ROOT/build/release
rm -rf "$WORK" && mkdir -p "$WORK/src" "$ROOT/dist"
git -C "$ROOT" archive HEAD | tar -x -C "$WORK/src"

podman run --rm -v "$WORK:/work:Z" docker.io/library/ubuntu:22.04 bash -euc '
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends build-essential git ca-certificates python3-pip \
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev \
    libwayland-dev libxkbcommon-dev >/dev/null
  pip3 install -q "cmake>=3.24,<4"
  cmake -S /work/src -B /work/out -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build /work/out -j"$(nproc)" --target hexmarket
  strip /work/out/hexmarket
'

STAGE=$WORK/$NAME
mkdir -p "$STAGE"
cp "$WORK/out/hexmarket" "$STAGE/"
cp -r "$WORK/src/assets" "$STAGE/"
cp "$WORK/src/README.md" "$STAGE/"
mkdir -p "$STAGE/licenses"
cp "$WORK/src/assets/fonts/OFL.txt" "$STAGE/licenses/NotoSans-OFL.txt"
cp "$WORK/out/_deps/raylib-src/LICENSE" "$STAGE/licenses/raylib-LICENSE"
for f in "$WORK"/src/vendor/*; do
  for l in "$f"/LICENSE* "$f"/license*; do [ -f "$l" ] && cp "$l" "$STAGE/licenses/$(basename "$f")-$(basename "$l")"; done
done
cat > "$STAGE/PLAY.txt" <<EOF
Hexmarket $VERSION for Linux (x86_64)

Run:   ./hexmarket
Keep the assets folder next to the binary.

Needs an OpenGL 3.3 graphics driver and X11 or XWayland (any modern desktop).
Built against glibc 2.35: Ubuntu 22.04+, Debian 12+, Fedora 36+, Arch, and
others of the same age or newer.

Saves and settings go in ~/.local/share/hexmarket/.
EOF
tar -C "$WORK" -czf "$ROOT/dist/$NAME.tar.gz" "$NAME"
(cd "$ROOT/dist" && sha256sum "$NAME.tar.gz" > "$NAME.tar.gz.sha256")
ls -la "$ROOT/dist"
