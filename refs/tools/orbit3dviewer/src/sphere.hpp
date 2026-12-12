// sphere.hpp - UV sphere mesh for equirectangular textures.
#ifndef ORBIT3D_SPHERE_HPP
#define ORBIT3D_SPHERE_HPP

#include <cstdint>
#include <vector>

// Unit sphere in an Earth-fixed frame: +X at (lat 0, lon 0), +Y at lon +90 deg,
// +Z at the North Pole. Vertices are interleaved x, y, z, u, v with
//   u = (lon + 180 deg) / 360 deg   (0 at lon -180, left edge of the map)
//   v = (90 deg - lat) / 180 deg    (0 at the North Pole, top row of the map)
// Triangles are counter-clockwise seen from outside.
struct SphereMesh {
    std::vector<float> vertices;          // 5 floats per vertex
    std::vector<std::uint32_t> indices;
};

SphereMesh makeUvSphere(int slices, int stacks);

#endif  // ORBIT3D_SPHERE_HPP
