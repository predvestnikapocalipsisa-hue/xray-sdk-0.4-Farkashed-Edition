#pragma once
#include <cmath>
#include <cstddef>

// Double intermediates avoid overflow/underflow in float cross products.
// Also used by the compiler exporter, so it agrees with the editor.
namespace GeometryRepair
{
template<class Vector>
bool FaceNormal(const Vector& a, const Vector& b, const Vector& c, Vector& normal)
{
    const double ux = double(b.x) - a.x, uy = double(b.y) - a.y, uz = double(b.z) - a.z;
    const double vx = double(c.x) - a.x, vy = double(c.y) - a.y, vz = double(c.z) - a.z;
    const double x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx;
    const double length = std::sqrt(x*x + y*y + z*z);
    if (!std::isfinite(length) || length <= 0.0)
        return false;
    normal.set(float(x / length), float(y / length), float(z / length));
    return true;
}

template<class Vector>
double TriangleArea(const Vector& a, const Vector& b, const Vector& c)
{
    const double ux = double(b.x) - a.x, uy = double(b.y) - a.y, uz = double(b.z) - a.z;
    const double vx = double(c.x) - a.x, vy = double(c.y) - a.y, vz = double(c.z) - a.z;
    const double x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx;
    return 0.5 * std::sqrt(x*x + y*y + z*z);
}

template<class Vector>
bool Finite(const Vector& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Never borrow an unrelated neighbour's normal when smoothing cancels out.
template<class Vector>
void NormalizeOrFace(Vector& normal, const Vector& face)
{
    const double length = std::sqrt(double(normal.x)*normal.x + double(normal.y)*normal.y + double(normal.z)*normal.z);
    if (std::isfinite(length) && length > 1e-6)
        normal.set(float(normal.x / length), float(normal.y / length), float(normal.z / length));
    else
        normal.set(face);
}

// Remap every original index exactly once; repeated deletions must not shift
// an index which was already shifted by an earlier deletion.
template<class Indices, class Remap>
void RemapFaces(Indices& indices, const Remap& remap)
{
    size_t count = 0;
    for (const auto index : indices)
        if (index >= 0 && size_t(index) < remap.size() && remap[index] >= 0)
            indices[count++] = remap[index];
    indices.resize(count);
}
}
