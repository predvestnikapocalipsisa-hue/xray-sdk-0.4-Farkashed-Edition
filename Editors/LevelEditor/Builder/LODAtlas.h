#pragma once
#include <cstddef>
#include <cstring>

namespace LODAtlas
{
struct Layout
{
    unsigned width = 512, height = 64;
    static constexpr unsigned tileWidth = 512, tileHeight = 64;
    unsigned Columns() const { return width / tileWidth; }
    unsigned Capacity() const { return Columns() * (height / tileHeight); }
    unsigned X(unsigned index) const { return (index % Columns()) * tileWidth; }
    unsigned Y(unsigned index) const { return (index / Columns()) * tileHeight; }
};

inline bool Fit(std::size_t count, Layout& layout)
{
    layout = Layout{};
    if (!count || count > 512) return false;
    while (layout.Capacity() < count)
    {
        if (layout.width <= layout.height && layout.width < 4096) layout.width *= 2;
        else if (layout.height < 4096) layout.height *= 2;
        else return false;
    }
    return true;
}

template<class Pixel, class Progress>
void CopyTile(Pixel* destination, const Pixel* source, const Layout& layout, unsigned index, Progress progress)
{
    for (unsigned row = 0; row < Layout::tileHeight; ++row)
    {
        std::memcpy(destination + (layout.Y(index) + row) * layout.width + layout.X(index),
            source + row * Layout::tileWidth, Layout::tileWidth * sizeof(Pixel));
        progress();
    }
}

inline void RemapUV(float& u, float& v, unsigned index, const Layout& layout)
{
    u = (layout.X(index) + u * Layout::tileWidth) / float(layout.width);
    v = (layout.Y(index) + v * Layout::tileHeight) / float(layout.height);
}
}
