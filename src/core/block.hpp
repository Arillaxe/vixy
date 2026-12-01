#ifndef BLOCK_HPP
#define BLOCK_HPP

#include <array>
#include <cstdint>

enum BlockTexture : uint32_t
{
  BLOCK_TEXTURE_GRASS = 0,
  BLOCK_TEXTURE_DIRT = 1,
  BLOCK_TEXTURE_DIRT_GRASS = 2,
  BLOCK_TEXTURE_STONE = 3,
  BLOCK_TEXTURE_OAK_LOG = 4,
  BLOCK_TEXTURE_OAK_LOG_TOP = 5,
  BLOCK_TEXTURE_OAK_LEAVES = 6,
  BLOCK_TEXTURE_SAND = 7,
  BLOCK_TEXTURE_WATER_STILL = 8,
  BLOCK_TEXTURE_WATER_FLOW = 9,
  BLOCK_TEXTURE_JUNGLE_LOG = 10,
  BLOCK_TEXTURE_JUNGLE_LOG_TOP = 11,
  BLOCK_TEXTURE_JUNGLE_LEAVES = 12,
  BLOCK_TEXTURE_CACTUS_TOP = 13,
  BLOCK_TEXTURE_CACTUS_SIDE = 14,
  BLOCK_TEXTURE_SNOW = 15,
  BLOCK_TEXTURE_SPRUCE_LOG = 16,
  BLOCK_TEXTURE_SPRUCE_LOG_TOP = 17,
  BLOCK_TEXTURE_SPRUCE_LEAVES = 18,
  BLOCK_TEXTURE_ICE = 19,
  BLOCK_TEXTURE_COUNT
};

constexpr std::array<const char *, BLOCK_TEXTURE_COUNT> BLOCK_TEXTURE_PATHS = {
    "textures/grass.png",
    "textures/dirt.png",
    "textures/dirt_grass.png",
    "textures/stone.png",
    "textures/oak_log.png",
    "textures/oak_log_top.png",
    "textures/oak_leaves.png",
    "textures/sand.png",
    "textures/water still.png",
    "textures/water flow.png",
    "textures/jungle log.png",
    "textures/jungle log top.png",
    "textures/jungle leaves.png",
    "textures/cactus top.png",
    "textures/cactus side.png",
    "textures/snow.png",
    "textures/spruce log.png",
    "textures/spruce log top.png",
    "textures/spruce leaves.png",
    "textures/ice.png",
};

enum BlockType : uint32_t
{
  BLOCK_AIR = 0,
  BLOCK_GRASS = 1,
  BLOCK_DIRT = 2,
  BLOCK_STONE = 3,
  BLOCK_OAK_LOG = 4,
  BLOCK_OAK_LEAVES = 5,
  BLOCK_SAND = 6,
  BLOCK_WATER = 7,
  BLOCK_JUNGLE_LOG = 8,
  BLOCK_JUNGLE_LEAVES = 9,
  BLOCK_CACTUS = 10,
  BLOCK_SNOW = 11,
  BLOCK_SPRUCE_LOG = 12,
  BLOCK_SPRUCE_LEAVES = 13,
  BLOCK_ICE = 14,
  BLOCK_SNOW_CAP = 15,
  BLOCK_TYPE_COUNT
};

struct BlockFaceTextures
{
  BlockTexture top;
  BlockTexture bottom;
  BlockTexture side;
  BlockTexture sideBelow;
};

static_assert(BLOCK_TYPE_COUNT <= 256, "BlockType must fit in Voxel::type");

