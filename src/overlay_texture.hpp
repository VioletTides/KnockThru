#pragma once

#include <openvr.h>

#include <cstdint>
#include <memory>

namespace knockthru {

// Shows RGBA images on an overlay through Vulkan textures. SetOverlayRaw
// reloads the image asynchronously and the panel flashes on every update.
// Here two images take turns: KnockThru fills one while SteamVR shows the
// other, so each image catches up on the rows changed since it was last
// shown. Loads libvulkan at runtime and needs an active OpenVR session.
class OverlayTexture {
public:
    OverlayTexture(std::uint32_t width, std::uint32_t height); // throws if Vulkan is unavailable
    ~OverlayTexture();
    OverlayTexture(const OverlayTexture&) = delete;

    // Rows `top` to `bottom` of `rgba` changed since the last call, and only they are copied. The first call
    // copies every row.
    void show(
        vr::VROverlayHandle_t overlay, const std::uint8_t* rgba, std::uint32_t top, std::uint32_t bottom);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace knockthru
