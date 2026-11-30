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
    float padding0;
    float padding1;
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

struct PushConstants {
    float4x4 model;
};
[[vk::push_constant]]
PushConstants push;

static const float VOXEL_SIZE = 10.0;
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

float fogAt(float3 worldPos) {
    float3 offset = worldPos - ubo.cameraPosition;
    float distance = ubo.underwater > 0.5 ? length(offset) : length(offset.xz);

    return smoothstep(ubo.fogStart, ubo.fogEnd, distance);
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
        direct *= shadowFactor(worldPos, faceNormal);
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

    return output;
}

[shader("vertex")]
WaterVSOutput waterVertMain(ChunkVSInput input) {
    WaterVSOutput output;
    ChunkSurface surface = decodeChunk(input);

    output.pos = mul(ubo.proj, mul(ubo.view, float4(surface.worldPos, 1)));
    output.worldPos = surface.worldPos;
    output.fragTexCoord = faceUv(surface.worldPos, surface.uvFace);
    output.faceNormal = faceNormals[surface.uvFace];
    output.textureId = input.textureId;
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
    output.normal = input.normal;
    output.ao = 1.0;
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

    float4 color = float4(texel.rgb * lighting(vertIn.worldPos, vertIn.normal, vertIn.faceNormal, vertIn.ao), texel.a);

    if (vertIn.jitterSize > 1.0 && detailFade > 0.0) {
        int3 cell = int3(floor((vertIn.worldPos / VOXEL_SIZE - vertIn.faceNormal * JITTER_NUDGE) / vertIn.jitterSize));
        uint hash = hashCell(cell);
        float brightness = (float(hash & 255) / 255.0 * 2.0 - 1.0) * JITTER_BRIGHTNESS;
        float hue = (float((hash >> 8) & 255) / 255.0 * 2.0 - 1.0) * JITTER_HUE;

        color.rgb *= 1.0 + detailFade * float3(brightness + hue, brightness, brightness - hue);
    }

    return float4(lerp(color.rgb, ubo.fogColor, fogAt(vertIn.worldPos)), color.a);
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

    return float4(lerp(color, ubo.fogColor, fogAt(vertIn.worldPos)), alpha);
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

    float4 point = mul(ubo.skyMatrix, float4(vertIn.ndc, 1.0, 1.0));
    float3 direction = normalize(point.xyz / point.w);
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

    return float4(color, 1.0);
}
