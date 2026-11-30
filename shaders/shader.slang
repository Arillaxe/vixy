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
    uint forestTextureId;
};
ConstantBuffer<UniformBuffer> ubo;

struct VSOutput {
    float4 pos : SV_Position;
    float2 fragTexCoord;
    float4 color;
    float3 worldPos;
    float bandY;
    float forest;
    float canopyLight;
    nointerpolation uint32_t textureId;
    nointerpolation uint32_t face;
    nointerpolation float step;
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
static const uint IMPOSTOR_FACE = 7;
static const uint IMPOSTOR_U_BIT = 1u << 5;
static const uint IMPOSTOR_V_BIT = 1u << 6;
static const uint IMPOSTOR_PLANE_BIT = 1u << 7;
static const uint JITTER_X_SHIFT = 18;
static const uint JITTER_Z_SHIFT = 24;
static const float JITTER_MAX = 63.0;
static const float IMPOSTOR_BASE_STEP = 8.0;
static const float IMPOSTOR_WIDTH = 6.0;
static const float IMPOSTOR_HEIGHT = 9.0;
static const float IMPOSTOR_JITTER_MIN = 0.15;
static const float IMPOSTOR_JITTER_RANGE = 0.7;
static const float IMPOSTOR_SPIN = 0.37;
static const float HEIGHT_SCALE = 64.0;
static const float HEIGHT_OFFSET = 256.0;
static const float TINT_MAX = 31.0;

float faceLight(float3 normal) {
    return max(dot(normal, sunDir), 0.2);
}

float canopyLight(float3 worldPos) {
    float3 offset = ubo.cameraPosition - worldPos;
    float3 toCamera = offset / max(length(offset), 1e-3);
    float3 weight = abs(toCamera);
    float3 light = float3(faceLight(float3(sign(toCamera.x), 0, 0)), faceLight(float3(0, sign(toCamera.y), 0)), faceLight(float3(0, 0, sign(toCamera.z))));

    return dot(weight, light) / max(weight.x + weight.y + weight.z, 1e-3);
}

static const float3 faceNormals[8] = {
    float3(1, 0, 0),
    float3(-1, 0, 0),
    float3(0, 1, 0),
    float3(0, -1, 0),
    float3(0, 0, 1),
    float3(0, 0, -1),
    float3(0, 1, 0),
    float3(0, 1, 0),
};

[shader("vertex")]
VSOutput vertMain(ChunkVSInput input) {
    VSOutput output;

    uint data = input.data;
    float3 local = float3(data & 31, (data >> 5) & 31, (data >> 10) & 31);
    uint face = (data >> 15) & 7;
    float3 normal = faceNormals[face];

    if ((data & SMOOTH_NORMAL_BIT) != 0) {
        float nx = float((data >> NORMAL_X_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
        float nz = float((data >> NORMAL_Z_SHIFT) & NORMAL_MASK) / NORMAL_MAX * 2.0 - 1.0;
        normal = normalize(float3(nx, sqrt(max(1.0 - nx * nx - nz * nz, 0.0)), nz));
    }

    float3 worldPos = input.originScale.xyz + local * input.originScale.w;
    float forest = 0.0;

    if (face == HEIGHTFIELD_FACE) {
        worldPos.y = (float(input.textureId >> BAND_TEXTURE_SHIFT) / HEIGHT_SCALE - HEIGHT_OFFSET) * VOXEL_SIZE;
        forest = local.y / TINT_MAX;
    }

    float2 impostorUv = float2(0.0, 0.0);
    float canopy = 0.0;

    if (face == IMPOSTOR_FACE) {
        float step = input.originScale.w / VOXEL_SIZE;
        float cluster = max(1.0, step / IMPOSTOR_BASE_STEP);
        float width = IMPOSTOR_WIDTH * cluster * VOXEL_SIZE;
        float height = IMPOSTOR_HEIGHT * (0.75 + 0.25 * cluster) * VOXEL_SIZE;
        float jitterX = float((data >> JITTER_X_SHIFT) & 63) / JITTER_MAX;
        float jitterZ = float((data >> JITTER_Z_SHIFT) & 63) / JITTER_MAX;
        float u = (data & IMPOSTOR_U_BIT) != 0 ? 1.0 : 0.0;
        float v = (data & IMPOSTOR_V_BIT) != 0 ? 1.0 : 0.0;
        float angle = (jitterX + jitterZ) * IMPOSTOR_SPIN * 6.2831853;
        float2 axis = float2(cos(angle), sin(angle));

        if ((data & IMPOSTOR_PLANE_BIT) != 0)
            axis = float2(-axis.y, axis.x);

        float2 center = input.originScale.xz + (float2(local.x, local.z) + IMPOSTOR_JITTER_MIN + IMPOSTOR_JITTER_RANGE * float2(jitterX, jitterZ)) * input.originScale.w;
        float ground = (float(input.textureId >> BAND_TEXTURE_SHIFT) / HEIGHT_SCALE - HEIGHT_OFFSET) * VOXEL_SIZE;

        worldPos = float3(center.x + (u - 0.5) * width * axis.x, ground + v * height, center.y + (u - 0.5) * width * axis.y);
        impostorUv = float2(u, 1.0 - v);
        canopy = canopyLight(float3(center.x, ground + 0.5 * height, center.y));
    }
    float3 voxel = worldPos / VOXEL_SIZE;
    float2 uv;
    uint uvFace = face;

    if (face == HEIGHTFIELD_FACE && abs(normal.y) < 0.5)
        uvFace = abs(normal.x) > abs(normal.z) ? (normal.x > 0.0 ? 0 : 1) : (normal.z > 0.0 ? 4 : 5);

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

    if (face == IMPOSTOR_FACE)
        uv = impostorUv;

    output.pos = mul(ubo.proj, mul(ubo.view, float4(worldPos, 1)));
    output.worldPos = worldPos;
    output.fragTexCoord = uv;
    if (face == HEIGHTFIELD_FACE)
        canopy = canopyLight(worldPos);

    output.color = face == IMPOSTOR_FACE ? canopy : faceLight(normal);
    output.textureId = input.textureId;
    output.bandY = local.y;
    output.forest = forest;
    output.canopyLight = canopy;
    output.face = face;
    output.step = input.originScale.w / VOXEL_SIZE;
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
    output.bandY = 0.0;
    output.forest = 0.0;
    output.canopyLight = 0.0;
    output.face = 2;
    output.step = 1.0;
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
    uint bandTexture = vertIn.textureId >> BAND_TEXTURE_SHIFT;

    if (bandTexture != 0 && vertIn.step > 1.0 && vertIn.face != 2 && vertIn.face != 3 && vertIn.face < HEIGHTFIELD_FACE) {
        float bandY = vertIn.bandY - BAND_EPSILON;
        float depthBelowTop = (floor(bandY) + 1.0 - bandY) * vertIn.step;

        if (depthBelowTop >= 1.0 + BAND_EPSILON * vertIn.step)
            textureId = bandTexture - 1;
    }

    Sampler2D tex = textures[NonUniformResourceIndex(textureId)];
    float distance = length(vertIn.worldPos.xz - ubo.cameraPosition.xz);
    float4 texel = tex.Sample(vertIn.fragTexCoord);
    float detailFade = smoothstep(ubo.detailFadeStart, ubo.detailFadeEnd, distance);

    Sampler2D forestTex = textures[NonUniformResourceIndex(ubo.forestTextureId)];

    if (vertIn.face == IMPOSTOR_FACE)
        texel.rgb = lerp(texel.rgb, forestTex.SampleLevel(vertIn.fragTexCoord, MAX_MIP_LEVEL).rgb, detailFade);
    else if (detailFade > 0.0)
        texel = lerp(texel, tex.SampleLevel(vertIn.fragTexCoord, MAX_MIP_LEVEL), detailFade);

    if (texel.a < 0.5)
        discard;

    float4 color = texel * vertIn.color;

    if (vertIn.forest > 0.0) {
        float3 canopy = forestTex.SampleLevel(vertIn.fragTexCoord, MAX_MIP_LEVEL).rgb * vertIn.canopyLight;
        color.rgb = lerp(color.rgb, canopy, vertIn.forest);
    }
    float fog = smoothstep(ubo.fogStart, ubo.fogEnd, distance);

    return float4(lerp(color.rgb, ubo.fogColor, fog), color.a);
}
