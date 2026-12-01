#include <doctest.h>
#include <core/chunk_generator.hpp>
#include <core/heightfield_mesh.hpp>
#include <core/block.hpp>
#include <core/math.hpp>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

namespace
{
constexpr uint32_t WORLD_SEED = 123456u;
constexpr int WINDOW_CHUNKS = 8;
constexpr int WINDOW_SIZE = WINDOW_CHUNKS * CHUNK_SIZE;
constexpr int SEARCH_RADIUS = 8000;
constexpr int SEARCH_STEP = 16;
constexpr int BORDER_WINDOWS = 3;

struct Window
{
  int chunkX;
  int chunkZ;
};

struct Range
{
  double low;
  double high;
  double jungle;
};

Range desertRange(const ChunkGenerator &generator, int minX, int minZ)
{
  Range range{1.0, 0.0, 0.0};

  for (int x = minX; x <= minX + WINDOW_SIZE; x += SEARCH_STEP)
  {
    for (int z = minZ; z <= minZ + WINDOW_SIZE; z += SEARCH_STEP)
    {
      const Climate climate = generator.getClimate(x, z);

      range.low = std::min(range.low, climate.desertWeight);
      range.high = std::max(range.high, climate.desertWeight);
      range.jungle = std::max(range.jungle, climate.jungleWeight);
    }
  }

  return range;
}

template <typename Accept>
std::vector<Window> findWindows(const ChunkGenerator &generator, size_t limit, Accept accept)
{
  std::vector<Window> windows;

  for (int radius = 0; radius <= SEARCH_RADIUS && windows.size() < limit; radius += WINDOW_SIZE)
  {
    for (int x = -radius; x <= radius && windows.size() < limit; x += WINDOW_SIZE)
    {
      for (int z = -radius; z <= radius && windows.size() < limit; z += WINDOW_SIZE)
      {
        if ((std::abs(x) == radius || std::abs(z) == radius) && accept(desertRange(generator, x, z)))
          windows.push_back({floorDiv(x, CHUNK_SIZE), floorDiv(z, CHUNK_SIZE)});
      }
    }
  }

  return windows;
}

const ChunkGenerator &generator()
{
  static const ChunkGenerator instance(WORLD_SEED);
  return instance;
}

const Window &deepDesert()
{
  static const std::vector<Window> windows = findWindows(generator(), 1, [](const Range &range) { return range.low > 0.8 && range.jungle == 0.0; });

  REQUIRE(!windows.empty());

  return windows.front();
}

const std::vector<Window> &borderWindows()
{
  static const std::vector<Window> windows = findWindows(generator(), BORDER_WINDOWS, [](const Range &range) { return range.low < 0.25 && range.high > 0.7 && range.jungle == 0.0; });

  REQUIRE(!windows.empty());

  return windows;
}

std::vector<Tree> windowTrees(const Window &window)
{
  std::map<std::pair<int, int>, Tree> unique;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + WINDOW_CHUNKS; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + WINDOW_CHUNKS; ++chunkZ)
    {
      for (const Tree &tree : generator().getTrees(chunkX, chunkZ))
        unique.emplace(std::make_pair(tree.x, tree.z), tree);
    }
  }

  std::vector<Tree> trees;

  for (const auto &entry : unique)
    trees.push_back(entry.second);

  return trees;
}

std::vector<Tree> cacti(const std::vector<Tree> &trees)
{
  std::vector<Tree> result;

  for (const Tree &tree : trees)
  {
    if (tree.type == TREE_CACTUS)
      result.push_back(tree);
  }

  return result;
}

Chunk makeAirChunk(int x, int y, int z)
{
  Chunk chunk;
  chunk.pos = {x, y, z};
  chunk.voxels.fill(Voxel{BLOCK_AIR});
  return chunk;
}

bool isTreeBlock(uint32_t type)
{
  return type == BLOCK_CACTUS || isLogBlock(type) || isLeafBlock(type);
}

using Position = std::tuple<int, int, int>;

struct WindowVoxels
{
  std::map<Position, uint8_t> trees;
  int cactusVoxels = 0;
  int cactusOnSand = 0;
  int cactusElsewhere = 0;
};

