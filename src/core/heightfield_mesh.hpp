#ifndef HEIGHTFIELD_MESH_HPP
#define HEIGHTFIELD_MESH_HPP

#include <core/chunk_mesh.hpp>
#include <core/chunk_generator.hpp>

constexpr float HEIGHTFIELD_ROCK_SLOPE = 1.2f;
constexpr float FOREST_CANOPY_HEIGHT = 5.0f;
constexpr int IMPOSTOR_MAX_STEP = 8;
constexpr int IMPOSTOR_BASE_STEP = 8;
constexpr float IMPOSTOR_WIDTH = 6.0f;
constexpr float IMPOSTOR_HEIGHT = 9.0f;
constexpr float IMPOSTOR_JITTER_MIN = 0.15f;
constexpr float IMPOSTOR_JITTER_RANGE = 0.7f;
constexpr float IMPOSTOR_CANOPY_LIFT = 0.5f;

float impostorCluster(int step);
float impostorHeight(int step);

struct HeightfieldCorner
{
  float height;
  float tint;
  bool rocky;
};

HeightfieldCorner getHeightfieldCorner(const CoarseSurface &surface, int cornerX, int cornerZ, int step);
float heightfieldQuadHeight(const CoarseSurface &surface, int quadX, int quadZ, int step);
ChunkMesh generateHeightfieldMesh(const CoarseSurface &surface, int step, glm::ivec2 origin);

#endif // HEIGHTFIELD_MESH_HPP
