#!/usr/bin/env bash
# Cross-compiles knockthru for the Steam Frame (Linux ARM64) with Zig.
# glibc stays dynamic for the SteamVR loader. Zig links libc++ statically.
# -pie lets Linux load the program at a random address, which makes a memory bug harder to exploit.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-$root/build-arm64}"
version="${KNOCKTHRU_VERSION:-$(sed -n 's/^project(KnockThru VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")}"
# KNOCKTHRU_TEST_HOOK=1 builds in the test hook from src/app.cpp. Releases never set it.
test_hook="${KNOCKTHRU_TEST_HOOK:-}"
mkdir -p "$build/bin"
export ZIG_GLOBAL_CACHE_DIR="$build/zig-global-cache"
export ZIG_LOCAL_CACHE_DIR="$build/zig-local-cache"

# The source lists come from CMakeLists.txt and cmake/OpenVRLoader.cmake, so both builds compile the same files.
read -ra sources <<<"$(sed -n 's/^add_library(knockthru_\(core\|ui\) STATIC \(.*\))$/\2/p; s/^add_executable(knockthru \(.*\))$/\1/p' "$root/CMakeLists.txt" | tr '\n' ' ')"
read -ra openvr <<<"$(sed -n '/^set(openvr_sources$/,/)$/s/^ *\(src\/[^)]*\.cpp\))*$/third_party\/openvr\/\1/p' "$root/cmake/OpenVRLoader.cmake" | tr '\n' ' ')"
[ "${#sources[@]}" -gt 20 ] && [ "${#openvr[@]}" -gt 5 ] || { echo "Cannot read the source lists from CMakeLists.txt and cmake/OpenVRLoader.cmake" >&2; exit 1; }
sources+=("${openvr[@]}")
includes=(src third_party/json third_party/stb third_party/qrcodegen third_party/vulkan/include third_party/openvr/headers third_party/openvr/src third_party/openvr/src/vrcore)

cd "$root"
zig c++ -target aarch64-linux-gnu.2.31 -std=c++20 -O2 -s -pie -fvisibility=hidden -Wno-deprecated-declarations \
    -DLINUX -DPOSIX -DLINUXARM64 -DVR_API_PUBLIC -DVRCORE_NO_PLATFORM -DOPENVR_BUILD_STATIC \
    -DKNOCKTHRU_VERSION="\"$version\"" \
    ${test_hook:+-DKNOCKTHRU_TEST_HOOK} \
    "${includes[@]/#/-I}" "${sources[@]}" -ldl -lpthread -o "$build/bin/knockthru"

cp "$build/bin/knockthru" "$build/bin/knockthru-ctl"
cp -r assets/. "$build/bin/"
echo "ARM64 build ready: $build/bin/knockthru"