WindowVoxels generateWindow(const Window &window)
{
  WindowVoxels result;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + WINDOW_CHUNKS; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + WINDOW_CHUNKS; ++chunkZ)
    {
      const Heightmap heightmap = generator().getHeightmap(chunkX, chunkZ);
      const std::vector<Tree> trees = generator().getTrees(chunkX, chunkZ);

      for (int chunkY : generator().getRenderChunksYs(heightmap, trees))
      {
        Chunk chunk = generator().generateChunk(chunkX, chunkY, chunkZ, heightmap);
        placeTrees(chunk, trees);

        for (int x = 0; x < CHUNK_SIZE; ++x)
        {
          for (int y = 0; y < CHUNK_SIZE; ++y)
          {
            for (int z = 0; z < CHUNK_SIZE; ++z)
            {
              const uint8_t type = chunk.getVoxel(x, y, z).type;

              if (!isTreeBlock(type))
                continue;

              result.trees[{chunkX * CHUNK_SIZE + x, chunkY * CHUNK_SIZE + y, chunkZ * CHUNK_SIZE + z}] = type;

              if (type != BLOCK_CACTUS)
                continue;

              ++result.cactusVoxels;

              if (y > 0)
              {
                const uint8_t below = chunk.getVoxel(x, y - 1, z).type;

                result.cactusOnSand += below == BLOCK_SAND || below == BLOCK_CACTUS;
                result.cactusElsewhere += !(below == BLOCK_SAND || below == BLOCK_CACTUS);
              }
            }
          }
        }
      }
    }
  }

  return result;
}

bool touches(const Tree &cactus, const Tree &other)
{
  const int reach = other.canopyRadius + other.trunkWidth() - 1;

  return cactus.x >= other.x - other.canopyRadius - 1 && cactus.x <= other.x + reach + 1 &&
         cactus.z >= other.z - other.canopyRadius - 1 && cactus.z <= other.z + reach + 1;
}
}

TEST_CASE("the cactus is a leafless one block trunk of cactus blocks")
{
  const TreeShape &shape = TREE_SHAPES[TREE_CACTUS];

  CHECK(shape.canopyRadius == 0);
  CHECK(shape.trunkWidth == 1);
  CHECK(shape.leaves == BLOCK_AIR);
  CHECK(shape.log == BLOCK_CACTUS);
  CHECK(shape.minTrunkHeight == 2);
  CHECK(shape.minTrunkHeight + shape.trunkHeightRange - 1 == 6);
  CHECK(isOpaqueBlock(BLOCK_CACTUS));
  CHECK(isSolidBlock(BLOCK_CACTUS));
  CHECK_FALSE(isLeafBlock(BLOCK_CACTUS));
  CHECK_FALSE(isCutoutTexture(BLOCK_FACE_TEXTURES[BLOCK_CACTUS].side));
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_CACTUS].top == BLOCK_TEXTURE_CACTUS_TOP);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_CACTUS].bottom == BLOCK_TEXTURE_CACTUS_TOP);
  CHECK(BLOCK_FACE_TEXTURES[BLOCK_CACTUS].side == BLOCK_TEXTURE_CACTUS_SIDE);

  const Tree cactus{.x = 10, .y = 40, .z = 20, .trunkHeight = 4, .canopyRadiusSquared = 1, .seed = 5, .type = TREE_CACTUS, .canopyRadius = 0};

  CHECK(cactus.top() == cactus.trunkTop());

  for (int x = 8; x <= 12; ++x)
  {
    for (int z = 18; z <= 22; ++z)
    {
      for (int y = 39; y <= 46; ++y)
      {
        const bool trunk = x == 10 && z == 20 && y >= 40 && y <= 43;

        CHECK(getTreeBlock(cactus, x, y, z) == (trunk ? BLOCK_CACTUS : BLOCK_AIR));
      }
    }
  }
}

TEST_CASE("a deep desert grows cacti two to six blocks tall on sand")
{
  const std::vector<Tree> trees = windowTrees(deepDesert());
  const std::vector<Tree> found = cacti(trees);

  CHECK(found.size() > 20);
  CHECK(found.size() == trees.size());

  for (const Tree &tree : found)
  {
    CHECK(tree.trunkHeight >= 2);
    CHECK(tree.trunkHeight <= 6);
    CHECK(tree.canopyRadius == 0);
    CHECK(tree.y == generator().getWorldHeight(tree.x, tree.z) + 1);
    CHECK(generator().isDesertColumn(tree.x, tree.z));
    CHECK_FALSE(isSandColumnTop(tree.y));
    CHECK(tree.y - 1 < ROCK_LINE);
  }
}

TEST_CASE("cactus density is about one per ten blocks in a deep desert")
{
  const std::vector<Tree> found = cacti(windowTrees(deepDesert()));
  const double perBlock = static_cast<double>(found.size()) / (WINDOW_SIZE * WINDOW_SIZE);

  CHECK(perBlock > 1.0 / 220.0);
  CHECK(perBlock < 1.0 / 60.0);
}

