static const uint MAX_PYRAMID_LEVELS = 16;

struct PyramidPushConstants {
    uint2 srcSize;
    uint2 dstSize;
    uint level;
    uint sampleCount;
};
[[vk::push_constant]]
PyramidPushConstants push;

[[vk::binding(0, 0)]] Texture2DMS<float> depth;
[[vk::binding(1, 0)]] Texture2D<float> pyramid;
[[vk::binding(2, 0)]] [[vk::image_format("r32f")]] RWTexture2D<float> levels[MAX_PYRAMID_LEVELS];

[shader("compute")]
[numthreads(8, 8, 1)]
void pyramidMain(uint3 threadId : SV_DispatchThreadID) {
    uint2 texel = threadId.xy;

    if (texel.x >= push.dstSize.x || texel.y >= push.dstSize.y)
        return;

    if (push.level == 0) {
        float minDepth = depth.Load(int2(texel), 0);

        for (uint s = 1; s < push.sampleCount; s++)
            minDepth = min(minDepth, depth.Load(int2(texel), int(s)));

        levels[0][texel] = minDepth;
        return;
    }

    uint2 first = texel * 2;
    uint2 last = first + 1;

    if (texel.x == push.dstSize.x - 1)
        last.x = push.srcSize.x - 1;

    if (texel.y == push.dstSize.y - 1)
        last.y = push.srcSize.y - 1;

    last = min(last, push.srcSize - 1);

    float minDepth = 1.0;

    for (uint y = first.y; y <= last.y; y++)
        for (uint x = first.x; x <= last.x; x++)
            minDepth = min(minDepth, pyramid.Load(int3(int(x), int(y), int(push.level - 1))));

    levels[push.level][texel] = minDepth;
}
