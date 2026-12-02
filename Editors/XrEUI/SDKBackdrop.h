#pragma once
#include "imgui.h"
#include <cmath>
#include <cstdlib>
#include <vector>

// Live background of the launcher, dialogs and the loading window.
// Only ImDrawList is used, there may be no ImGui context in the calling thread.
namespace SDKBackdrop
{
    inline ImU32 Color(const ImVec4& color, float alpha = 1.f)
    {
        const auto channel = [](float v) { return ImU32((v < 0.f ? 0.f : v > 1.f ? 1.f : v) * 255.f + .5f); };
        return IM_COL32(channel(color.x), channel(color.y), channel(color.z), channel(color.w * alpha));
    }

    inline ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t)
    {
        return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
    }

    // Black or white, whatever is readable over the color
    inline ImVec4 Contrast(const ImVec4& color)
    {
        return color.x * .299f + color.y * .587f + color.z * .114f > .6f ? ImVec4(.06f, .06f, .07f, 1.f) : ImVec4(1.f, 1.f, 1.f, 1.f);
    }

    // Panel with rounded corners: nothing of the background may leave it
    struct Shape
    {
        ImVec2 min, max;
        float rounding;
        bool Contains(const ImVec2& p, float inset) const
        {
            const float l = min.x + inset, t = min.y + inset, r = max.x - inset, b = max.y - inset;
            if (p.x < l || p.y < t || p.x > r || p.y > b) return false;
            const float radius = rounding > inset ? rounding - inset : 0.f;
            const float cx = p.x < l + radius ? l + radius : p.x > r - radius ? r - radius : p.x;
            const float cy = p.y < t + radius ? t + radius : p.y > b - radius ? b - radius : p.y;
            const float dx = p.x - cx, dy = p.y - cy;
            return dx * dx + dy * dy <= radius * radius + .01f;
        }
    };

    inline std::vector<ImVec2> Outline(const Shape& shape)
    {
        std::vector<ImVec2> points;
        const float r = shape.rounding;
        const ImVec2 centers[] = { ImVec2(shape.max.x - r, shape.max.y - r), ImVec2(shape.min.x + r, shape.max.y - r),
            ImVec2(shape.min.x + r, shape.min.y + r), ImVec2(shape.max.x - r, shape.min.y + r) };
        const int steps = 8;
        for (int corner = 0; corner < 4; ++corner)
            for (int i = 0; i <= steps; ++i)
            {
                const float a = (float(corner) + float(i) / steps) * 1.5707963f;
                points.push_back(ImVec2(centers[corner].x + std::cos(a) * r, centers[corner].y + std::sin(a) * r));
            }
        return points;
    }

    // Both polygons are convex and go clockwise on the screen
    inline void ClipConvex(std::vector<ImVec2>& polygon, const std::vector<ImVec2>& clip, std::vector<ImVec2>& buffer)
    {
        for (size_t e = 0; e < clip.size() && !polygon.empty(); ++e)
        {
            const ImVec2 a = clip[e], b = clip[(e + 1) % clip.size()];
            const float ex = b.x - a.x, ey = b.y - a.y;
            if (ex * ex + ey * ey < 1e-6f) continue;
            const auto side = [&](const ImVec2& p) { return ex * (p.y - a.y) - ey * (p.x - a.x); };
            buffer.clear();
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const ImVec2 p = polygon[i], q = polygon[(i + 1) % polygon.size()];
                const float sp = side(p), sq = side(q);
                if (sp >= 0.f) buffer.push_back(p);
                if ((sp < 0.f) != (sq < 0.f))
                {
                    const float t = sp / (sp - sq);
                    buffer.push_back(ImVec2(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t));
                }
            }
            polygon.swap(buffer);
        }
    }

    inline void Glow(ImDrawList* draw, const ImVec2& center, float radius, const ImVec4& color, float alpha, const Shape* shape = nullptr)
    {
        const int rings = 18, segments = 48;
        std::vector<ImVec2> outline, polygon, buffer;
        if (shape) outline = Outline(*shape);
        for (int i = 0; i < rings; ++i)
        {
            const float r = radius * (1.f - float(i) / rings);
            const ImU32 tint = Color(color, alpha / rings * (1.f + .5f * i / rings));
            if (!shape)
            {
                draw->AddCircleFilled(center, r, tint, segments);
                continue;
            }
            polygon.clear();
            for (int n = 0; n < segments; ++n)
            {
                const float a = float(n) / segments * 6.2831853f;
                polygon.push_back(ImVec2(center.x + std::cos(a) * r, center.y + std::sin(a) * r));
            }
            ClipConvex(polygon, outline, buffer);
            if (polygon.size() > 2) draw->AddConvexPolyFilled(polygon.data(), int(polygon.size()), tint);
        }
    }

    // Light at the bottom of a panel, it repeats the rounding of the lower corners
    inline void Horizon(ImDrawList* draw, const Shape& shape, float top, const ImVec4& color, float alpha)
    {
        const int first = draw->VtxBuffer.Size;
        draw->AddRectFilled(ImVec2(shape.min.x, top), shape.max, Color(color), shape.rounding, ImDrawFlags_RoundCornersBottom);
        for (int i = first; i < draw->VtxBuffer.Size; ++i)
        {
            ImDrawVert& vertex = draw->VtxBuffer[i];
            float t = (vertex.pos.y - top) / (shape.max.y - top);
            t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
            const ImU32 a = (vertex.col >> IM_COL32_A_SHIFT) & 0xFF;
            vertex.col = (vertex.col & ~IM_COL32_A_MASK) | (ImU32(a * alpha * t) << IM_COL32_A_SHIFT);
        }
    }

    inline void Shadow(ImDrawList* draw, const ImVec2& min, const ImVec2& max, float rounding, float size, float alpha)
    {
        const int rings = int(size);
        for (int i = 0; i < rings; ++i)
        {
            const float t = 1.f - float(i) / rings, offset = float(i) + .5f;
            draw->AddRect(ImVec2(min.x - offset, min.y - offset), ImVec2(max.x + offset, max.y + offset),
                Color(ImVec4(0, 0, 0, 1), .15f * t * t * alpha), rounding + offset, 0, 1.6f);
        }
    }

    // Radiation sign
    inline void Badge(ImDrawList* draw, const ImVec2& center, float radius, float angle, ImU32 color)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float from = angle + float(i) * 2.0943951f - .5235988f, to = from + 1.0471976f;
            draw->PathArcTo(center, radius, from, to, 10);
            draw->PathArcTo(center, radius * .34f, to, from, 8);
            draw->PathFillConvex(color);
        }
        draw->AddCircleFilled(center, radius * .2f, color, 14);
    }

    // Sparks rising over a rectangle
    class Embers
    {
        struct Ember { float x, y, speed, drift, size, phase; };
        std::vector<Ember> embers;
        unsigned seed = 0x2F6E2B1u;
        float Random()
        {
            seed = seed * 1664525u + 1013904223u;
            return float(seed >> 8) / 16777216.f;
        }

    public:
        void Draw(ImDrawList* draw, const ImVec2& min, const ImVec2& max, float time, float dt, float scale,
            const ImVec4& accent, float alpha, size_t count = 46, float rounding = 0.f)
        {
            const Shape shape = { min, max, rounding };
            while (embers.size() < count)
            {
                Ember ember;
                ember.x = Random(); ember.y = Random(); ember.speed = .02f + Random() * .05f;
                ember.drift = Random() * 6.28f; ember.size = .6f + Random() * 1.5f; ember.phase = Random() * 6.28f;
                embers.push_back(ember);
            }
            const ImVec2 size(max.x - min.x, max.y - min.y);
            const ImVec4 hot = Mix(accent, ImVec4(1.f, .85f, .6f, 1.f), .25f);
            for (Ember& ember : embers)
            {
                ember.y -= ember.speed * dt;
                if (ember.y < -.02f)
                {
                    ember.y = 1.02f;
                    ember.x = Random();
                }
                const float x = min.x + (ember.x + std::sin(time * .45f + ember.drift) * .018f) * size.x, y = min.y + ember.y * size.y;
                if (!shape.Contains(ImVec2(x, y), ember.size * 3.2f * scale + 1.f))
                    continue;
                const float edge = (1.f - std::fabs(ember.y * 2.f - 1.f)) * 1.8f + .15f;
                const float light = (.55f + .45f * std::sin(time * 2.1f + ember.phase)) * (edge < 1.f ? edge : 1.f) * .55f * alpha;
                draw->AddCircleFilled(ImVec2(x, y), ember.size * 3.2f * scale, Color(hot, light * .10f), 12);
                draw->AddCircleFilled(ImVec2(x, y), ember.size * scale, Color(hot, light), 10);
            }
        }
    };
}