TEST_CASE("cacti never touch each other or other trees, even along the desert edge")
{
  int cactusCount = 0;
  int otherCount = 0;

  for (const Window &window : borderWindows())
  {
    const std::vector<Tree> trees = windowTrees(window);

    for (const Tree &cactus : trees)
    {
      if (cactus.type != TREE_CACTUS)
        continue;

      ++cactusCount;

      for (const Tree &other : trees)
      {
        if (&other == &cactus)
          continue;

        if (other.type == TREE_CACTUS)
        {
          CHECK((std::abs(other.x - cactus.x) >= 2 || std::abs(other.z - cactus.z) >= 2));
        }
        else
        {
          CHECK_FALSE(touches(cactus, other));
        }
      }
    }

    for (const Tree &tree : trees)
      otherCount += tree.type != TREE_CACTUS;
  }

  CHECK(cactusCount > 0);
  CHECK(otherCount > 0);
}

TEST_CASE("generated voxels keep cacti apart from every other tree block and stand them on sand")
{
  for (const Window &window : {deepDesert(), borderWindows().front()})
  {
    const WindowVoxels voxels = generateWindow(window);

    CHECK(voxels.cactusVoxels > 0);
    CHECK(voxels.cactusElsewhere == 0);
    CHECK(voxels.cactusOnSand > 0);

    for (const auto &[position, type] : voxels.trees)
    {
      if (type != BLOCK_CACTUS)
        continue;

      const auto [x, y, z] = position;

      for (int offsetX = -1; offsetX <= 1; ++offsetX)
      {
        for (int offsetZ = -1; offsetZ <= 1; ++offsetZ)
        {
          if (offsetX == 0 && offsetZ == 0)
            continue;

          for (int offsetY = -1; offsetY <= 1; ++offsetY)
          {
            const auto it = voxels.trees.find({x + offsetX, y + offsetY, z + offsetZ});

            CHECK(it == voxels.trees.end());
          }
        }
      }
    }
  }
}

TEST_CASE("every cactus belongs to exactly one chunk and neighbouring chunks agree")
{
  const Window &window = deepDesert();
  std::map<std::pair<int, int>, int> owners;

  for (int chunkX = window.chunkX; chunkX < window.chunkX + WINDOW_CHUNKS; ++chunkX)
  {
    for (int chunkZ = window.chunkZ; chunkZ < window.chunkZ + WINDOW_CHUNKS; ++chunkZ)
    {
      for (const Tree &tree : generator().getTrees(chunkX, chunkZ))
      {
        if (tree.type != TREE_CACTUS)
          continue;

        CHECK(floorDiv(tree.x, CHUNK_SIZE) == chunkX);
        CHECK(floorDiv(tree.z, CHUNK_SIZE) == chunkZ);
        ++owners[{tree.x, tree.z}];
      }
    }
  }

  CHECK_FALSE(owners.empty());

  for (const auto &entry : owners)
    CHECK(entry.second == 1);
}

TEST_CASE("coarse cells agree with the voxel cacti and contain cactus voxels at steps 2 and 4")
{
  const Window &window = deepDesert();
  const std::vector<Tree> reference = cacti(windowTrees(window));

  REQUIRE(!reference.empty());

  for (int step = 2; step <= TREE_MAX_COARSE_STEP; step *= 2)
  {
    CAPTURE(step);
    const int size = CHUNK_SIZE * step;
    const int minX = window.chunkX * CHUNK_SIZE;
    const int minZ = window.chunkZ * CHUNK_SIZE;
    int voxels = 0;

    for (int cellX = floorDiv(minX, size); cellX <= floorDiv(minX + WINDOW_SIZE - 1, size); ++cellX)
    {
      for (int cellZ = floorDiv(minZ, size); cellZ <= floorDiv(minZ + WINDOW_SIZE - 1, size); ++cellZ)
      {
        const std::vector<Tree> coarse = cacti(generator().getCoarseTrees(cellX, cellZ, step));

        for (const Tree &tree : coarse)
        {
          const bool inWindow = tree.x >= minX && tree.x < minX + WINDOW_SIZE && tree.z >= minZ && tree.z < minZ + WINDOW_SIZE;

          if (inWindow)
            CHECK(std::find(reference.begin(), reference.end(), tree) != reference.end());
        }

        std::set<int> levels;

        for (const Tree &tree : coarse)
        {
          levels.insert(floorDiv(floorDiv(tree.y, step), CHUNK_SIZE));
          levels.insert(floorDiv(floorDiv(tree.top(), step), CHUNK_SIZE));
        }

        for (int cellY : levels)
        {
          Chunk chunk = makeAirChunk(cellX, cellY, cellZ);
          placeTrees(chunk, coarse, step);

          for (const Voxel &voxel : chunk.voxels)
            voxels += voxel.type == BLOCK_CACTUS;
        }
      }
    }

    CHECK(voxels > 0);
  }

  for (const Tree &tree : reference)
  {
    const int size = CHUNK_SIZE * 2;
    const std::vector<Tree> coarse = generator().getCoarseTrees(floorDiv(tree.x, size), floorDiv(tree.z, size), 2);

    CHECK(std::find(coarse.begin(), coarse.end(), tree) != coarse.end());
  }
}

