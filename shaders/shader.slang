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
};

struct UniformBuffer {
    float4x4 view;
    float4x4 proj;
    float3 cameraPosition;
    float deltaTime;
    float3 fogColor;
    float fogStart;
    float fogEnd;
    float detailFadeStart;
    float detailFadeEnd;
};
ConstantBuffer<UniformBuffer> ubo;

struct VSOutput {
    float4 pos : SV_Position;
    float2 fragTexCoord;
    float4 color;
    float3 worldPos;
    nointerpolation float3 faceNormal;
    float bandY;
    nointerpolation uint32_t textureId;
    nointerpolation uint32_t band;
    nointerpolation float step;
    nointerpolation float jitterSize;
    nointerpolation float dither;
};

struct PushConstants {
    float4x4 model;
};
[[vk::push_constant]]
PushConstants push;

uniform Sampler2D textures[4096];

static float3 sunDir = normalize(float3(0.5, 1.0, 0.3));

static const float VOXEL_SIZE = 10.0;
static const uint SMOOTH_NORMAL_BIT = 1u << 18;
static const uint NORMAL_X_SHIFT = 19;
static const uint NORMAL_Z_SHIFT = 25;
static const uint NORMAL_MASK = 63;
static const float NORMAL_MAX = 62.0;
static const float BAND_EPSILON = 0.001;
static const uint TEXTURE_MASK = 0xffff;
static const uint BAND_TEXTURE_SHIFT = 16;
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
static const float HEIGHT_SCALE = 64.0;
static const float HEIGHT_OFFSET = 256.0;
static const float JITTER_NUDGE = 0.05;
static const float JITTER_BRIGHTNESS = 0.08;
static const float JITTER_HUE = 0.03;

float faceLight(float3 normal) {
    return max(dot(normal, sunDir), 0.2);
}

