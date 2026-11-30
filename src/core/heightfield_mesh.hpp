#ifndef HEIGHTFIELD_MESH_HPP
#define HEIGHTFIELD_MESH_HPP

#include <core/chunk_mesh.hpp>
#include <core/chunk_generator.hpp>

constexpr int TREE_BOX_BASE_STEP = 8;
constexpr int HEIGHTFIELD_SKIRT_COLUMNS = 2;

int treeClusterCells(int step);
bool isRockyHeightfieldColumn(const HeightfieldCell &cell, int columnX, int columnZ);
uint32_t heightfieldTopAoKey(const HeightfieldCell &cell, int columnX, int columnZ);
uint32_t heightfieldWallAo(const HeightfieldCell &cell, glm::ivec2 front, glm::ivec2 lateral, int y, bool bottomVertex);
ChunkMesh generateHeightfieldMesh(const HeightfieldCell &cell, int step, glm::ivec2 origin);

#endif // HEIGHTFIELD_MESH_HPP
