#!/usr/bin/env bash
# Cross-compiles knockthru for the Steam Frame (Linux ARM64) with Zig.
# glibc stays dynamic for the SteamVR loader. Zig links libc++ statically.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-$root/build-arm64}"
version="${KNOCKTHRU_VERSION:-$(sed -n 's/^project(KnockThru VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")}"
# KNOCKTHRU_TEST_HOOK=1 builds in the test hook from src/app.cpp. Releases never set it.
test_hook="${KNOCKTHRU_TEST_HOOK:-}"
mkdir -p "$build/bin"
export ZIG_GLOBAL_CACHE_DIR="$build/zig-global-cache"
export ZIG_LOCAL_CACHE_DIR="$build/zig-local-cache"

sources=(
    src/main.cpp
    src/app.cpp
    src/dashboard_panel.cpp
    src/steamvr.cpp
    src/poses.cpp
    src/diagnostics.cpp
    src/install.cpp
    src/knock_detector.cpp
    src/knock_actions.cpp
    src/room_view.cpp
    src/perf_overlay.cpp
    src/style.cpp
    src/sound.cpp
    src/config.cpp
    src/calibrator.cpp
    src/update.cpp
    src/report.cpp
    src/http.cpp
    src/report_server.cpp
    src/debug_model.cpp
    src/usage.cpp
    third_party/qrcodegen/qrcodegen.cpp
    src/canvas.cpp
    src/debug_view.cpp
    src/draw_list.cpp
    src/panel.cpp
    src/panel_main.cpp
    src/panel_calibration.cpp
    src/panel_cards.cpp
    src/panel_debug.cpp
    src/panel_tour.cpp
    src/overlay_texture.cpp
    third_party/openvr/src/openvr_api_public.cpp
    third_party/openvr/src/jsoncpp.cpp
    third_party/openvr/src/vrcore/dirtools_public.cpp
    third_party/openvr/src/vrcore/envvartools_public.cpp
    third_party/openvr/src/vrcore/pathtools_public.cpp
    third_party/openvr/src/vrcore/sharedlibtools_public.cpp
    third_party/openvr/src/vrcore/hmderrors_public.cpp
    third_party/openvr/src/vrcore/vrpathregistry_public.cpp
    third_party/openvr/src/vrcore/strtools_public.cpp
)
includes=(src third_party/json third_party/stb third_party/qrcodegen third_party/vulkan/include third_party/openvr/headers third_party/openvr/src third_party/openvr/src/vrcore)

cd "$root"
zig c++ -target aarch64-linux-gnu.2.31 -std=c++20 -O2 -s -fvisibility=hidden -Wno-deprecated-declarations \
    -DLINUX -DPOSIX -DLINUXARM64 -DVR_API_PUBLIC -DVRCORE_NO_PLATFORM -DOPENVR_BUILD_STATIC \
    -DKNOCKTHRU_VERSION="\"$version\"" \
    ${test_hook:+-DKNOCKTHRU_TEST_HOOK} \
    "${includes[@]/#/-I}" "${sources[@]}" -ldl -lpthread -o "$build/bin/knockthru"

cp "$build/bin/knockthru" "$build/bin/knockthru-ctl"
cp -r assets/. "$build/bin/"
echo "ARM64 build ready: $build/bin/knockthru"
