#!/bin/bash
# The Linux counterpart of build.ps1: the plugin, the Vulkan layer, the history reader, the launcher and the unit tests.
#   tools/build.sh [--clean] [--no-tests] [--version x.y.z]
# C++ is built in the Steam Runtime "sniper" SDK CS2 runs in (podman or docker), the reader with the host's Go.
# Output: out/linux/dist/, which holds everything needed to play a demo.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ "${1:-}" != --in-container ]; then
    engine=$(command -v podman || command -v docker) || { echo "podman or docker is needed" >&2; exit 1; }
    clean= tests=1 version=dev
    while [ $# -gt 0 ]; do
        case $1 in
            --clean) clean=1 ;;
            --no-tests) tests= ;;
            --version) version=$2; shift ;;
            *) echo "unknown option $1" >&2; exit 1 ;;
        esac
        shift
    done
    [[ $version =~ ^(dev|[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?)$ ]] || { echo "bad version $version" >&2; exit 1; }
    for folder in plugin/cs2-server-plugin/deps/s2sdk/public tests/deps/doctest/doctest; do
        [ -d "$folder" ] || git submodule update --init
    done
    [ -z "$clean" ] || rm -rf out/linux out/obj/history
    tools/history/build.sh
    "$engine" build -q -t cs-demo-ui-sniper -f tools/linux/Containerfile tools/linux >/dev/null
    exec "$engine" run --rm -v "$PWD:/src:z" -w /src cs-demo-ui-sniper tools/build.sh --in-container "$version" "$tests"
fi

version=$2 tests=$3
out=out/linux
dist=$out/dist
mkdir -p $dist $out/obj/launcher

echo "===== plugin and Vulkan layer"
make -s -C plugin/cs2-server-plugin -f hud.mk -j"$(nproc)" OUT=../../out/linux
cp $out/libserver.so $out/libcsdm_vulkan_layer.so $out/hud-history $dist/

echo "===== launcher"
hash() { sha256sum "$1" | cut -d' ' -f1; }
cat >$out/obj/launcher/linux_hashes.generated.h <<HASHES
#pragma once
#define HUD_VERSION "$version"
#define HUD_PLUGIN_SHA256 "$(hash $dist/libserver.so)"
#define HUD_LAYER_SHA256 "$(hash $dist/libcsdm_vulkan_layer.so)"
#define HUD_HISTORY_SHA256 "$(hash $dist/hud-history)"
HASHES
P=plugin/cs2-server-plugin
flags=(-std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Wno-unknown-pragmas -Wno-missing-field-initializers
    -DHUD_MINIMAL=1 -I$out/obj/launcher -Ilauncher/linux -Ilauncher/core -Ishared -I$P
    -static-libstdc++ -static-libgcc -pthread)
# The summary runs the plugin's own rules over the history file, as launcher.vcxproj does.
g++-14 "${flags[@]}" -o $dist/hud-launcher \
    launcher/linux/{main,game,sha256}.cpp \
    launcher/core/{command_line,config,demo_kind,events,history_cache,journal,player,status,summary,vdf}.cpp \
    shared/{gameinfo_session,text,posix_files}.cpp \
    $P/hud_{shot_index,kills,panel_model,history_file,history_store,recovery,game_shot,shots,weapon,speed_history}.cpp \
    -lstdc++fs

echo "===== window"
imgui=$P/deps/imgui
cat >$out/obj/launcher/window_hash.generated.h <<HASHES
#pragma once
#define HUD_VERSION "$version"
#define HUD_LAUNCHER_SHA256 "$(hash $dist/hud-launcher)"
HASHES
g++-14 "${flags[@]}" -DIMGUI_USE_WCHAR32 -I$imgui -I$imgui/backends -Ilauncher/window -Wa,-I"fonts/saira-semi-condensed" \
    -o $dist/cs-demo-ui \
    launcher/linux/{window,game,sha256}.cpp launcher/window/window_ui.cpp \
    launcher/core/{command_line,config,demo_kind,events,recent,vdf,window_model}.cpp \
    shared/{text,posix_files}.cpp \
    $imgui/{imgui,imgui_draw,imgui_tables,imgui_widgets}.cpp $imgui/backends/imgui_impl_{sdl3,sdlrenderer3}.cpp \
    $(pkg-config --cflags --libs sdl3)

if [ -n "$tests" ]; then
    echo "===== unit tests"
    mkdir -p $out/obj/tests
    objects=()
    pids=()
    # tests.vcxproj's list; the Windows launcher's own sources and tests stay out.
    for source in $(grep -o 'ClCompile Include="[^"]*"' tests/tests.vcxproj | cut -d'"' -f2 | tr '\\' '/' |
        sed 's|^\.\./||; t; s|^|tests/|'); do
        case $source in
            launcher/src/* | tests/test_session.cpp | tests/test_csgo_session.cpp) continue ;;
            shared/win_files.cpp) source=shared/posix_files.cpp ;;
        esac
        object=$out/obj/tests/$(basename "$source" .cpp).o
        objects+=("$object")
        g++-14 -std=c++17 -O1 -ffp-contract=off -DHUD_MINIMAL=1 -Itests/deps/doctest -I$P -I$P/deps/json/include \
            -Ishared -Ilauncher/core -c "$source" -o "$object" &
        pids+=($!)
    done
    for pid in "${pids[@]}"; do wait "$pid"; done
    g++-14 -pthread -static-libstdc++ -o $out/hud_tests "${objects[@]}"
    $out/hud_tests --minimal
    rm -f hud_test_*.hudhist
fi
if [ -n "$tests" ]; then
    echo "===== launcher tests"
    gcc -O2 -Wall -Wextra -Werror -o $out/stand_in tests/linux/stand_in.c
    # As nobody: the launcher refuses to run as root, which the container is.
    setpriv --reuid=65534 --regid=65534 --clear-groups python3 -I -B tests/linux/test_launcher.py $dist $out/stand_in
fi
echo "===== built $dist"
