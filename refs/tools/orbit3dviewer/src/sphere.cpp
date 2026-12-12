// sphere.cpp - UV sphere mesh for equirectangular textures.
#include "sphere.hpp"

#include <cmath>

SphereMesh makeUvSphere(int slices, int stacks)
{
    const double pi = 3.14159265358979323846;
    SphereMesh m;
    m.vertices.reserve(static_cast<size_t>(slices + 1) * (stacks + 1) * 5);
    for (int j = 0; j <= stacks; ++j) {
        const double v = static_cast<double>(j) / stacks;
        const double lat = pi / 2 - pi * v;
        for (int i = 0; i <= slices; ++i) {      // seam column duplicated (u = 0 and 1)
            const double u = static_cast<double>(i) / slices;
            const double lon = -pi + 2 * pi * u;
            m.vertices.push_back(static_cast<float>(std::cos(lat) * std::cos(lon)));
            m.vertices.push_back(static_cast<float>(std::cos(lat) * std::sin(lon)));
            m.vertices.push_back(static_cast<float>(std::sin(lat)));
            m.vertices.push_back(static_cast<float>(u));
            m.vertices.push_back(static_cast<float>(v));
        }
    }
    const std::uint32_t row = static_cast<std::uint32_t>(slices + 1);
    m.indices.reserve(static_cast<size_t>(slices) * stacks * 6);
    for (int j = 0; j < stacks; ++j) {
        for (int i = 0; i < slices; ++i) {
            const std::uint32_t a = static_cast<std::uint32_t>(j) * row + static_cast<std::uint32_t>(i);
            const std::uint32_t b = a + row;     // one stack south
            const std::uint32_t c = b + 1;       // south-east
            const std::uint32_t d = a + 1;       // east
            m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
        }
    }
    return m;
}
