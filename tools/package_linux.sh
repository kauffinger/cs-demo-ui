#!/bin/bash
# The Linux download, from what tools/build.sh made: out/linux/cs-demo-ui-linux-x64.tar.gz and its SHA-256.
set -euo pipefail
cd "$(dirname "$0")/.."

out=out/linux
folder=$out/package/cs-demo-ui
rm -rf "$out/package"
mkdir -p "$folder"
cp -p $out/dist/{cs-demo-ui,hud-launcher,hud-history,libserver.so,libcsdm_vulkan_layer.so} "$folder/"
cp LICENSE THIRD-PARTY-NOTICES.md "$folder/"
cp plugin/LICENSE "$folder/LICENSE-plugin"
cat >"$folder/README.txt" <<'TEXT'
cs-demo-ui for Linux: the panel in CS2's native client, for demos.

Start Steam, close CS2, then run ./cs-demo-ui and drop a demo on it.
The window needs SDL3 (e.g. "pacman -S sdl3"). Without it: ./hud-launcher match.dem

CS2 runs with -insecure and your Steam launch options. To play, close it and start it from Steam.
Guide: https://github.com/kauffinger/cs-demo-ui/blob/main/launcher/linux/README.md

The notices name the Windows files: libserver.so is server.dll's counterpart.
TEXT
tar -C "$out/package" -czf $out/cs-demo-ui-linux-x64.tar.gz --owner=0 --group=0 cs-demo-ui
(cd $out && sha256sum cs-demo-ui-linux-x64.tar.gz >cs-demo-ui-linux-x64.tar.gz.sha256)
echo "$out/cs-demo-ui-linux-x64.tar.gz"
