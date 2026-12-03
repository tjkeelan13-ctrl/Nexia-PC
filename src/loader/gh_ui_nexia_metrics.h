// Screen-size policy for the Nexia console library wall.
#pragma once

#include <algorithm>

namespace ghnexiaui {

struct WallMetrics {
    int columns = 1;
    int rows = 1;
    float coverW = 0.f;
    float coverH = 0.f;
    float gap = 0.f;
    float stepX = 0.f;
};

inline WallMetrics Wall(float width, float height, float textScale, int preferredColumns, int count)
{
    WallMetrics m;
    if (!(width > 0.f && height > 0.f && textScale > 0.f)) return m;
    m.gap = (std::min)(24.f * textScale, width / 12.f);
    const int maxColumns = (std::max)(1, (int)((width + m.gap) / (132.f * textScale + m.gap)));
    m.columns = (std::min)(std::clamp(preferredColumns > 0 ? preferredColumns : 5, 1, 8), maxColumns);
    const float wide = (width - m.gap * (float)(m.columns - 1)) / (float)m.columns;
    constexpr float aspect = 1.5f;
    const float twoRows = (height - m.gap) * 0.5f;
    // Keep cover captions readable at 720p. If fitting a second row would
    // narrow every cover below the minimum width, scroll a larger single row.
    const float cap = (count > m.columns && twoRows >= 132.f * aspect * textScale) ? twoRows : height;
    m.coverH = (std::min)(wide * aspect, cap);
    m.coverW = m.coverH / aspect;
    m.rows = (std::max)(1, (int)((height + m.gap) / (m.coverH + m.gap)));
    m.stepX = m.columns > 1 ? (width - m.coverW) / (float)(m.columns - 1) : 0.f;
    return m;
}

} // namespace ghnexiaui
