#include "layout.h"

#include <cmath>

namespace mosaic::layout
{
    Layout CreateDefaultLayout()
    {
        Layout layout;
        layout.name = "Desktop with large laptop picture-in-picture";
        // Keep the Host desktop at native canvas size, then use the otherwise
        // under-utilised upper-right area for a large 16:9 laptop window.
        // At 62% of both canvas dimensions, the remote feed is substantially
        // larger while preserving enough of the Host desktop to remain useful.
        layout.regions = {
            {
                "primary",
                std::string(kHostDesktopSourceId),
                {0.0f, 0.0f, 1.0f, 1.0f},
                FitMode::Contain,
                0
            },
            {
                "remote-laptop",
                "remote-laptop",
                {0.36f, 0.04f, 0.62f, 0.62f},
                FitMode::Contain,
                1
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
