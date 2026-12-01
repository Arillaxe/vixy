struct VSInput {
    [[vk::location(0)]] float3 inPosition;
    [[vk::location(1)]] float2 inTexCoord;
    [[vk::location(2)]] float3 normal;
    [[vk::location(3)]] uint32_t textureId;
};

struct ChunkVSInput {
    [[vk::location(0)]] uint32_t data;
    [[vk::location(1)]] uint32_t textureId;
    [[vk::location(2)]] float4 originScale;
    [[vk::location(3)]] float dither;
    [[vk::location(4)]] uint3 biomeCorners;
};

static const uint SHADOW_CASCADE_COUNT = 4;

struct UniformBuffer {
    float4x4 view;
    float4x4 proj;
    float4x4 skyMatrix;
    float4x4 shadowMatrices[SHADOW_CASCADE_COUNT];
    float4 cascadeSplits;
    float4 cascadeTexelSizes;
    float3 cameraPosition;
    float deltaTime;
    float3 cameraForward;
    float shadowDistance;
    float3 fogColor;
    float fogStart;
    float3 zenithColor;
    float fogEnd;
    float3 lightDirection;
    float detailFadeStart;
    float3 lightColor;
    float detailFadeEnd;
    float3 skyAmbient;
    float starVisibility;
    float3 groundAmbient;
    float starRotation;
    float3 sunDirection;
    float shadowsEnabled;
    float3 moonDirection;
    uint cutoutTextureMask;
    float3 sunColor;
    float time;
    float underwater;
    float cloudCoverage;
    float cloudBottom;
    float cloudTop;
    float2 cloudCameraCell;
    float2 cloudCameraFraction;
    float cloudsEnabled;
    float cloudShadowStrength;
    float padding0;
    float padding1;
    float3 cloudLightDirection;
    float padding2;
};

[[vk::binding(0, 0)]] ConstantBuffer<UniformBuffer> ubo;
[[vk::binding(1, 0)]] uniform Sampler2DArray textures[4096];
[[vk::binding(2, 0)]] Sampler2DArrayShadow shadowMap;

struct VSOutput {
    float4 pos : SV_Position;
    float2 fragTexCoord;
    float3 worldPos;
    float3 normal;
    float ao;
    nointerpolation float3 faceNormal;
    float bandY;
    nointerpolation uint32_t textureId;
    nointerpolation uint32_t band;
    nointerpolation float step;
    nointerpolation float jitterSize;
    nointerpolation float dither;
    nointerpolation float3 biomeBox;
    nointerpolation uint3 biomeCorners;
};

struct ShadowVSOutput {
    float4 pos : SV_Position;
    float2 fragTexCoord;
    float3 worldPos;
    nointerpolation uint32_t textureId;
    nointerpolation float dither;
};

struct WaterVSOutput {
    float4 pos : SV_Position;
    float2 fragTexCoord;
    float3 worldPos;
    nointerpolation float3 faceNormal;
    nointerpolation uint32_t textureId;
    nointerpolation float dither;
};

struct SkyVSOutput {
    float4 pos : SV_Position;
    float2 ndc;
};

struct CloudOutput {
    float4 color : SV_Target;
    float depth : SV_Depth;
};

struct PushConstants {
    float4x4 model;
};
[[vk::push_constant]]
PushConstants push;

