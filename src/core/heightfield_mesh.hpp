#ifndef HEIGHTFIELD_MESH_HPP
#define HEIGHTFIELD_MESH_HPP

#include <core/chunk_mesh.hpp>
#include <core/chunk_generator.hpp>

constexpr float HEIGHTFIELD_ROCK_SLOPE = 1.2f;
constexpr float FOREST_CANOPY_HEIGHT = 5.0f;

struct HeightfieldCorner
{
  float height;
  float tint;
  bool rocky;
  glm::vec3 normal;
};

HeightfieldCorner getHeightfieldCorner(const CoarseSurface &surface, int cornerX, int cornerZ, int step);
ChunkMesh generateHeightfieldMesh(const CoarseSurface &surface, int step);

#endif // HEIGHTFIELD_MESH_HPP