TEST_CASE("every coarse cactus leaves a cactus voxel on real terrain at steps 2 and 4")
{
  const Window &window = deepDesert();
  const int minX = window.chunkX * CHUNK_SIZE;
  const int minZ = window.chunkZ * CHUNK_SIZE;

  for (int step = 2; step <= TREE_MAX_COARSE_STEP; step *= 2)
  {
    CAPTURE(step);
    const int size = CHUNK_SIZE * step;
    int checked = 0;

    for (int cellX = floorDiv(minX, size); cellX <= floorDiv(minX + WINDOW_SIZE - 1, size); ++cellX)
    {
      for (int cellZ = floorDiv(minZ, size); cellZ <= floorDiv(minZ + WINDOW_SIZE - 1, size); ++cellZ)
      {
        const std::vector<Tree> trees = generator().getCoarseTrees(cellX, cellZ, step);
        const Heightmap heightmap = generator().getCoarseHeightmap(cellX, cellZ, step);
        std::set<std::pair<int, int>> columns;

        for (int chunkY : generator().getRenderChunksYs(heightmap, trees, step))
        {
          Chunk chunk = generator().generateChunk(cellX, chunkY, cellZ, heightmap, step);
          placeTrees(chunk, trees, step);

          for (int x = 0; x < CHUNK_SIZE; ++x)
          {
            for (int y = 0; y < CHUNK_SIZE; ++y)
            {
              for (int z = 0; z < CHUNK_SIZE; ++z)
              {
                if (chunk.getVoxel(x, y, z).type == BLOCK_CACTUS)
                  columns.insert({cellX * CHUNK_SIZE + x, cellZ * CHUNK_SIZE + z});
              }
            }
          }
        }

        for (const Tree &tree : trees)
        {
          if (tree.type != TREE_CACTUS || floorDiv(tree.x, size) != cellX || floorDiv(tree.z, size) != cellZ)
            continue;

          const int column = heightmap.at(floorDiv(tree.x, step) - cellX * CHUNK_SIZE, floorDiv(tree.z, step) - cellZ * CHUNK_SIZE);

          if (floorDiv(tree.top(), step) <= column)
            continue;

          ++checked;
          CHECK(columns.count({floorDiv(tree.x, step), floorDiv(tree.z, step)}) == 1);
        }
      }
    }

    CHECK(checked > 0);
  }
}

TEST_CASE("a heightfield cell in a desert holds cactus boxes with the cactus textures")
{
  const Window &window = deepDesert();
  const int step = 8;
  const int size = CHUNK_SIZE * step;
  const HeightfieldCell cell = generator().getHeightfieldCell(floorDiv(window.chunkX * CHUNK_SIZE, size), floorDiv(window.chunkZ * CHUNK_SIZE, size), step);
  const std::vector<Tree> found = cacti(cell.trees);

  REQUIRE(!found.empty());

  const ChunkMesh mesh = generateHeightfieldMesh(cell, step, glm::ivec2(floorDiv(window.chunkX * CHUNK_SIZE, size) * size, floorDiv(window.chunkZ * CHUNK_SIZE, size) * size));
  int tops = 0;
  int sides = 0;

  for (size_t i = 0; i + 3 < mesh.vertices.size(); i += 4)
  {
    const ChunkVertex &vertex = mesh.vertices[i];

    if (((vertex.data >> ChunkVertex::FACE_SHIFT) & ChunkVertex::FACE_MASK) != ChunkVertex::BOX_FACE)
      continue;

    const uint32_t texture = vertex.textureId & ChunkVertex::TEXTURE_MASK;
    const uint32_t direction = (vertex.data >> ChunkVertex::BOX_DIRECTION_SHIFT) & ChunkVertex::DIRECTION_MASK;

    if (direction == 2)
    {
      CHECK(texture == BLOCK_TEXTURE_CACTUS_TOP);
      ++tops;
    }
    else
    {
      CHECK(texture == BLOCK_TEXTURE_CACTUS_SIDE);
      ++sides;
    }
  }

  CHECK(tops > 0);
  CHECK(sides == tops * 4);
}