static const float VOXEL_SIZE = 10.0;
static const float CHUNK_SIZE = 16.0;
static const uint TEXTURE_GRASS = 0;
static const uint TEXTURE_DIRT_GRASS = 2;
static const float3 JUNGLE_GRASS_TINT = float3(0.72, 1.08, 0.62);
static const float3 DESERT_GRASS_TINT = float3(1.12, 1.0, 0.55);
static const float3 COLD_GRASS_TINT = float3(0.85, 0.95, 0.9);
static const float GRASS_GREEN_MIN = 0.02;
static const float GRASS_GREEN_MAX = 0.10;
static const uint SMOOTH_NORMAL_BIT = 1u << 18;
static const uint NORMAL_X_SHIFT = 19;
static const uint NORMAL_Z_SHIFT = 25;
static const uint NORMAL_MASK = 63;
static const float NORMAL_MAX = 62.0;
static const float BAND_EPSILON = 0.001;
static const uint TEXTURE_MASK = 0xffff;
static const uint BAND_TEXTURE_SHIFT = 16;
static const uint BAND_TEXTURE_MASK = 0xff;
static const uint HEIGHT_MASK = 0x3fff;
static const uint AO_SHIFT = 30;
static const uint AO_MASK = 3;
static const uint LOWERED_WATER_BIT = 1u << 31;
static const float WATER_SURFACE_DROP = VOXEL_SIZE / 16.0;
static const float AO_LEVEL_MAX = 3.0;
static const float AO_MIN_LIGHT = 0.25;
static const float AO_CURVE = 1.5;
static const float MAX_MIP_LEVEL = 16.0;
static const uint HEIGHTFIELD_FACE = 6;
static const uint BOX_FACE = 7;
static const uint FACE_SHIFT = 15;
static const uint HEIGHTFIELD_X_MASK = 127;
static const uint HEIGHTFIELD_Z_SHIFT = 7;
static const uint HEIGHTFIELD_DIRECTION_SHIFT = 18;
static const uint HEIGHTFIELD_BAND_SHIFT = 21;
static const uint HEIGHTFIELD_BAND_MASK = 255;
static const uint HEIGHTFIELD_WIDTH_SHIFT = 29;
static const uint BOX_X_MASK = 1023;
static const uint BOX_DIRECTION_SHIFT = 10;
static const uint BOX_Z_SHIFT = 18;
static const uint DIRECTION_MASK = 7;
static const float HEIGHT_SCALE = 16.0;
static const float HEIGHT_OFFSET = 256.0;
static const float JITTER_NUDGE = 0.05;
static const float JITTER_BRIGHTNESS = 0.08;
static const float JITTER_HUE = 0.03;
static const float SHADOW_MAP_RESOLUTION = 2048.0;
static const float SHADOW_NORMAL_OFFSET_TEXELS = 1.5;
static const float SHADOW_CASCADE_BLEND = 0.1;
static const float SHADOW_FADE = 0.15;
static const float SHADOW_ALPHA_MIP_DISTANCE = 800.0;
static const uint CUTOUT_MASK_BITS = 32;
static const float SUN_DISC_INNER = 0.99970;
static const float SUN_DISC_OUTER = 0.99955;
static const float MOON_DISC_INNER = 0.99980;
static const float MOON_DISC_OUTER = 0.99968;
static const float3 MOON_COLOR = float3(0.82, 0.86, 0.95);
static const float SUN_GLOW_POWER = 48.0;
static const float SUN_GLOW_STRENGTH = 0.35;
static const float STAR_GRID = 200.0;
static const uint STAR_DENSITY = 10;
static const float STAR_SIZE = 0.0012;
static const float WATER_FRAMES_PER_SECOND = 12.0;
static const float3 WATER_TINT = float3(0.02, 0.11, 0.30);
static const float WATER_TEXTURE_BRIGHTNESS = 0.42;
static const float WATER_TEXTURE_CONTRAST = 0.6;
static const float WATER_OPACITY = 0.78;
static const float WATER_GRAZING_POWER = 3.0;
static const float WATER_FRESNEL_BASE = 0.02;
static const float WATER_FRESNEL_POWER = 5.0;
static const float WATER_REFLECTION_STRENGTH = 0.8;
static const float CLOUD_CELL_SIZE = 120.0;
static const int CLOUD_PERIOD = 1024;
static const int CLOUD_SHAPE_SPACING = 8;
static const int CLOUD_WARP_SPACING = 16;
static const float CLOUD_WARP_AMPLITUDE = 3.0;
static const float2 CLOUD_OCTAVE_WEIGHTS = float2(0.7, 0.3);
static const float CLOUD_VALUE_MEAN = 0.505;
static const float CLOUD_VALUE_CONTRAST = 1.8;
static const int CLOUD_MAX_STEPS = 160;
static const float CLOUD_CAP_FADE_START = 0.6;
static const float CLOUD_OPACITY = 0.85;
static const float3 CLOUD_ALBEDO = float3(0.95, 0.95, 0.97);
static const float CLOUD_FOG_MAX = 0.8;
static const float CLOUD_FOG_DISTANCE = 250.0;
static const float CLOUD_SHADOW_DARKNESS = 0.65;
static const float CLOUD_SHADOW_EDGE_NEAR = 0.08;
static const float CLOUD_SHADOW_EDGE_FAR = 0.5;
static const float CLOUD_SHADOW_EDGE_DISTANCE = 30000.0;
static const float CLOUD_RAY_EPSILON = 1e-5;
static const float CLOUD_FAR = 1e30;

float unpackHeight(uint textureId) {
    return float((textureId >> BAND_TEXTURE_SHIFT) & HEIGHT_MASK) / HEIGHT_SCALE - HEIGHT_OFFSET;
}

uint hashCell(int3 cell) {
    uint hash = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xd8163841u ^ uint(cell.z) * 0xcb1ab31fu;

    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;

    return hash;
}

static const float3 faceNormals[6] = {
    float3(1, 0, 0),
    float3(-1, 0, 0),
    float3(0, 1, 0),
    float3(0, -1, 0),
    float3(0, 0, 1),
    float3(0, 0, -1),
};

struct ChunkSurface {
    float3 worldPos;
    float3 normal;
    uint uvFace;
    uint band;
    float bandY;
    float bandStep;
    float jitterSize;
    float ao;
};

