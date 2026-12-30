#include "layout.h"

#include <cmath>

namespace mosaic::layout
{
    Layout CreateDefaultLayout()
    {
        Layout layout;
        layout.name = "Asymmetric desktop";
        layout.regions = {
            {
                "primary",
                std::string(kHostDesktopSourceId),
                {0.035f, 0.055f, 0.615f, 0.89f},
                FitMode::Contain,
                0
            },
            {
                "remote-top",
                "remote-laptop",
                {0.685f, 0.055f, 0.28f, 0.415f},
                FitMode::Contain,
                1
            },
            {
                "remote-bottom",
                "remote-secondary",
                {0.685f, 0.53f, 0.28f, 0.415f},
                FitMode::Contain,
                2
            }
        };
        return layout;
    }

    bool Validate(const Layout& layout) noexcept
    {
        if (layout.name.empty() || layout.regions.empty()
            || layout.regions.size() > kMaximumRegions)
        {
            return false;
        }

        for (std::size_t index = 0; index < layout.regions.size(); ++index)
        {
            const auto& region = layout.regions[index];
            if (region.id.empty() || region.sourceId.empty())
                return false;

            for (std::size_t previous = 0; previous < index; ++previous)
            {
                if (layout.regions[previous].id == region.id)
                    return false;
            }

            const auto& bounds = region.bounds;
            if (!std::isfinite(bounds.x) || !std::isfinite(bounds.y)
                || !std::isfinite(bounds.width) || !std::isfinite(bounds.height)
                || bounds.x < 0.0f || bounds.y < 0.0f
                || bounds.width <= 0.0f || bounds.height <= 0.0f
                || bounds.x + bounds.width > 1.00001f
                || bounds.y + bounds.height > 1.00001f)
            {
                return false;
            }

            if (region.fitMode != FitMode::Contain
                && region.fitMode != FitMode::Stretch)
            {
                return false;
            }
        }

        return true;
    }
}