constexpr std::array<BlockFaceTextures, BLOCK_TYPE_COUNT> BLOCK_FACE_TEXTURES = {{
    {BLOCK_TEXTURE_GRASS, BLOCK_TEXTURE_GRASS, BLOCK_TEXTURE_GRASS, BLOCK_TEXTURE_GRASS},
    {BLOCK_TEXTURE_GRASS, BLOCK_TEXTURE_DIRT, BLOCK_TEXTURE_DIRT_GRASS, BLOCK_TEXTURE_DIRT},
    {BLOCK_TEXTURE_DIRT, BLOCK_TEXTURE_DIRT, BLOCK_TEXTURE_DIRT, BLOCK_TEXTURE_DIRT},
    {BLOCK_TEXTURE_STONE, BLOCK_TEXTURE_STONE, BLOCK_TEXTURE_STONE, BLOCK_TEXTURE_STONE},
    {BLOCK_TEXTURE_OAK_LOG_TOP, BLOCK_TEXTURE_OAK_LOG_TOP, BLOCK_TEXTURE_OAK_LOG, BLOCK_TEXTURE_OAK_LOG},
    {BLOCK_TEXTURE_OAK_LEAVES, BLOCK_TEXTURE_OAK_LEAVES, BLOCK_TEXTURE_OAK_LEAVES, BLOCK_TEXTURE_OAK_LEAVES},
    {BLOCK_TEXTURE_SAND, BLOCK_TEXTURE_SAND, BLOCK_TEXTURE_SAND, BLOCK_TEXTURE_SAND},
    {BLOCK_TEXTURE_WATER_STILL, BLOCK_TEXTURE_WATER_STILL, BLOCK_TEXTURE_WATER_FLOW, BLOCK_TEXTURE_WATER_FLOW},
    {BLOCK_TEXTURE_JUNGLE_LOG_TOP, BLOCK_TEXTURE_JUNGLE_LOG_TOP, BLOCK_TEXTURE_JUNGLE_LOG, BLOCK_TEXTURE_JUNGLE_LOG},
    {BLOCK_TEXTURE_JUNGLE_LEAVES, BLOCK_TEXTURE_JUNGLE_LEAVES, BLOCK_TEXTURE_JUNGLE_LEAVES, BLOCK_TEXTURE_JUNGLE_LEAVES},
    {BLOCK_TEXTURE_CACTUS_TOP, BLOCK_TEXTURE_CACTUS_TOP, BLOCK_TEXTURE_CACTUS_SIDE, BLOCK_TEXTURE_CACTUS_SIDE},
    {BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_DIRT},
    {BLOCK_TEXTURE_SPRUCE_LOG_TOP, BLOCK_TEXTURE_SPRUCE_LOG_TOP, BLOCK_TEXTURE_SPRUCE_LOG, BLOCK_TEXTURE_SPRUCE_LOG},
    {BLOCK_TEXTURE_SPRUCE_LEAVES, BLOCK_TEXTURE_SPRUCE_LEAVES, BLOCK_TEXTURE_SPRUCE_LEAVES, BLOCK_TEXTURE_SPRUCE_LEAVES},
    {BLOCK_TEXTURE_ICE, BLOCK_TEXTURE_ICE, BLOCK_TEXTURE_ICE, BLOCK_TEXTURE_ICE},
    {BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_SNOW, BLOCK_TEXTURE_SNOW},
}};

constexpr bool isLeafBlock(uint32_t type)
{
  return type == BLOCK_OAK_LEAVES || type == BLOCK_JUNGLE_LEAVES || type == BLOCK_SPRUCE_LEAVES;
}

constexpr bool isLogBlock(uint32_t type)
{
  return type == BLOCK_OAK_LOG || type == BLOCK_JUNGLE_LOG || type == BLOCK_SPRUCE_LOG;
}

constexpr bool isOpaqueBlock(uint32_t type)
{
  return type != BLOCK_AIR && !isLeafBlock(type) && type != BLOCK_WATER && type != BLOCK_ICE;
}

constexpr bool isTerrainBlock(uint32_t type)
{
  return type == BLOCK_GRASS || type == BLOCK_DIRT || type == BLOCK_STONE || type == BLOCK_SAND || type == BLOCK_SNOW || type == BLOCK_SNOW_CAP;
}

constexpr bool isSolidBlock(uint32_t type)
{
  return type != BLOCK_AIR && type != BLOCK_WATER;
}

constexpr bool isAoOccluderBlock(uint32_t type)
{
  return isSolidBlock(type) && type != BLOCK_ICE;
}

constexpr bool isCutoutTexture(uint32_t texture)
{
  return texture == BLOCK_TEXTURE_OAK_LEAVES || texture == BLOCK_TEXTURE_JUNGLE_LEAVES || texture == BLOCK_TEXTURE_SPRUCE_LEAVES;
}

constexpr BlockTexture DEFAULT_MESH_TEXTURE = BLOCK_TEXTURE_GRASS;

#endif // BLOCK_HPP