ChunkSurface decodeChunk(ChunkVSInput input) {
    ChunkSurface surface;

    uint data = input.data;
    uint face = (data >> FACE_SHIFT) & 7;
    float scale = input.originScale.w;
    float step = scale / VOXEL_SIZE;

    surface.band = 0;
    surface.bandY = 0.0;
    surface.bandStep = step;
    surface.jitterSize = step;
    surface.ao = float((input.textureId >> AO_SHIFT) & AO_MASK) / AO_LEVEL_MAX;

    if (face == HEIGHTFIELD_FACE) {
        uint direction = (data >> HEIGHTFIELD_DIRECTION_SHIFT) & DIRECTION_MASK;
        float width = float(1u << (data >> HEIGHTFIELD_WIDTH_SHIFT));
        float2 corner = float2(data & HEIGHTFIELD_X_MASK, (data >> HEIGHTFIELD_Z_SHIFT) & HEIGHTFIELD_X_MASK);
        float height = unpackHeight(input.textureId);

        surface.worldPos = float3(input.originScale.x + corner.x * width * VOXEL_SIZE, height * VOXEL_SIZE, input.originScale.z + corner.y * width * VOXEL_SIZE);
        surface.normal = faceNormals[direction];
        surface.uvFace = direction;
        surface.band = (data >> HEIGHTFIELD_BAND_SHIFT) & HEIGHTFIELD_BAND_MASK;
        surface.bandY = height / width;
        surface.bandStep = width;
        surface.jitterSize = width;
    } else if (face == BOX_FACE) {
        uint direction = (data >> BOX_DIRECTION_SHIFT) & DIRECTION_MASK;
        float2 corner = float2(data & BOX_X_MASK, (data >> BOX_Z_SHIFT) & BOX_X_MASK);

        surface.worldPos = float3(input.originScale.x + corner.x * VOXEL_SIZE, unpackHeight(input.textureId) * VOXEL_SIZE, input.originScale.z + corner.y * VOXEL_SIZE);
        surface.normal = faceNormals[direction];
        surface.uvFace = direction;
        surface.jitterSize = step * 0.5;
    } else {
        float3 local = float3(data & 31, (data >> 5) & 31, (data >> 10) & 31);

        surface.normal = faceNormals[face];

        if ((data & SMOOTH_NORMAL_BIT) != 0) {
            float nx = float((data >> NORMAL_X_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
            float nz = float((data >> NORMAL_Z_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
            surface.normal = normalize(float3(nx, sqrt(max(1.0 - nx * nx - nz * nz, 0.0)), nz));
        }

        surface.worldPos = input.originScale.xyz + local * scale;
        surface.uvFace = face;
        surface.bandY = local.y;

        if (step > 1.0 && face != 2 && face != 3)
            surface.band = (input.textureId >> BAND_TEXTURE_SHIFT) & BAND_TEXTURE_MASK;
    }

    return surface;
}

float2 faceUv(float3 worldPos, uint uvFace) {
    float3 voxel = worldPos / VOXEL_SIZE;

    if (uvFace == 0)
        return float2(-voxel.z, -voxel.y);
    if (uvFace == 1)
        return float2(voxel.z, -voxel.y);
    if (uvFace == 4)
        return float2(voxel.x, -voxel.y);
    if (uvFace == 5)
        return float2(-voxel.x, -voxel.y);

    return voxel.xz;
}

bool ditherVisible(float2 pixel, float dither) {
    float noise = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    return dither >= 0.0 ? noise < dither : noise >= dither + 1.0;
}

float fogAtOffset(float3 offset) {
    float distance = ubo.underwater > 0.5 ? length(offset) : length(offset.xz);

    return smoothstep(ubo.fogStart, ubo.fogEnd, distance);
}

float fogAt(float3 worldPos) {
    return fogAtOffset(worldPos - ubo.cameraPosition);
}

float cloudLatticeValue(int2 lattice, int count, int seed) {
    int2 wrapped = lattice & int2(count - 1);
    return float(hashCell(int3(wrapped, seed)) & 0xffffu) / 65535.0;
}

float cloudNoise(int2 cell, int spacing, int seed) {
    int count = CLOUD_PERIOD / spacing;
    int2 base = cell / spacing;
    float2 f = (float2(cell - base * spacing) + 0.5) / float(spacing);
    f = f * f * (3.0 - 2.0 * f);

    float a = cloudLatticeValue(base, count, seed);
    float b = cloudLatticeValue(base + int2(1, 0), count, seed);
    float c = cloudLatticeValue(base + int2(0, 1), count, seed);
    float d = cloudLatticeValue(base + int2(1, 1), count, seed);

    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

int2 wrapCloudCell(int2 cell) {
    return cell & int2(CLOUD_PERIOD - 1);
}

int2 rotateCloudCell(int2 cell) {
    return wrapCloudCell(int2(2 * cell.x + cell.y, 2 * cell.y - cell.x));
}

bool cloudFilled(int2 cell) {
    int2 wrapped = wrapCloudCell(cell);
    float2 warp = float2(cloudNoise(wrapped, CLOUD_WARP_SPACING, 4), cloudNoise(wrapped, CLOUD_WARP_SPACING, 5));
    int2 shape = wrapCloudCell(wrapped + int2(round((warp - 0.5) * CLOUD_WARP_AMPLITUDE)));
    int2 detail = rotateCloudCell(shape);
    float value = cloudNoise(shape, CLOUD_SHAPE_SPACING, 1) * CLOUD_OCTAVE_WEIGHTS.x
        + cloudNoise(detail, CLOUD_SHAPE_SPACING, 2) * CLOUD_OCTAVE_WEIGHTS.y;

    return (value - CLOUD_VALUE_MEAN) * CLOUD_VALUE_CONTRAST + 0.5 > 1.0 - ubo.cloudCoverage;
}

int2 cloudCameraCell() {
    return int2(ubo.cloudCameraCell);
}

float2 cloudGridOffset(float2 offsetXZ) {
    return ubo.cloudCameraFraction + offsetXZ / CLOUD_CELL_SIZE;
}

float3 cloudShade(float3 normal) {
    float direct = max(dot(normal, ubo.cloudLightDirection), 0.0);
    float3 ambient = lerp(ubo.groundAmbient, ubo.skyAmbient, normal.y * 0.5 + 0.5);

    return CLOUD_ALBEDO * (ubo.lightColor * direct + ambient);
}

float3 cloudFogColor() {
    return (cloudShade(float3(0, 1, 0)) + cloudShade(float3(0, -1, 0))) * 0.5;
}

bool cameraInCloud() {
    if (ubo.cloudsEnabled == 0.0 || ubo.underwater > 0.5)
        return false;

    float y = ubo.cameraPosition.y;

    if (y < ubo.cloudBottom || y >= ubo.cloudTop)
        return false;

    return cloudFilled(cloudCameraCell());
}

float3 applyCloudFog(float3 color, float distance) {
    if (!cameraInCloud())
        return color;

    return lerp(color, cloudFogColor(), CLOUD_FOG_MAX * (1.0 - exp(-distance / CLOUD_FOG_DISTANCE)));
}

float cloudCoverAt(float2 grid, float edge) {
    float2 shifted = grid - 0.5;
    float2 baseCorner = floor(shifted);
    int2 base = cloudCameraCell() + int2(baseCorner);
    float2 weight = smoothstep(0.5 - edge, 0.5 + edge, shifted - baseCorner);

    if (all(weight * (1.0 - weight) == 0.0))
        return cloudFilled(base + int2(weight)) ? 1.0 : 0.0;

    float a = cloudFilled(base) ? 1.0 : 0.0;
    float b = cloudFilled(base + int2(1, 0)) ? 1.0 : 0.0;
    float c = cloudFilled(base + int2(0, 1)) ? 1.0 : 0.0;
    float d = cloudFilled(base + int2(1, 1)) ? 1.0 : 0.0;

    return lerp(lerp(a, b, weight.x), lerp(c, d, weight.x), weight.y);
}

float cloudShadow(float3 worldPos) {
    if (ubo.cloudShadowStrength <= 0.0 || worldPos.y >= ubo.cloudBottom || ubo.cloudLightDirection.y <= 0.0)
        return 1.0;

    float3 offset = worldPos - ubo.cameraPosition;
    float layer = (ubo.cloudBottom + ubo.cloudTop) * 0.5;
    float t = (layer - worldPos.y) / ubo.cloudLightDirection.y;
    float2 layerOffset = offset.xz + ubo.cloudLightDirection.xz * t;
    float edge = lerp(CLOUD_SHADOW_EDGE_NEAR, CLOUD_SHADOW_EDGE_FAR, saturate(length(offset.xz) / CLOUD_SHADOW_EDGE_DISTANCE));
    float cover = cloudCoverAt(cloudGridOffset(layerOffset), edge);

    return 1.0 - cover * CLOUD_SHADOW_DARKNESS * ubo.cloudShadowStrength;
}

float detailFadeAt(float3 worldPos) {
    float distance = length(worldPos.xz - ubo.cameraPosition.xz);
    return smoothstep(ubo.detailFadeStart, ubo.detailFadeEnd, distance);
}

float sampleCascade(uint cascade, float3 position) {
    float4 lightPos = mul(ubo.shadowMatrices[cascade], float4(position, 1.0));
    float2 uv = lightPos.xy * 0.5 + 0.5;

    if (any(uv < 0.0) || any(uv > 1.0) || lightPos.z > 1.0)
        return 1.0;

    float texel = 1.0 / SHADOW_MAP_RESOLUTION;
    float sum = 0.0;

    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++)
            sum += shadowMap.SampleCmpLevelZero(float3(uv + float2(x, y) * texel, float(cascade)), lightPos.z);
    }

    return sum / 9.0;
}

float shadowFactor(float3 worldPos, float3 faceNormal) {
    if (ubo.shadowsEnabled == 0.0)
        return 1.0;

    float viewDepth = dot(worldPos - ubo.cameraPosition, ubo.cameraForward);

    if (viewDepth >= ubo.shadowDistance)
        return 1.0;

    uint cascade = 0;

    while (cascade < SHADOW_CASCADE_COUNT - 1 && viewDepth > ubo.cascadeSplits[cascade])
        cascade++;

    float shadow = sampleCascade(cascade, worldPos + faceNormal * ubo.cascadeTexelSizes[cascade] * SHADOW_NORMAL_OFFSET_TEXELS);
    float splitFar = ubo.cascadeSplits[cascade];
    float splitNear = cascade == 0 ? 0.0 : ubo.cascadeSplits[cascade - 1];
    float blendStart = lerp(splitNear, splitFar, 1.0 - SHADOW_CASCADE_BLEND);

    if (cascade < SHADOW_CASCADE_COUNT - 1 && viewDepth > blendStart) {
        uint next = cascade + 1;
        float nextShadow = sampleCascade(next, worldPos + faceNormal * ubo.cascadeTexelSizes[next] * SHADOW_NORMAL_OFFSET_TEXELS);
        shadow = lerp(shadow, nextShadow, smoothstep(blendStart, splitFar, viewDepth));
    }

    return lerp(shadow, 1.0, smoothstep(ubo.shadowDistance * (1.0 - SHADOW_FADE), ubo.shadowDistance, viewDepth));
}

float3 lighting(float3 worldPos, float3 normal, float3 faceNormal, float ao) {
    float3 n = normalize(normal);
    float direct = max(dot(n, ubo.lightDirection), 0.0);

    if (direct > 0.0 && dot(faceNormal, ubo.lightDirection) > 0.0)
        direct *= shadowFactor(worldPos, faceNormal) * cloudShadow(worldPos);
    else
        direct = 0.0;

    float3 ambient = lerp(ubo.groundAmbient, ubo.skyAmbient, n.y * 0.5 + 0.5) * lerp(AO_MIN_LIGHT, 1.0, pow(saturate(ao), AO_CURVE));

    return ubo.lightColor * direct + ambient;
}

[shader("vertex")]
VSOutput vertMain(ChunkVSInput input) {
    VSOutput output;
    ChunkSurface surface = decodeChunk(input);

    output.pos = mul(ubo.proj, mul(ubo.view, float4(surface.worldPos, 1)));
    output.worldPos = surface.worldPos;
    output.fragTexCoord = faceUv(surface.worldPos, surface.uvFace);
    output.normal = surface.normal;
    output.ao = surface.ao;
    output.faceNormal = faceNormals[surface.uvFace];
    output.bandY = surface.bandY;
    output.textureId = input.textureId;
    output.band = surface.band;
    output.step = surface.bandStep;
    output.jitterSize = surface.jitterSize;
    output.dither = input.dither;
    output.biomeBox = float3(input.originScale.xz, CHUNK_SIZE * input.originScale.w);
    output.biomeCorners = input.biomeCorners;

    return output;
}

WaterVSOutput translucentVertex(ChunkVSInput input, bool lowered) {
    WaterVSOutput output;
    ChunkSurface surface = decodeChunk(input);
    float2 uv = faceUv(surface.worldPos, surface.uvFace);

    if (lowered)
        surface.worldPos.y -= WATER_SURFACE_DROP;

    output.pos = mul(ubo.proj, mul(ubo.view, float4(surface.worldPos, 1)));
    output.worldPos = surface.worldPos;
    output.fragTexCoord = uv;
    output.faceNormal = faceNormals[surface.uvFace];
    output.textureId = input.textureId;
    output.dither = input.dither;

    return output;
}

[shader("vertex")]
WaterVSOutput waterVertMain(ChunkVSInput input) {
    return translucentVertex(input, (input.data & LOWERED_WATER_BIT) != 0);
}

[shader("vertex")]
WaterVSOutput iceVertMain(ChunkVSInput input) {
    return translucentVertex(input, false);
}

[shader("vertex")]
VSOutput entityVertMain(VSInput input) {
    VSOutput output;

    float4 worldPos = mul(push.model, float4(input.inPosition, 1));

    output.pos = mul(ubo.proj, mul(ubo.view, worldPos));
    output.worldPos = worldPos.xyz;
    output.fragTexCoord = input.inTexCoord;
    output.normal = input.normal;
    output.ao = 1.0;
    output.textureId = input.textureId;
    output.faceNormal = input.normal;
    output.bandY = 0.0;
    output.band = 0;
    output.step = 1.0;
    output.jitterSize = 0.0;
    output.dither = 1.0;
    output.biomeBox = float3(0.0, 0.0, 1.0);
    output.biomeCorners = uint3(0, 0, 0);

    return output;
}

float bilinearCornerWeight(uint corners, float2 local) {
    float w00 = float(corners & 255u);
    float w10 = float((corners >> 8) & 255u);
    float w01 = float((corners >> 16) & 255u);
    float w11 = float((corners >> 24) & 255u);

    return lerp(lerp(w00, w10, local.x), lerp(w01, w11, local.x), local.y) / 255.0;
}

float3 biomeGrassTint(float3 weights) {
    return float3(1.0, 1.0, 1.0) + (JUNGLE_GRASS_TINT - 1.0) * weights.x + (DESERT_GRASS_TINT - 1.0) * weights.y + (COLD_GRASS_TINT - 1.0) * weights.z;
}

float3 tintGrass(float3 texel, uint textureId, float3 worldPos, float3 box, uint3 corners) {
    if (textureId != TEXTURE_GRASS && textureId != TEXTURE_DIRT_GRASS)
        return texel;

    float2 local = saturate((worldPos.xz - box.xy) / box.z);
    float3 weights = float3(
        bilinearCornerWeight(corners.x, local),
        bilinearCornerWeight(corners.y, local),
        bilinearCornerWeight(corners.z, local));
    float mask = 1.0;

    if (textureId == TEXTURE_DIRT_GRASS)
        mask = smoothstep(GRASS_GREEN_MIN, GRASS_GREEN_MAX, texel.g - max(texel.r, texel.b));

    return texel * lerp(float3(1.0, 1.0, 1.0), biomeGrassTint(weights), mask);
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_Target {
    if (!ditherVisible(vertIn.pos.xy, vertIn.dither))
        discard;

    uint textureId = vertIn.textureId & TEXTURE_MASK;

    if (vertIn.band != 0 && vertIn.step > 1.0) {
        float bandY = vertIn.bandY - BAND_EPSILON;
        float depthBelowTop = (floor(bandY) + 1.0 - bandY) * vertIn.step;

        if (depthBelowTop >= 1.0 + BAND_EPSILON * vertIn.step)
            textureId = vertIn.band - 1;
    }

    Sampler2DArray tex = textures[NonUniformResourceIndex(textureId)];
    float3 uv = float3(vertIn.fragTexCoord, 0.0);
    float4 texel = tex.Sample(uv);
    float detailFade = detailFadeAt(vertIn.worldPos);

    if (detailFade > 0.0)
        texel = lerp(texel, tex.SampleLevel(uv, MAX_MIP_LEVEL), detailFade);

    if (texel.a < 0.5)
        discard;

    texel.rgb = tintGrass(texel.rgb, textureId, vertIn.worldPos, vertIn.biomeBox, vertIn.biomeCorners);

    float4 color = float4(texel.rgb * lighting(vertIn.worldPos, vertIn.normal, vertIn.faceNormal, vertIn.ao), texel.a);

    if (vertIn.jitterSize > 1.0 && detailFade > 0.0) {
        int3 cell = int3(floor((vertIn.worldPos / VOXEL_SIZE - vertIn.faceNormal * JITTER_NUDGE) / vertIn.jitterSize));
        uint hash = hashCell(cell);
        float brightness = (float(hash & 255) / 255.0 * 2.0 - 1.0) * JITTER_BRIGHTNESS;
        float hue = (float((hash >> 8) & 255) / 255.0 * 2.0 - 1.0) * JITTER_HUE;

        color.rgb *= 1.0 + detailFade * float3(brightness + hue, brightness, brightness - hue);
    }

    float3 fogged = lerp(color.rgb, ubo.fogColor, fogAt(vertIn.worldPos));

    return float4(applyCloudFog(fogged, length(vertIn.worldPos - ubo.cameraPosition)), color.a);
}

[shader("fragment")]
float4 waterFragMain(WaterVSOutput vertIn) : SV_Target {
    if (!ditherVisible(vertIn.pos.xy, vertIn.dither))
        discard;

    Sampler2DArray tex = textures[NonUniformResourceIndex(vertIn.textureId & TEXTURE_MASK)];
    uint width;
    uint height;
    uint layers;
    uint levels;
    tex.GetDimensions(0, width, height, layers, levels);

    float frame = float(uint(ubo.time * WATER_FRAMES_PER_SECOND) % max(layers, 1u));
    float3 uv = float3(vertIn.fragTexCoord, frame);
    float shade = tex.Sample(uv).r;
    float detailFade = detailFadeAt(vertIn.worldPos);

    if (detailFade > 0.0)
        shade = lerp(shade, tex.SampleLevel(uv, MAX_MIP_LEVEL).r, detailFade);

    float3 toCamera = normalize(ubo.cameraPosition - vertIn.worldPos);
    float3 normal = vertIn.faceNormal;

    if (dot(normal, toCamera) < 0.0)
        normal = -normal;

    float3 albedo = WATER_TINT * lerp(1.0, shade / WATER_TEXTURE_BRIGHTNESS, WATER_TEXTURE_CONTRAST);
    float3 lit = albedo * lighting(vertIn.worldPos, normal, normal, 1.0);

    float facing = saturate(dot(normal, toCamera));
    float fresnel = WATER_FRESNEL_BASE + (1.0 - WATER_FRESNEL_BASE) * pow(1.0 - facing, WATER_FRESNEL_POWER);
    float3 reflected = reflect(-toCamera, normal);
    float3 sky = lerp(ubo.fogColor, ubo.zenithColor, sqrt(saturate(reflected.y)));

    if (ubo.underwater > 0.5)
        sky = ubo.fogColor;

    float reflection = fresnel * WATER_REFLECTION_STRENGTH;
    float3 color = lerp(lit, sky, reflection);
    float alpha = lerp(WATER_OPACITY, 1.0, saturate(pow(1.0 - facing, WATER_GRAZING_POWER) + reflection));

    float3 fogged = lerp(color, ubo.fogColor, fogAt(vertIn.worldPos));

    return float4(applyCloudFog(fogged, length(vertIn.worldPos - ubo.cameraPosition)), alpha);
}

[shader("fragment")]
float4 iceFragMain(WaterVSOutput vertIn) : SV_Target {
    if (!ditherVisible(vertIn.pos.xy, vertIn.dither))
        discard;

    Sampler2DArray tex = textures[NonUniformResourceIndex(vertIn.textureId & TEXTURE_MASK)];
    float3 uv = float3(vertIn.fragTexCoord, 0.0);
    float4 texel = tex.Sample(uv);
    float detailFade = detailFadeAt(vertIn.worldPos);

    if (detailFade > 0.0)
        texel = lerp(texel, tex.SampleLevel(uv, MAX_MIP_LEVEL), detailFade);

    float3 toCamera = normalize(ubo.cameraPosition - vertIn.worldPos);
    float3 normal = vertIn.faceNormal;

    if (dot(normal, toCamera) < 0.0)
        normal = -normal;

    float3 lit = texel.rgb * lighting(vertIn.worldPos, normal, normal, 1.0);
    float3 fogged = lerp(lit, ubo.fogColor, fogAt(vertIn.worldPos));

    return float4(applyCloudFog(fogged, length(vertIn.worldPos - ubo.cameraPosition)), texel.a);
}

[shader("vertex")]
ShadowVSOutput shadowVertMain(ChunkVSInput input) {
    ShadowVSOutput output;
    ChunkSurface surface = decodeChunk(input);

    output.pos = mul(push.model, float4(surface.worldPos, 1));
    output.worldPos = surface.worldPos;
    output.fragTexCoord = faceUv(surface.worldPos, surface.uvFace);
    output.textureId = input.textureId & TEXTURE_MASK;
    output.dither = input.dither;

    return output;
}

[shader("fragment")]
void shadowFragMain(ShadowVSOutput vertIn) {
    if (!ditherVisible(vertIn.pos.xy, vertIn.dither))
        discard;

    uint textureId = vertIn.textureId;

    if (textureId >= CUTOUT_MASK_BITS || ((ubo.cutoutTextureMask >> textureId) & 1u) == 0)
        return;

    Sampler2DArray tex = textures[NonUniformResourceIndex(textureId)];
    float distance = length(vertIn.worldPos.xz - ubo.cameraPosition.xz);
    float mip = max(log2(max(distance, 1.0) / SHADOW_ALPHA_MIP_DISTANCE), 0.0);
    float3 uv = float3(vertIn.fragTexCoord, 0.0);
    float alpha = lerp(tex.SampleLevel(uv, mip).a, tex.SampleLevel(uv, MAX_MIP_LEVEL).a, detailFadeAt(vertIn.worldPos));

    if (alpha < 0.5)
        discard;
}

float3 rotateStars(float3 direction, float angle) {
    float s = sin(angle);
    float c = cos(angle);

    return float3(direction.x * c - direction.y * s, direction.x * s + direction.y * c, direction.z);
}

float stars(float3 direction) {
    float3 rotated = rotateStars(direction, -ubo.starRotation);
    int3 cell = int3(floor(rotated * STAR_GRID));
    uint hash = hashCell(cell);

    if ((hash & 1023u) >= STAR_DENSITY)
        return 0.0;

    float3 jitter = float3((hash >> 10) & 255u, (hash >> 18) & 255u, (hash >> 4) & 63u) / float3(255.0, 255.0, 63.0) * 0.6 + 0.2;
    float3 star = normalize((float3(cell) + jitter) / STAR_GRID);
    float brightness = 0.4 + 0.6 * float((hash >> 26) & 63u) / 63.0;

    return smoothstep(STAR_SIZE, 0.0, length(rotated - star)) * brightness;
}

float3 skyDirection(float2 ndc) {
    float4 point = mul(ubo.skyMatrix, float4(ndc, 1.0, 1.0));
    return normalize(point.xyz / point.w);
}

[shader("vertex")]
SkyVSOutput skyVertMain(uint vertexId : SV_VertexID) {
    SkyVSOutput output;
    float2 ndc = float2(float((vertexId << 1) & 2), float(vertexId & 2)) * 2.0 - 1.0;

    output.pos = float4(ndc, 0.0, 1.0);
    output.ndc = ndc;

    return output;
}

[shader("fragment")]
float4 skyFragMain(SkyVSOutput vertIn) : SV_Target {
    if (ubo.underwater > 0.5)
        return float4(ubo.fogColor, 1.0);

    float3 direction = skyDirection(vertIn.ndc);
    float up = direction.y;
    float3 color = lerp(ubo.fogColor, ubo.zenithColor, sqrt(saturate(up)));

    float sunAbove = smoothstep(-0.05, 0.02, ubo.sunDirection.y);
    float sunAmount = max(dot(direction, ubo.sunDirection), 0.0);
    color += ubo.sunColor * pow(sunAmount, SUN_GLOW_POWER) * SUN_GLOW_STRENGTH * sunAbove;
    color = lerp(color, saturate(ubo.sunColor * 1.3), smoothstep(SUN_DISC_OUTER, SUN_DISC_INNER, sunAmount) * sunAbove);

    float moonAbove = smoothstep(-0.05, 0.02, ubo.moonDirection.y);
    float moonDisc = smoothstep(MOON_DISC_OUTER, MOON_DISC_INNER, dot(direction, ubo.moonDirection)) * moonAbove;
    color = lerp(color, max(color, MOON_COLOR * lerp(0.35, 1.0, ubo.starVisibility)), moonDisc);

    if (ubo.starVisibility > 0.0)
        color += stars(direction) * ubo.starVisibility * saturate(up * 6.0) * (1.0 - moonDisc);

    return float4(applyCloudFog(color, CLOUD_FAR), 1.0);
}

struct CloudMarch {
    int2 cell;
    float2 tNext;
    float t;
    float3 normal;
};

bool marchClouds(inout CloudMarch march, int2 cellStep, float2 tDelta, float tExit, bool leavingCloud, int maxSteps) {
    int2 cameraCell = cloudCameraCell();

    for (int i = 0; i < maxSteps; i++) {
        bool filled = cloudFilled(cameraCell + march.cell);

        if (leavingCloud) {
            leavingCloud = filled;
        } else if (filled) {
            return true;
        }

        if (march.tNext.x < march.tNext.y) {
            march.t = march.tNext.x;
            march.tNext.x += tDelta.x;
            march.cell.x += cellStep.x;
            march.normal = float3(-float(cellStep.x), 0.0, 0.0);
        } else {
            march.t = march.tNext.y;
            march.tNext.y += tDelta.y;
            march.cell.y += cellStep.y;
            march.normal = float3(0.0, 0.0, -float(cellStep.y));
        }

        if (march.t >= tExit)
            return false;
    }

    return false;
}

float4 cloudHitColor(float t, float3 normal, float3 direction, float tEnter, float stepReach) {
    float fog = fogAtOffset(direction * t);
    float capFade = smoothstep(CLOUD_CAP_FADE_START, 1.0, (t - tEnter) / stepReach);
    float3 color = applyCloudFog(lerp(cloudShade(normal), ubo.fogColor, fog), t);

    return float4(color, CLOUD_OPACITY * (1.0 - fog) * (1.0 - capFade));
}

[shader("fragment")]
CloudOutput cloudFragMain(SkyVSOutput vertIn) {
    float3 direction = skyDirection(vertIn.ndc);
    float cameraY = ubo.cameraPosition.y;
    bool insideSlab = cameraY >= ubo.cloudBottom && cameraY < ubo.cloudTop;
    float tEnter = 0.0;
    float tExit = CLOUD_FAR;

    if (abs(direction.y) >= CLOUD_RAY_EPSILON) {
        float tBottom = (ubo.cloudBottom - cameraY) / direction.y;
        float tTop = (ubo.cloudTop - cameraY) / direction.y;

        tEnter = max(min(tBottom, tTop), 0.0);
        tExit = max(tBottom, tTop);
    } else if (!insideSlab) {
        discard;
    }

    tExit = min(tExit, ubo.fogEnd / max(length(direction.xz), CLOUD_RAY_EPSILON));

    if (tEnter >= tExit)
        discard;

    float2 grid = cloudGridOffset(direction.xz * tEnter);
    float2 cellCorner = floor(grid);
    int2 cell = int2(cellCorner);
    int2 cellStep = int2(direction.x >= 0.0 ? 1 : -1, direction.z >= 0.0 ? 1 : -1);
    float2 axisSpeed = abs(direction.xz) / CLOUD_CELL_SIZE;
    float2 tDelta = float2(
        axisSpeed.x > CLOUD_RAY_EPSILON ? 1.0 / axisSpeed.x : CLOUD_FAR,
        axisSpeed.y > CLOUD_RAY_EPSILON ? 1.0 / axisSpeed.y : CLOUD_FAR);
    float2 toBoundary = float2(
        cellStep.x > 0 ? cellCorner.x + 1.0 - grid.x : grid.x - cellCorner.x,
        cellStep.y > 0 ? cellCorner.y + 1.0 - grid.y : grid.y - cellCorner.y);
    float2 tNext = tEnter + toBoundary * tDelta;
    CloudMarch front;
    front.cell = cell;
    front.tNext = tNext;
    front.t = tEnter;
    front.normal = float3(0.0, direction.y > 0.0 ? -1.0 : 1.0, 0.0);

    if (!marchClouds(front, cellStep, tDelta, tExit, insideSlab, CLOUD_MAX_STEPS))
        discard;

    float stepReach = float(CLOUD_MAX_STEPS - 1) * CLOUD_CELL_SIZE / max(abs(direction.x) + abs(direction.z), CLOUD_RAY_EPSILON);
    float3 offset = direction * front.t;
    float4 color = cloudHitColor(front.t, front.normal, direction, tEnter, stepReach);
    float4 viewPos = mul(ubo.view, float4(offset, 0.0));
    float4 clip = mul(ubo.proj, float4(viewPos.xyz, 1.0));

    CloudOutput output;
    output.color = color;
    output.depth = saturate(clip.z / clip.w);

    return output;
}
