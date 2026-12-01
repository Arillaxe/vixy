static const uint FACE_COUNT = 6;
static const uint MAX_DRAWS_PER_CHUNK = FACE_COUNT / 2;
static const float CHUNK_SIZE = 16.0;
static const uint MODE_CAMERA = 0;
static const uint MODE_DIRECTIONAL = 1;
static const uint MODE_WATER = 2;

struct ChunkCullData {
    float4 originScale;
    uint firstIndex;
    int vertexOffset;
    uint faceIndexCounts[FACE_COUNT];
    float minY;
    float maxY;
    float dither;
    uint waterIndexCount;
    uint biomeJungle;
    uint biomeDesert;
    uint biomeCold;
    uint padding;
};

struct ChunkInstance {
    float4 originScale;
    float dither;
    uint biomeJungle;
    uint biomeDesert;
    uint biomeCold;
};

struct DrawCommand {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

struct CullPushConstants {
    float4 planes[6];
    float3 viewPoint;
    uint mode;
    uint slotCount;
    uint outputBase;
    uint countIndex;
    uint maxDraws;
};
[[vk::push_constant]]
CullPushConstants push;

[[vk::binding(0, 0)]] StructuredBuffer<ChunkCullData> chunks;
[[vk::binding(1, 0)]] RWStructuredBuffer<DrawCommand> commands;
[[vk::binding(2, 0)]] RWStructuredBuffer<ChunkInstance> instances;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> counts;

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

bool isFaceGroupVisible(uint face, float3 aabbMin, float3 aabbMax) {
    uint axis = face / 2;

    if (push.mode == MODE_DIRECTIONAL)
        return face % 2 == 0 ? push.viewPoint[axis] > 0.0 : push.viewPoint[axis] < 0.0;

    if (face % 2 == 0)
        return push.viewPoint[axis] > aabbMin[axis];

    return push.viewPoint[axis] < aabbMax[axis];
}

[shader("compute")]
[numthreads(64, 1, 1)]
void cullMain(uint3 threadId : SV_DispatchThreadID) {
    uint slot = threadId.x;

    if (slot >= push.slotCount)
        return;

    ChunkCullData chunk = chunks[slot];

    float3 aabbMin = chunk.originScale.xyz;
    float3 aabbMax = aabbMin + CHUNK_SIZE * chunk.originScale.w;
    float3 boundsMin = float3(aabbMin.x, chunk.minY, aabbMin.z);
    float3 boundsMax = float3(aabbMax.x, chunk.maxY, aabbMax.z);

    if (!isVisible(boundsMin, boundsMax))
        return;

    if (push.mode == MODE_WATER) {
        if (chunk.waterIndexCount == 0)
            return;

        uint waterFirst = chunk.firstIndex;

        for (uint face = 0; face < FACE_COUNT; face++)
            waterFirst += chunk.faceIndexCounts[face];

        uint waterDraw;
        InterlockedAdd(counts[push.countIndex], 1, waterDraw);

        if (waterDraw >= push.maxDraws)
            return;

        uint waterOutput = push.outputBase + waterDraw;

        ChunkInstance waterInstance;
        waterInstance.originScale = chunk.originScale;
        waterInstance.dither = chunk.dither;
        waterInstance.biomeJungle = chunk.biomeJungle;
        waterInstance.biomeDesert = chunk.biomeDesert;
        waterInstance.biomeCold = chunk.biomeCold;
        instances[waterOutput] = waterInstance;

        DrawCommand waterCommand;
        waterCommand.indexCount = chunk.waterIndexCount;
        waterCommand.instanceCount = 1;
        waterCommand.firstIndex = waterFirst;
        waterCommand.vertexOffset = chunk.vertexOffset;
        waterCommand.firstInstance = waterOutput;
        commands[waterOutput] = waterCommand;
        return;
    }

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

    for (uint run = 0; run < runTotal; run++) {
        uint drawId = drawBase + run;

        if (drawId >= push.maxDraws)
            return;

        uint outputId = push.outputBase + drawId;

        ChunkInstance instance;
        instance.originScale = chunk.originScale;
        instance.dither = chunk.dither;
        instance.biomeJungle = chunk.biomeJungle;
        instance.biomeDesert = chunk.biomeDesert;
        instance.biomeCold = chunk.biomeCold;
        instances[outputId] = instance;

        DrawCommand command;
        command.indexCount = runCount[run];
        command.instanceCount = 1;
        command.firstIndex = runFirst[run];
        command.vertexOffset = chunk.vertexOffset;
        command.firstInstance = outputId;
        commands[outputId] = command;
    }
}
