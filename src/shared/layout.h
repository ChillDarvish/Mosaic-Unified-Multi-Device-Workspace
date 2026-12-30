#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::layout
{
    inline constexpr std::string_view kHostDesktopSourceId = "host-desktop";
    inline constexpr std::size_t kMaximumRegions = 32;

    struct NormalizedRect
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    enum class FitMode : std::uint8_t
    {
        Contain = 0,
        Stretch = 1
    };

    struct Region
    {
        std::string id;
        std::string sourceId;
        NormalizedRect bounds;
        FitMode fitMode = FitMode::Contain;
        std::uint32_t zOrder = 0;
    };

    struct Layout
    {
        std::string name;
        std::vector<Region> regions;
    };

    [[nodiscard]] Layout CreateDefaultLayout();
    [[nodiscard]] bool Validate(const Layout& layout) noexcept;
}
