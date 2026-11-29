static const uint FACE_COUNT = 6;
static const uint MAX_DRAWS_PER_CHUNK = FACE_COUNT / 2;

struct ChunkCullData {
    float4 originScale;
    uint firstIndex;
    int vertexOffset;
    uint faceIndexCounts[FACE_COUNT];
    uint flags;
    uint padding[3];
};

static const uint CHUNK_SKIP_OCCLUSION = 1;
static const float DEPTH_EPSILON = 0.0001;

struct DrawCommand {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

struct CullPushConstants {
    float4 planes[6];
    float3 cameraPosition;
    float chunkExtent;
    uint slotCount;
    uint outputBase;
    uint countIndex;
    uint maxDraws;
};
[[vk::push_constant]]
CullPushConstants push;

struct OcclusionData {
    float4x4 viewProjection;
    uint2 pyramidSize;
    uint mipCount;
    uint enabled;
    float nearPlane;
};

[[vk::binding(0, 0)]] RWStructuredBuffer<ChunkCullData> chunks;
[[vk::binding(1, 0)]] RWStructuredBuffer<DrawCommand> commands;
[[vk::binding(2, 0)]] RWStructuredBuffer<float4> instances;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> counts;
[[vk::binding(4, 0)]] ConstantBuffer<OcclusionData> occlusion;
[[vk::binding(5, 0)]] Texture2D<float> pyramid;

bool isVisible(float3 aabbMin, float3 aabbMax) {
    for (uint i = 0; i < 6; i++) {
        float3 normal = push.planes[i].xyz;
        float3 p = float3(
            normal.x >= 0.0 ? aabbMax.x : aabbMin.x,
            normal.y >= 0.0 ? aabbMax.y : aabbMin.y,
            normal.z >= 0.0 ? aabbMax.z : aabbMin.z);

        if (dot(normal, p) + push.planes[i].w < 0.0)
            return false;
    }

    return true;
}

bool isOccluded(float3 aabbMin, float3 aabbMax) {
    if (occlusion.enabled == 0)
        return false;

    float2 uvMin = float2(1.0, 1.0);
    float2 uvMax = float2(0.0, 0.0);
    float nearestDepth = 0.0;

    for (uint i = 0; i < 8; i++) {
        float3 corner = float3(
            (i & 1) != 0 ? aabbMax.x : aabbMin.x,
            (i & 2) != 0 ? aabbMax.y : aabbMin.y,
            (i & 4) != 0 ? aabbMax.z : aabbMin.z);
        float4 clip = mul(occlusion.viewProjection, float4(corner, 1.0));

        if (clip.w < occlusion.nearPlane)
            return false;

        float3 ndc = clip.xyz / clip.w;
        float2 uv = ndc.xy * 0.5 + 0.5;

        uvMin = min(uvMin, uv);
        uvMax = max(uvMax, uv);
        nearestDepth = max(nearestDepth, ndc.z);
    }

    if (any(uvMin < 0.0) || any(uvMax > 1.0))
        return false;

    int2 size = int2(occlusion.pyramidSize);
    int2 pixelMin = min(int2(uvMin * float2(size)), size - 1);
    int2 pixelMax = min(int2(uvMax * float2(size)), size - 1);
    int span = max(pixelMax.x - pixelMin.x, pixelMax.y - pixelMin.y);
    uint level = span > 1 ? uint(firstbithigh(uint(span))) : 0;
    int2 texelMin;
    int2 texelMax;

    for (; level < occlusion.mipCount; level++) {
        int2 levelSize = max(size >> level, int2(1, 1));
        texelMin = min(pixelMin >> level, levelSize - 1);
        texelMax = min(pixelMax >> level, levelSize - 1);

        if (texelMax.x - texelMin.x <= 1 && texelMax.y - texelMin.y <= 1)
            break;
    }

    if (level >= occlusion.mipCount)
        return false;

    int mip = int(level);
    float farthestDepth = min(
        min(pyramid.Load(int3(texelMin.x, texelMin.y, mip)), pyramid.Load(int3(texelMax.x, texelMin.y, mip))),
        min(pyramid.Load(int3(texelMin.x, texelMax.y, mip)), pyramid.Load(int3(texelMax.x, texelMax.y, mip))));

    return nearestDepth * (1.0 + DEPTH_EPSILON) < farthestDepth;
}

bool isFaceGroupVisible(uint face, float3 aabbMin, float3 aabbMax) {
    uint axis = face / 2;

    if (face % 2 == 0)
        return push.cameraPosition[axis] > aabbMin[axis];

    return push.cameraPosition[axis] < aabbMax[axis];
}

[shader("compute")]
[numthreads(64, 1, 1)]
void cullMain(uint3 threadId : SV_DispatchThreadID) {
    uint slot = threadId.x;

    if (slot >= push.slotCount)
        return;

    ChunkCullData chunk = chunks[slot];

    float3 aabbMin = chunk.originScale.xyz;
    float3 aabbMax = aabbMin + push.chunkExtent;

    if (!isVisible(aabbMin, aabbMax))
        return;

    bool skipOcclusion = (chunk.flags & CHUNK_SKIP_OCCLUSION) != 0;

    if (!skipOcclusion && isOccluded(aabbMin, aabbMax))
        return;

    uint runFirst[MAX_DRAWS_PER_CHUNK];
    uint runCount[MAX_DRAWS_PER_CHUNK];
    uint runTotal = 0;
    bool inRun = false;
    uint offset = chunk.firstIndex;

    for (uint face = 0; face < FACE_COUNT; face++) {
        uint count = chunk.faceIndexCounts[face];

        if (count == 0)
            continue;

        if (!isFaceGroupVisible(face, aabbMin, aabbMax)) {
            inRun = false;
            offset += count;
            continue;
        }

        if (!inRun) {
            runFirst[runTotal] = offset;
            runCount[runTotal] = 0;
            runTotal++;
            inRun = true;
        }

        runCount[runTotal - 1] += count;
        offset += count;
    }

    if (runTotal == 0)
        return;

    uint drawBase;
    InterlockedAdd(counts[push.countIndex], runTotal, drawBase);

    if (skipOcclusion && drawBase < push.maxDraws)
        chunks[slot].flags = chunk.flags & ~CHUNK_SKIP_OCCLUSION;

    for (uint run = 0; run < runTotal; run++) {
        uint drawId = drawBase + run;

        if (drawId >= push.maxDraws)
            return;

        uint outputId = push.outputBase + drawId;

        instances[outputId] = chunk.originScale;

        DrawCommand command;
        command.indexCount = runCount[run];
        command.instanceCount = 1;
        command.firstIndex = runFirst[run];
        command.vertexOffset = chunk.vertexOffset;
        command.firstInstance = outputId;
        commands[outputId] = command;
    }
}