float unpackHeight(uint textureId) {
    return float(textureId >> BAND_TEXTURE_SHIFT) / HEIGHT_SCALE - HEIGHT_OFFSET;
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

[shader("vertex")]
VSOutput vertMain(ChunkVSInput input) {
    VSOutput output;

    uint data = input.data;
    uint face = (data >> FACE_SHIFT) & 7;
    float scale = input.originScale.w;
    float step = scale / VOXEL_SIZE;
    float3 worldPos;
    float3 normal;
    uint uvFace;
    uint band = 0;
    float bandY = 0.0;
    float bandStep = step;
    float jitterSize = step;

    if (face == HEIGHTFIELD_FACE) {
        uint direction = (data >> HEIGHTFIELD_DIRECTION_SHIFT) & DIRECTION_MASK;
        float width = float(1u << (data >> HEIGHTFIELD_WIDTH_SHIFT));
        float2 corner = float2(data & HEIGHTFIELD_X_MASK, (data >> HEIGHTFIELD_Z_SHIFT) & HEIGHTFIELD_X_MASK);
        float height = unpackHeight(input.textureId);

        worldPos = float3(input.originScale.x + corner.x * width * VOXEL_SIZE, height * VOXEL_SIZE, input.originScale.z + corner.y * width * VOXEL_SIZE);
        normal = faceNormals[direction];
        uvFace = direction;
        band = (data >> HEIGHTFIELD_BAND_SHIFT) & HEIGHTFIELD_BAND_MASK;
        bandY = height / width;
        bandStep = width;
        jitterSize = width;
    } else if (face == BOX_FACE) {
        uint direction = (data >> BOX_DIRECTION_SHIFT) & DIRECTION_MASK;
        float2 corner = float2(data & BOX_X_MASK, (data >> BOX_Z_SHIFT) & BOX_X_MASK);

        worldPos = float3(input.originScale.x + corner.x * VOXEL_SIZE, unpackHeight(input.textureId) * VOXEL_SIZE, input.originScale.z + corner.y * VOXEL_SIZE);
        normal = faceNormals[direction];
        uvFace = direction;
        jitterSize = step * 0.5;
    } else {
        float3 local = float3(data & 31, (data >> 5) & 31, (data >> 10) & 31);

        normal = faceNormals[face];

        if ((data & SMOOTH_NORMAL_BIT) != 0) {
            float nx = float((data >> NORMAL_X_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
            float nz = float((data >> NORMAL_Z_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
            normal = normalize(float3(nx, sqrt(max(1.0 - nx * nx - nz * nz, 0.0)), nz));
        }

        worldPos = input.originScale.xyz + local * scale;
        uvFace = face;
        bandY = local.y;

        if (step > 1.0 && face != 2 && face != 3)
            band = input.textureId >> BAND_TEXTURE_SHIFT;
    }

    float3 voxel = worldPos / VOXEL_SIZE;
    float2 uv;

    if (uvFace == 0)
        uv = float2(-voxel.z, -voxel.y);
    else if (uvFace == 1)
        uv = float2(voxel.z, -voxel.y);
    else if (uvFace == 4)
        uv = float2(voxel.x, -voxel.y);
    else if (uvFace == 5)
        uv = float2(-voxel.x, -voxel.y);
    else
        uv = voxel.xz;

    output.pos = mul(ubo.proj, mul(ubo.view, float4(worldPos, 1)));
    output.worldPos = worldPos;
    output.fragTexCoord = uv;
    output.color = faceLight(normal);
    output.faceNormal = faceNormals[uvFace];
    output.bandY = bandY;
    output.textureId = input.textureId;
    output.band = band;
    output.step = bandStep;
    output.jitterSize = jitterSize;
    output.dither = input.dither;

    return output;
}

[shader("vertex")]
VSOutput entityVertMain(VSInput input) {
    VSOutput output;

    float4 worldPos = mul(push.model, float4(input.inPosition, 1));

    output.pos = mul(ubo.proj, mul(ubo.view, worldPos));
    output.worldPos = worldPos.xyz;
    output.fragTexCoord = input.inTexCoord;
    output.color = faceLight(input.normal);
    output.textureId = input.textureId;
    output.faceNormal = input.normal;
    output.bandY = 0.0;
    output.band = 0;
    output.step = 1.0;
    output.jitterSize = 0.0;
    output.dither = 1.0;

    return output;
}

[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_Target {
    float noise = frac(52.9829189 * frac(dot(vertIn.pos.xy, float2(0.06711056, 0.00583715))));
    bool ditherVisible = vertIn.dither >= 0.0 ? noise < vertIn.dither : noise >= vertIn.dither + 1.0;

    if (!ditherVisible)
        discard;

    uint textureId = vertIn.textureId & TEXTURE_MASK;

    if (vertIn.band != 0 && vertIn.step > 1.0) {
        float bandY = vertIn.bandY - BAND_EPSILON;
        float depthBelowTop = (floor(bandY) + 1.0 - bandY) * vertIn.step;

        if (depthBelowTop >= 1.0 + BAND_EPSILON * vertIn.step)
            textureId = vertIn.band - 1;
    }

    Sampler2D tex = textures[NonUniformResourceIndex(textureId)];
    float distance = length(vertIn.worldPos.xz - ubo.cameraPosition.xz);
    float4 texel = tex.Sample(vertIn.fragTexCoord);
    float detailFade = smoothstep(ubo.detailFadeStart, ubo.detailFadeEnd, distance);

    if (detailFade > 0.0)
        texel = lerp(texel, tex.SampleLevel(vertIn.fragTexCoord, MAX_MIP_LEVEL), detailFade);

    if (texel.a < 0.5)
        discard;

    float4 color = texel * vertIn.color;

    if (vertIn.jitterSize > 1.0 && detailFade > 0.0) {
        int3 cell = int3(floor((vertIn.worldPos / VOXEL_SIZE - vertIn.faceNormal * JITTER_NUDGE) / vertIn.jitterSize));
        uint hash = hashCell(cell);
        float brightness = (float(hash & 255) / 255.0 * 2.0 - 1.0) * JITTER_BRIGHTNESS;
        float hue = (float((hash >> 8) & 255) / 255.0 * 2.0 - 1.0) * JITTER_HUE;

        color.rgb *= 1.0 + detailFade * float3(brightness + hue, brightness, brightness - hue);
    }

    float fog = smoothstep(ubo.fogStart, ubo.fogEnd, distance);

    return float4(lerp(color.rgb, ubo.fogColor, fog), color.a);
}
