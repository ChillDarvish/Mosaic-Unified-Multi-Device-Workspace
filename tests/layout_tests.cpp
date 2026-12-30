#include "layout.h"

#include <iostream>
#include <limits>

namespace
{
    int failures = 0;

    void Check(bool condition, const char* description)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << description << '\n';
            ++failures;
        }
    }
}

int main()
{
    using namespace mosaic::layout;

    auto layout = CreateDefaultLayout();
    Check(Validate(layout), "accept the built-in picture-in-picture layout");
    Check(layout.regions.size() == 2, "provide Host and laptop regions");
    Check(layout.regions.front().sourceId == "host-desktop",
        "place the Host desktop in the background region");
    Check(layout.regions.front().bounds.width == 1.0f
        && layout.regions.front().bounds.height == 1.0f,
        "use the full canvas for the Host desktop");

    const auto& laptop = layout.regions[1];
    Check(laptop.sourceId == "remote-laptop"
        && laptop.bounds.width == 0.62f
        && laptop.bounds.height == 0.62f,
        "give the laptop a 62-percent picture-in-picture region");
    Check(laptop.bounds.x == 0.36f && laptop.bounds.y == 0.04f,
        "position the larger laptop region in the upper-right");
    Check(laptop.fitMode == FitMode::Contain,
        "preserve the laptop display aspect ratio");

    auto duplicateId = layout;
    duplicateId.regions[1].id = duplicateId.regions[0].id;
    Check(!Validate(duplicateId), "reject duplicate region identifiers");

    auto outsideBounds = layout;
    outsideBounds.regions[0].bounds.x = 0.8f;
    Check(!Validate(outsideBounds), "reject regions extending beyond the canvas");

    auto invalidSize = layout;
    invalidSize.regions[0].bounds.width = 0.0f;
    Check(!Validate(invalidSize), "reject zero-sized regions");

    auto invalidFit = layout;
    invalidFit.regions[0].fitMode = static_cast<FitMode>(99);
    Check(!Validate(invalidFit), "reject unknown fit modes");

    auto nonFinite = layout;
    nonFinite.regions[0].bounds.x = std::numeric_limits<float>::quiet_NaN();
    Check(!Validate(nonFinite), "reject non-finite coordinates");

    if (failures != 0)
    {
        std::cerr << failures << " layout test(s) failed.\n";
        return 1;
    }

    std::cout << "All Mosaic layout tests passed.\n";
    return 0;
}
