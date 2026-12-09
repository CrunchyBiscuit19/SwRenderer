#include <Renderer/SwHelper.h>
#include <Renderer/SwRenderer.h>
#include <Renderer/SwStagingRing.h>
#include <Resource/SwSampler.h>
#include <Resource/SwShader.h>
#include <Scene/SwScene.h>
#include <System/SwLighting.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

SwDescriptorLayout SwLighting::Resources::sShadowsConsumeDescriptorLayout{};

void SwLighting::Resources::init() {
    sShadowsConsumeDescriptorLayout = SwRenderer::sRendererContext.mDescriptorAllocator->createDescriptorLayout(
        "ShadowsConsumeDescriptorLayout",
        {
            {0, vk::DescriptorType::eSampledImage, 1},
            {1, vk::DescriptorType::eSampledImage, 1},
            {2, vk::DescriptorType::eSampledImage, 1},
            {3, vk::DescriptorType::eSampler, 1},
        },
        vk::ShaderStageFlagBits::eFragment
    );
}

void SwLighting::Resources::cleanup() { sShadowsConsumeDescriptorLayout.destroy(); }

SwLighting::System::System(SwScene& scene) : SwSystem(scene) {}

void SwLighting::System::regenerateShadowsRcs(
    vk::DeviceSize opaqueRcsOffset, vk::DeviceSize opaqueRcsBytes, vk::DeviceSize maskRcsOffset, vk::DeviceSize maskRcsBytes
) {
    mNumOpaqueRcsPerShadowView = static_cast<std::uint32_t>(opaqueRcsBytes / sizeof(SwRenderCommand));
    mNumMaskRcsPerShadowView = static_cast<std::uint32_t>(maskRcsBytes / sizeof(SwRenderCommand));
    mNumTotalRcsPerShadowView = mNumOpaqueRcsPerShadowView + mNumMaskRcsPerShadowView;

    if (mScene.getRcs().empty()) return;

    const std::uint64_t shadowRisIndicesBytes = mScene.getRis().size() * sizeof(std::uint32_t) * MAX_NUM_SHADOW_VIEWS;

    // The shadows RC buffer is grouped by light type. Each type owns a contiguous segment holding its opaque RCs then masked RCs replicated by view count
    SwRenderer::sRendererContext.mImmSubmit->addCallback(
        SwQueueType::Graphics, [this, shadowRisIndicesBytes, opaqueRcsOffset, opaqueRcsBytes, maskRcsOffset, maskRcsBytes](vk::CommandBuffer cmd) {
            const vk::DeviceSize perViewBytes = opaqueRcsBytes + maskRcsBytes;

            std::array<vk::BufferCopy, MAX_NUM_SHADOW_VIEWS * 2> shadowRcsCopies;
            std::uint32_t copyIdx = 0;

            auto fillSegment = [&](std::uint32_t viewBase, std::uint32_t numViews) {
                const vk::DeviceSize shadowTypeOpaqueRcsOffset = perViewBytes * viewBase;
                const vk::DeviceSize shadowTypeMaskRcsOffset = shadowTypeOpaqueRcsOffset + opaqueRcsBytes * numViews;
                for (std::uint32_t i = 0; i < numViews; i++) {
                    if (opaqueRcsBytes > 0) {
                        shadowRcsCopies[copyIdx++] = vk::BufferCopy{opaqueRcsOffset, shadowTypeOpaqueRcsOffset + i * opaqueRcsBytes, opaqueRcsBytes};
                    }
                    if (maskRcsBytes > 0) {
                        shadowRcsCopies[copyIdx++] = vk::BufferCopy{maskRcsOffset, shadowTypeMaskRcsOffset + i * maskRcsBytes, maskRcsBytes};
                    }
                }
            };
            fillSegment(DIRECTIONAL_VIEW_BASE, NUM_DIRECTIONAL_VIEWS);
            fillSegment(POINT_VIEW_BASE, NUM_POINT_VIEWS);
            fillSegment(SPOT_VIEW_BASE, NUM_SPOT_VIEWS);

            if (copyIdx > 0) {
                mResources.mShadowsPreRcsBuffer.copyFrom(cmd, mScene.getInitialRcsBuffer(), {copyIdx, shadowRcsCopies.data()});
            }
            mResources.mShadowsPostRcsBuffer.ensureCapacity(cmd, perViewBytes * MAX_NUM_SHADOW_VIEWS);

            mResources.mShadowsRisIndicesBuffer.ensureCapacity(cmd, shadowRisIndicesBytes);
        }
    );
}

void SwLighting::System::initializeResources() {
    mResources.mLightsVisibleIndicesBuffer = SwBufferFactory::createAllocatedBuffer(
        "LightsVisibleIndicesBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, SwBufferFactory::INITIAL_BUFFER_SIZE, true
    );
    mResources.mShadowsViewsBuffer =
        SwBufferFactory::createAllocatedBuffer("ShadowsViewsBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, SHADOWS_VIEWS_BUFFER_SIZE, true);
    mResources.mLightsFrustumsBuffer =
        SwBufferFactory::createAllocatedBuffer("LightsFrustumsBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, LIGHTS_FRUSTUMS_BUFFER_SIZE, true);
    mResources.mShadowsPreRcsBuffer =
        SwBufferFactory::createAllocatedBuffer("ShadowsPreRcsBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, SwBufferFactory::INITIAL_BUFFER_SIZE, true);
    mResources.mShadowsPostRcsBuffer = SwBufferFactory::createAllocatedBuffer(
        "ShadowsPostRcsBuffer",
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eIndirectBuffer,
        0,
        SwBufferFactory::INITIAL_BUFFER_SIZE,
        true
    );
    mResources.mShadowsRcsCount = SwBufferFactory::createAllocatedBuffer(
        "ShadowsRcsCount", vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eIndirectBuffer, 0, SHADOWS_RCS_COUNT_SIZE, true
    );
    mResources.mShadowsRisIndicesBuffer = SwBufferFactory::createAllocatedBuffer(
        "ShadowsRisIndicesBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, SwBufferFactory::INITIAL_BUFFER_SIZE, true
    );
    mResources.mShadowMapSlotsCount =
        SwBufferFactory::createAllocatedBuffer("ShadowMapSlotsCount", vk::BufferUsageFlagBits::eStorageBuffer, 0, SHADOW_MAP_SLOTS_COUNT_SIZE, true);

    mResources.mClustersBuffer =
        SwBufferFactory::createAllocatedBuffer("ClustersBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_BUFFER_SIZE, true, false);
    mResources.mClustersActiveBooleansBuffer = SwBufferFactory::createAllocatedBuffer(
        "ClustersActiveBooleansBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_ACTIVE_BOOLEANS_BUFFER_SIZE, true
    );
    mResources.mClustersActiveIndicesBuffer = SwBufferFactory::createAllocatedBuffer(
        "ClustersActiveIndicesBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_ACTIVE_INDICES_BUFFER_SIZE, true
    );
    mResources.mClustersLightIndicesBuffer = SwBufferFactory::createAllocatedBuffer(
        "ClustersLightIndicesBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, SwBufferFactory::INITIAL_BUFFER_SIZE, true
    );
    mResources.mClustersLightCounts =
        SwBufferFactory::createAllocatedBuffer("ClustersLightCounts", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_LIGHT_COUNTS_SIZE, true);
    mResources.mClustersLightOffsetsBuffer =
        SwBufferFactory::createAllocatedBuffer("ClustersLightOffsetsBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_LIGHT_OFFSETS_SIZE, true);
    mResources.mClustersLightWriteCursorsBuffer = SwBufferFactory::createAllocatedBuffer(
        "ClustersLightWriteCursorsBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, CLUSTERS_LIGHT_WRITE_CURSORS_SIZE, true
    );

    // Linear filtering gives hardware 2x2 PCF per SampleCmp tap.
    // Opaque-black border so 2D taps outside a frustum read as lit.
    auto makeComparisonSampler = [](const char* name, vk::SamplerAddressMode addressMode) {
        vk::SamplerCreateInfo info{};
        info.magFilter = vk::Filter::eLinear;
        info.minFilter = vk::Filter::eLinear;
        info.mipmapMode = vk::SamplerMipmapMode::eNearest;
        info.addressModeU = addressMode;
        info.addressModeV = addressMode;
        info.addressModeW = addressMode;
        info.minLod = 0.0f;
        info.maxLod = vk::LodClampNone;
        info.anisotropyEnable = vk::False;
        info.borderColor = vk::BorderColor::eFloatOpaqueBlack;
        info.compareEnable = vk::True;
        info.compareOp = vk::CompareOp::eGreaterOrEqual;
        return SwSamplerFactory::createSampler(name, info);
    };

    const vk::ImageUsageFlags shadowMapUsage =
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled;
    mResources.mDirectionalShadowMaps = SwImageFactory::createDepthImage2D(
        "DirectionalShadowMaps",
        SHADOWS_MAP_FORMAT,
        vk::Extent3D{SHADOWS_2D_MAP_WIDTH_HEIGHT, SHADOWS_2D_MAP_WIDTH_HEIGHT, 1},
        shadowMapUsage,
        false,
        vk::ClearValue(),
        NUM_DIRECTIONAL_VIEWS
    );
    mResources.mPointShadowMaps = SwImageFactory::createDepthImageCubemap(
        "PointShadowMaps",
        SHADOWS_MAP_FORMAT,
        vk::Extent3D{SHADOWS_CUBEMAP_WIDTH_HEIGHT, SHADOWS_CUBEMAP_WIDTH_HEIGHT, 1},
        shadowMapUsage,
        false,
        vk::ClearValue(),
        MAX_POINT_SHADOW_MAPS
    );
    mResources.mSpotShadowMaps = SwImageFactory::createDepthImage2D(
        "SpotShadowMaps",
        SHADOWS_MAP_FORMAT,
        vk::Extent3D{SHADOWS_2D_MAP_WIDTH_HEIGHT, SHADOWS_2D_MAP_WIDTH_HEIGHT, 1},
        shadowMapUsage,
        false,
        vk::ClearValue(),
        NUM_SPOT_VIEWS
    );

    mResources.mDirectionalShadowMaps.addImageView(
        "DirectionalShadowMapsArray", SHADOWS_MAP_FORMAT, vk::ImageAspectFlagBits::eDepth, vk::ImageViewType::e2DArray, 0, 1, 0, NUM_DIRECTIONAL_VIEWS
    );
    mResources.mPointShadowMaps.addImageView(
        "PointShadowMapsArray", SHADOWS_MAP_FORMAT, vk::ImageAspectFlagBits::eDepth, vk::ImageViewType::e2DArray, 0, 1, 0, NUM_POINT_VIEWS
    );
    mResources.mSpotShadowMaps.addImageView(
        "SpotShadowMapsArray", SHADOWS_MAP_FORMAT, vk::ImageAspectFlagBits::eDepth, vk::ImageViewType::e2DArray, 0, 1, 0, NUM_SPOT_VIEWS
    );

    mResources.mShadowsMapsSampler = makeComparisonSampler("ShadowsMapsSampler", vk::SamplerAddressMode::eClampToBorder);
    mResources.mShadowsMapsDescriptorSet =
        SwRenderer::sRendererContext.mDescriptorAllocator->createDescriptorSet("ShadowsMapsDescriptorSet", Resources::sShadowsConsumeDescriptorLayout);
    mResources.mShadowsMapsDescriptorSet.writeImage(
        0, mResources.mDirectionalShadowMaps.getMainImageViewHandle(), nullptr, vk::ImageLayout::eShaderReadOnlyOptimal
    );
    mResources.mShadowsMapsDescriptorSet.writeImage(1, mResources.mPointShadowMaps.getMainImageViewHandle(), nullptr, vk::ImageLayout::eShaderReadOnlyOptimal);
    mResources.mShadowsMapsDescriptorSet.writeImage(2, mResources.mSpotShadowMaps.getMainImageViewHandle(), nullptr, vk::ImageLayout::eShaderReadOnlyOptimal);
    mResources.mShadowsMapsDescriptorSet.writeSampler(3, mResources.mShadowsMapsSampler.getHandle());
    mResources.mShadowsMapsDescriptorSet.pushWrites();
    SwRenderer::sRendererContext.mImmSubmit->addCallback(SwQueueType::Graphics, [this](vk::CommandBuffer cmd) {
        mResources.mDirectionalShadowMaps.emitTransition(cmd, vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eNone, vk::ImageLayout::eGeneral);
        mResources.mPointShadowMaps.emitTransition(cmd, vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eNone, vk::ImageLayout::eGeneral);
        mResources.mSpotShadowMaps.emitTransition(cmd, vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eNone, vk::ImageLayout::eGeneral);
    });

    mResources.mResetPipelineLayout = SwPipelineFactory::createPipelineLayout("ResetPipelineLayout", nullptr, ResetPC::getRange());
    SwShader resetShader = SwShaderFactory::createShader("ResetShaderModule", RESET_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mResetPipelineBundle =
        SwComputePipelineFactory::createComputePipeline("ResetPipeline", {resetShader.getHandle(), mResources.mResetPipelineLayout.getHandle()});

    mResources.mClustersBuildPipelineLayout = SwPipelineFactory::createPipelineLayout("ClustersBuildPipelineLayout", nullptr, ClustersBuildPC::getRange());
    SwShader clustersBuildShader = SwShaderFactory::createShader("ClustersBuildShaderModule", CLUSTERS_BUILD_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mClustersBuildPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersBuildPipeline", {clustersBuildShader.getHandle(), mResources.mClustersBuildPipelineLayout.getHandle()}
    );

    mResources.mClustersMarkActiveDescriptorLayout = SwRenderer::sRendererContext.mDescriptorAllocator->createDescriptorLayout(
        "ClustersMarkActiveDescriptorLayout", {{0, vk::DescriptorType::eSampledImage, 1}}, vk::ShaderStageFlagBits::eCompute
    );
    mResources.mClustersMarkActiveDescriptorSet = SwRenderer::sRendererContext.mDescriptorAllocator->createDescriptorSet(
        "ClustersMarkActiveDescriptorSet", mResources.mClustersMarkActiveDescriptorLayout
    );
    mResources.mClustersMarkActivePipelineLayout = SwPipelineFactory::createPipelineLayout(
        "ClustersMarkActivePipelineLayout", mResources.mClustersMarkActiveDescriptorLayout.getHandle(), ClustersMarkActivePC::getRange()
    );
    SwShader clustersMarkActiveShader =
        SwShaderFactory::createShader("ClustersMarkActiveShaderModule", CLUSTERS_MARK_ACTIVE_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mClustersMarkActivePipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersMarkActivePipeline", {clustersMarkActiveShader.getHandle(), mResources.mClustersMarkActivePipelineLayout.getHandle()}
    );

    mResources.mClustersCompactActivePipelineLayout =
        SwPipelineFactory::createPipelineLayout("ClustersCompactActivePipelineLayout", nullptr, ClustersCompactActivePC::getRange());
    SwShader clustersCompactActiveShader =
        SwShaderFactory::createShader("ClustersCompactActiveShaderModule", CLUSTERS_COMPACT_ACTIVE_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mClustersCompactActivePipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersCompactActivePipeline", {clustersCompactActiveShader.getHandle(), mResources.mClustersCompactActivePipelineLayout.getHandle()}
    );

    mResources.mLightsCullPipelineLayout = SwPipelineFactory::createPipelineLayout("LightsCullPipelineLayout", nullptr, LightsCullPC::getRange());
    SwShader lightsCullShader = SwShaderFactory::createShader("LightsCullShaderModule", LIGHTS_CULL_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mLightsCullPipelineBundle =
        SwComputePipelineFactory::createComputePipeline("LightsCullPipeline", {lightsCullShader.getHandle(), mResources.mLightsCullPipelineLayout.getHandle()});

    mResources.mLightsFrustumPipelineLayout = SwPipelineFactory::createPipelineLayout("LightsFrustumPipelineLayout", nullptr, LightsFrustumPC::getRange());
    SwShader lightsFrustumShader = SwShaderFactory::createShader("LightsFrustumShaderModule", LIGHTS_FRUSTUM_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mLightsFrustumPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "LightsFrustumPipeline", {lightsFrustumShader.getHandle(), mResources.mLightsFrustumPipelineLayout.getHandle()}
    );

    mResources.mClustersLightCalcOffsetPipelineLayout =
        SwPipelineFactory::createPipelineLayout("ClustersLightCalcOffsetPipelineLayout", nullptr, ClustersLightCalcOffsetPC::getRange());
    SwShader clustersLightCalcOffsetShader =
        SwShaderFactory::createShader("ClustersLightCalcOffsetShaderModule", CLUSTERS_LIGHT_CALC_OFFSET_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mClustersLightCalcOffsetPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersLightCalcOffsetPipeline", {clustersLightCalcOffsetShader.getHandle(), mResources.mClustersLightCalcOffsetPipelineLayout.getHandle()}
    );

    mResources.mClustersLightPrefixSumOffsetPipelineLayout =
        SwPipelineFactory::createPipelineLayout("ClustersLightPrefixSumOffsetPipelineLayout", nullptr, ClustersLightPrefixSumOffsetPC::getRange());
    SwShader clustersLightPrefixSumOffsetShader = SwShaderFactory::createShader(
        "ClustersLightPrefixSumOffsetShaderModule", CLUSTERS_LIGHT_PREFIX_SUM_OFFSET_SHADER_PATH, vk::ShaderStageFlagBits::eCompute
    );
    mResources.mClustersLightPrefixSumOffsetPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersLightPrefixSumOffsetPipeline",
        {clustersLightPrefixSumOffsetShader.getHandle(), mResources.mClustersLightPrefixSumOffsetPipelineLayout.getHandle()}
    );

    mResources.mClustersLightSelectPipelineLayout =
        SwPipelineFactory::createPipelineLayout("ClustersLightSelectPipelineLayout", nullptr, ClustersLightSelectPC::getRange());
    SwShader clustersLightSelectShader =
        SwShaderFactory::createShader("ClustersLightSelectShaderModule", CLUSTERS_LIGHT_SELECT_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mClustersLightSelectPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ClustersLightSelectPipeline", {clustersLightSelectShader.getHandle(), mResources.mClustersLightSelectPipelineLayout.getHandle()}
    );

    mResources.mShadowsCullPipelineLayout = SwPipelineFactory::createPipelineLayout("ShadowsCullPipelineLayout", nullptr, ShadowsCullPC::getRange());
    SwShader shadowsCullShader = SwShaderFactory::createShader("ShadowsCullShaderModule", SHADOWS_CULL_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mShadowsCullPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ShadowsCullPipeline", {shadowsCullShader.getHandle(), mResources.mShadowsCullPipelineLayout.getHandle()}
    );

    mResources.mShadowsCompactPipelineLayout = SwPipelineFactory::createPipelineLayout("ShadowsCompactPipelineLayout", nullptr, ShadowsCompactPC::getRange());
    SwShader shadowsCompactShader = SwShaderFactory::createShader("ShadowsCompactShaderModule", SHADOWS_COMPACT_SHADER_PATH, vk::ShaderStageFlagBits::eCompute);
    mResources.mShadowsCompactPipelineBundle = SwComputePipelineFactory::createComputePipeline(
        "ShadowsCompactPipeline", {shadowsCompactShader.getHandle(), mResources.mShadowsCompactPipelineLayout.getHandle()}
    );

    mResources.mShadowsDrawPipelineLayout = SwPipelineFactory::createPipelineLayout(
        "ShadowsDrawPipelineLayout",
        {SwMaterialResources::sMaterialSamplersDescriptorLayout.getHandle(), SwMaterialResources::sMaterialTexturesDescriptorLayout.getHandle()},
        ShadowDrawPC::getRange()
    );
    SwShader drawVertexShader =
        SwShaderFactory::createShader("ShadowsDrawVertexShaderModule", SHADOWS_DRAW_VERTEX_SHADER_PATH, vk::ShaderStageFlagBits::eVertex);
    SwGraphicsPipelineFactory::SwGraphicsPipelineOptions drawPipelineOptions;
    drawPipelineOptions.mVertexShader = drawVertexShader.getHandle();
    drawPipelineOptions.mFragmentShader = std::nullopt;
    drawPipelineOptions.mLayout = mResources.mShadowsDrawPipelineLayout.getHandle();
    drawPipelineOptions.mTopology = vk::PrimitiveTopology::eTriangleList;
    drawPipelineOptions.mPolygonMode = vk::PolygonMode::eFill;
    drawPipelineOptions.mCullMode = vk::CullModeFlagBits::eBack;
    // With the Y-flip in makePerspReverseZ, the fix function needs this CW front face to "unflip" the winding order.
    drawPipelineOptions.mFrontFace = vk::FrontFace::eClockwise;
    drawPipelineOptions.mMultisamplingEnabled = false;
    drawPipelineOptions.mSampleShadingEnabled = false;
    drawPipelineOptions.mColorAttachments = {};
    drawPipelineOptions.mDepthFormat = SHADOWS_MAP_FORMAT;
    drawPipelineOptions.mDepthTestEnabled = true;
    drawPipelineOptions.mDepthWriteEnabled = true;
    drawPipelineOptions.mDepthCompareOp = vk::CompareOp::eGreaterOrEqual;
    drawPipelineOptions.mDepthBiasEnabled = true;
    drawPipelineOptions.mDepthBiasConstantFactor = SHADOWS_SPOT_DEPTH_BIAS_CONSTANT_FACTOR;
    drawPipelineOptions.mDepthBiasSlopeFactor = SHADOWS_DEPTH_BIAS_SLOPE_FACTOR;
    drawPipelineOptions.mDepthBiasClamp = SHADOWS_DEPTH_BIAS_CLAMP;
    mResources.mShadowsDrawOpaquePipelineBundle = SwGraphicsPipelineFactory::createGraphicsPipeline("ShadowsDrawOpaquePipeline", drawPipelineOptions);
    SwShader drawFragmentShader =
        SwShaderFactory::createShader("ShadowsDrawFragmentShaderModule", SHADOWS_DRAW_FRAGMENT_SHADER_PATH, vk::ShaderStageFlagBits::eFragment);
    drawPipelineOptions.mFragmentShader = drawFragmentShader.getHandle();
    mResources.mShadowsDrawMaskedPipelineBundle = SwGraphicsPipelineFactory::createGraphicsPipeline("ShadowsDrawMaskedPipeline", drawPipelineOptions);

    std::vector<glm::vec3> markerVertices;
    markerVertices.reserve(MARKER_NUM_VERTICES);
    for (std::uint32_t ring = 0; ring <= MARKER_NUM_RINGS; ring++) {
        const float theta = glm::pi<float>() * static_cast<float>(ring) / static_cast<float>(MARKER_NUM_RINGS);
        for (std::uint32_t segment = 0; segment < MARKER_NUM_SEGMENTS; segment++) {
            const float phi = glm::two_pi<float>() * static_cast<float>(segment) / static_cast<float>(MARKER_NUM_SEGMENTS);
            markerVertices.emplace_back(MARKER_RADIUS * glm::vec3(std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)));
        }
    }
    std::vector<std::uint32_t> markerIndices;
    std::vector<std::uint32_t> markerSolidIndices;
    markerIndices.reserve(MARKER_NUM_WIREFRAME_INDICES + MARKER_NUM_SOLID_INDICES);
    markerSolidIndices.reserve(MARKER_NUM_SOLID_INDICES);
    for (std::uint32_t ring = 0; ring < MARKER_NUM_RINGS; ring++) {
        for (std::uint32_t segment = 0; segment < MARKER_NUM_SEGMENTS; segment++) {
            const std::uint32_t nextSegment = (segment + 1) % MARKER_NUM_SEGMENTS;
            const std::uint32_t topLeft = ring * MARKER_NUM_SEGMENTS + segment;
            const std::uint32_t topRight = ring * MARKER_NUM_SEGMENTS + nextSegment;
            const std::uint32_t bottomLeft = topLeft + MARKER_NUM_SEGMENTS;
            const std::uint32_t bottomRight = topRight + MARKER_NUM_SEGMENTS;
            markerIndices.insert(markerIndices.end(), {topLeft, bottomLeft, topLeft, topRight});
            markerSolidIndices.insert(markerSolidIndices.end(), {topLeft, bottomLeft, bottomRight, topLeft, bottomRight, topRight});
        }
    }
    markerIndices.insert(markerIndices.end(), markerSolidIndices.begin(), markerSolidIndices.end());

    mResources.mMarkerVertexBuffer =
        SwBufferFactory::createAllocatedBuffer("MarkerVertexBuffer", vk::BufferUsageFlagBits::eStorageBuffer, 0, MARKER_VERTEX_BUFFER_SIZE, true);
    mResources.mMarkerIndexBuffer =
        SwBufferFactory::createAllocatedBuffer("MarkerIndexBuffer", vk::BufferUsageFlagBits::eIndexBuffer, 0, MARKER_INDEX_BUFFER_SIZE);
    SwRenderer::sRendererContext.mImmSubmit->addCallback(
        SwQueueType::Graphics, [this, markerVertices = std::move(markerVertices), markerIndices = std::move(markerIndices)](vk::CommandBuffer cmd) {
            SwRenderer::sRendererContext.mStagingRing->upload(cmd, mResources.mMarkerVertexBuffer, markerVertices.data(), MARKER_VERTEX_BUFFER_SIZE);
            SwRenderer::sRendererContext.mStagingRing->upload(cmd, mResources.mMarkerIndexBuffer, markerIndices.data(), MARKER_INDEX_BUFFER_SIZE);
        }
    );

    mResources.mLightsDrawPipelineLayout = SwPipelineFactory::createPipelineLayout("LightsDrawPipelineLayout", nullptr, LightsDrawPC::getRange());
    SwShader lightsDrawVertexShader =
        SwShaderFactory::createShader("LightsDrawVertexShaderModule", LIGHTS_DRAW_VERTEX_SHADER_PATH, vk::ShaderStageFlagBits::eVertex);
    SwShader lightsDrawFragmentShader =
        SwShaderFactory::createShader("LightsDrawFragmentShaderModule", LIGHTS_DRAW_FRAGMENT_SHADER_PATH, vk::ShaderStageFlagBits::eFragment);
    vk::PipelineColorBlendAttachmentState lightsDrawBlendAttachment{};
    lightsDrawBlendAttachment.colorWriteMask =
        vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
    lightsDrawBlendAttachment.blendEnable = VK_FALSE;
    SwGraphicsPipelineFactory::SwGraphicsPipelineOptions lightsDrawPipelineOptions;
    lightsDrawPipelineOptions.mVertexShader = lightsDrawVertexShader.getHandle();
    lightsDrawPipelineOptions.mFragmentShader = lightsDrawFragmentShader.getHandle();
    lightsDrawPipelineOptions.mLayout = mResources.mLightsDrawPipelineLayout.getHandle();
    lightsDrawPipelineOptions.mTopology = vk::PrimitiveTopology::eLineList;
    lightsDrawPipelineOptions.mCullMode = vk::CullModeFlagBits::eNone;
    lightsDrawPipelineOptions.mColorAttachments =
        std::vector<std::pair<vk::Format, vk::PipelineColorBlendAttachmentState>>{{SwSwapchain::DRAW_FORMAT, lightsDrawBlendAttachment}};
    lightsDrawPipelineOptions.mDepthFormat = SwSwapchain::DEPTH_FORMAT;
    lightsDrawPipelineOptions.mDepthTestEnabled = true;
    lightsDrawPipelineOptions.mDepthWriteEnabled = false;
    lightsDrawPipelineOptions.mDepthCompareOp = vk::CompareOp::eGreaterOrEqual;
    mResources.mLightsDrawPipelineBundle = SwGraphicsPipelineFactory::createGraphicsPipeline("LightsDrawPipeline", lightsDrawPipelineOptions);

    reInitializeOnResize();
}

void SwLighting::System::initializePasses() {
    // Reset
    mScene.insertPass(SwPass::Type::LightingReset, [&](vk::CommandBuffer cmd) {
        cmd.fillBuffer(mResources.mLightsVisibleIndicesBuffer.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mShadowsViewsBuffer.getHandle(), 0, vk::WholeSize, UINT32_MAX);
        cmd.fillBuffer(mResources.mShadowMapSlotsCount.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mShadowsRcsCount.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mClustersActiveBooleansBuffer.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mClustersActiveIndicesBuffer.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mClustersLightCounts.getHandle(), 0, vk::WholeSize, 0);
        cmd.fillBuffer(mResources.mClustersLightWriteCursorsBuffer.getHandle(), 0, vk::WholeSize, 0);
        auto& resetPipeline = mResources.mResetPipelineBundle;
        cmd.bindPipeline(resetPipeline.getBindPoint(), resetPipeline.getPipelineHandle());
        cmd.pushConstants<ResetPC>(resetPipeline.getLayoutHandle(), ResetPC::sStages, 0, mResources.mResetPc);
        if (mResources.mResetPc.mShadowsRcsLimit == 0) return;
        cmd.dispatch(SwHelper::fastDivCeil(mResources.mResetPc.mShadowsRcsLimit, SwRenderer::MAX_1D_WORKGROUP_THREADS), 1, 1);
    });

    // Clusters Build
    mScene.insertPass(SwPass::Type::LightingClustersBuild, [&](vk::CommandBuffer cmd) {
        auto& clustersBuildPipeline = mResources.mClustersBuildPipelineBundle;
        cmd.bindPipeline(clustersBuildPipeline.getBindPoint(), clustersBuildPipeline.getPipelineHandle());
        cmd.pushConstants<ClustersBuildPC>(clustersBuildPipeline.getLayoutHandle(), ClustersBuildPC::sStages, 0, mResources.mClustersBuildPc);
        cmd.dispatch(
            SwHelper::fastDivCeil(CLUSTERS_DIMENSIONS.x, SwRenderer::MAX_3D_WORKGROUP_THREADS),
            SwHelper::fastDivCeil(CLUSTERS_DIMENSIONS.y, SwRenderer::MAX_3D_WORKGROUP_THREADS),
            SwHelper::fastDivCeil(CLUSTERS_DIMENSIONS.z, SwRenderer::MAX_3D_WORKGROUP_THREADS)
        );
    });

    // Clusters Mark Active
    mScene.insertPass(SwPass::Type::LightingClustersMarkActive, [&](vk::CommandBuffer cmd) {
        auto& clustersMarkActivePipeline = mResources.mClustersMarkActivePipelineBundle;
        cmd.bindPipeline(clustersMarkActivePipeline.getBindPoint(), clustersMarkActivePipeline.getPipelineHandle());
        cmd.bindDescriptorSets(
            clustersMarkActivePipeline.getBindPoint(),
            clustersMarkActivePipeline.getLayoutHandle(),
            0,
            mResources.mClustersMarkActiveDescriptorSet.getHandle(),
            {}
        );
        cmd.pushConstants<ClustersMarkActivePC>(
            clustersMarkActivePipeline.getLayoutHandle(), ClustersMarkActivePC::sStages, 0, mResources.mClustersMarkActivePc
        );
        cmd.dispatch(
            SwHelper::fastDivCeil(SwRenderer::sRendererContext.mSwapchain->getDepthImage().getExtent().width, SwRenderer::MAX_2D_WORKGROUP_THREADS),
            SwHelper::fastDivCeil(SwRenderer::sRendererContext.mSwapchain->getDepthImage().getExtent().height, SwRenderer::MAX_2D_WORKGROUP_THREADS),
            1
        );
    });

    // Clusters Compact Active
    mScene.insertPass(SwPass::Type::LightingClustersCompactActive, [&](vk::CommandBuffer cmd) {
        auto& clustersCompactActivePipeline = mResources.mClustersCompactActivePipelineBundle;
        cmd.bindPipeline(clustersCompactActivePipeline.getBindPoint(), clustersCompactActivePipeline.getPipelineHandle());
        cmd.pushConstants<ClustersCompactActivePC>(
            clustersCompactActivePipeline.getLayoutHandle(), ClustersCompactActivePC::sStages, 0, mResources.mClustersCompactActivePc
        );
        cmd.dispatch(SwHelper::fastDivCeil(NUM_CLUSTERS, SwRenderer::MAX_1D_WORKGROUP_THREADS), 1, 1);
    });

    // Lights Cull
    mScene.insertPass(SwPass::Type::LightingLightsCull, [&](vk::CommandBuffer cmd) {
        auto& lightsCullPipeline = mResources.mLightsCullPipelineBundle;
        cmd.bindPipeline(lightsCullPipeline.getBindPoint(), lightsCullPipeline.getPipelineHandle());
        cmd.pushConstants<LightsCullPC>(lightsCullPipeline.getLayoutHandle(), LightsCullPC::sStages, 0, mResources.mLightsCullPc);
        std::uint32_t numLights = mScene.getLightIds().size();
        if (numLights == 0) return;
        cmd.dispatch(SwHelper::fastDivCeil(numLights, SwRenderer::MAX_1D_WORKGROUP_THREADS), 1, 1);
    });

    // Lights Frustum
    mScene.insertPass(SwPass::Type::LightingLightsFrustum, [&](vk::CommandBuffer cmd) {
        auto& lightsFrustumPipeline = mResources.mLightsFrustumPipelineBundle;
        cmd.bindPipeline(lightsFrustumPipeline.getBindPoint(), lightsFrustumPipeline.getPipelineHandle());
        cmd.pushConstants<LightsFrustumPC>(lightsFrustumPipeline.getLayoutHandle(), LightsFrustumPC::sStages, 0, mResources.mLightsFrustumPc);
        if (mScene.getLightIds().empty()) return;
        cmd.dispatch(SwHelper::fastDivCeil(MAX_NUM_SHADOW_VIEWS, SwRenderer::MAX_1D_WORKGROUP_THREADS), 1, 1);
    });

    // Clusters Light Calc Offset
    mScene.insertPass(SwPass::Type::LightingClustersLightCalcOffset, [&](vk::CommandBuffer cmd) {
        auto& clustersLightCalcOffsetPipeline = mResources.mClustersLightCalcOffsetPipelineBundle;
        cmd.bindPipeline(clustersLightCalcOffsetPipeline.getBindPoint(), clustersLightCalcOffsetPipeline.getPipelineHandle());
        cmd.pushConstants<ClustersLightCalcOffsetPC>(
            clustersLightCalcOffsetPipeline.getLayoutHandle(), ClustersLightCalcOffsetPC::sStages, 0, mResources.mClustersLightCalcOffsetPc
        );
        std::uint32_t numLights = mScene.getLightIds().size();
        if (numLights == 0) return;
        cmd.dispatch(
            SwHelper::fastDivCeil(NUM_CLUSTERS, SwRenderer::MAX_2D_WORKGROUP_THREADS), SwHelper::fastDivCeil(numLights, SwRenderer::MAX_2D_WORKGROUP_THREADS), 1
        );
    });

    // Clusters Light Prefix Sum Offset
    mScene.insertPass(SwPass::Type::LightingClustersLightPrefixSumOffset, [&](vk::CommandBuffer cmd) {
        auto& clustersLightPrefixSumOffsetPipeline = mResources.mClustersLightPrefixSumOffsetPipelineBundle;
        cmd.bindPipeline(clustersLightPrefixSumOffsetPipeline.getBindPoint(), clustersLightPrefixSumOffsetPipeline.getPipelineHandle());
        cmd.pushConstants<ClustersLightPrefixSumOffsetPC>(
            clustersLightPrefixSumOffsetPipeline.getLayoutHandle(), ClustersLightPrefixSumOffsetPC::sStages, 0, mResources.mClustersLightPrefixSumOffsetPc
        );
        cmd.dispatch(1, 1, 1);
    });

    // Clusters Light Select
    mScene.insertPass(SwPass::Type::LightingClustersLightSelect, [&](vk::CommandBuffer cmd) {
        auto& clustersLightSelectPipeline = mResources.mClustersLightSelectPipelineBundle;
        cmd.bindPipeline(clustersLightSelectPipeline.getBindPoint(), clustersLightSelectPipeline.getPipelineHandle());
        cmd.pushConstants<ClustersLightSelectPC>(
            clustersLightSelectPipeline.getLayoutHandle(), ClustersLightSelectPC::sStages, 0, mResources.mClustersLightSelectPc
        );
        std::uint32_t numLights = mScene.getLightIds().size();
        if (numLights == 0) return;
        cmd.dispatch(
            SwHelper::fastDivCeil(NUM_CLUSTERS, SwRenderer::MAX_2D_WORKGROUP_THREADS), SwHelper::fastDivCeil(numLights, SwRenderer::MAX_2D_WORKGROUP_THREADS), 1
        );
    });

    // Shadows Cull
    mScene.insertPass(SwPass::Type::LightingShadowsCull, [&](vk::CommandBuffer cmd) {
        if (mScene.getRis().empty()) return;
        auto& shadowsCullPipeline = mResources.mShadowsCullPipelineBundle;
        cmd.bindPipeline(shadowsCullPipeline.getBindPoint(), shadowsCullPipeline.getPipelineHandle());
        cmd.pushConstants<ShadowsCullPC>(shadowsCullPipeline.getLayoutHandle(), ShadowsCullPC::sStages, 0, mResources.mShadowsCullPc);
        cmd.dispatch(
            SwHelper::fastDivCeil(MAX_NUM_SHADOW_VIEWS, SwRenderer::MAX_2D_WORKGROUP_THREADS),
            SwHelper::fastDivCeil(mScene.getRis().size(), SwRenderer::MAX_2D_WORKGROUP_THREADS),
            1
        );
    });

    // Shadows Compact
    mScene.insertPass(SwPass::Type::LightingShadowsCompact, [&](vk::CommandBuffer cmd) {
        auto& shadowsCompactPipeline = mResources.mShadowsCompactPipelineBundle;
        cmd.bindPipeline(shadowsCompactPipeline.getBindPoint(), shadowsCompactPipeline.getPipelineHandle());
        cmd.pushConstants<ShadowsCompactPC>(shadowsCompactPipeline.getLayoutHandle(), ShadowsCompactPC::sStages, 0, mResources.mShadowsCompactPc);
        if (mResources.mShadowsCompactPc.mShadowsPreRcsLimit == 0) return;
        cmd.dispatch(SwHelper::fastDivCeil(mResources.mShadowsCompactPc.mShadowsPreRcsLimit, SwRenderer::MAX_1D_WORKGROUP_THREADS), 1, 1);
    });

    // Shadows Draw
    mScene.insertPass(SwPass::Type::LightingShadowsDraw, [&](vk::CommandBuffer cmd) {
        if (mNumOpaqueRcsPerShadowView == 0 && mNumMaskRcsPerShadowView == 0) return;

        cmd.bindIndexBuffer(mScene.getIndexBuffer().getHandle(), 0, vk::IndexType::eUint32);

        auto drawShadowImage = [&](SwLight::Type lightType, SwImage& image, std::uint32_t viewBase, std::uint32_t numViews, std::uint32_t sideLength) {
            vk::RenderingAttachmentInfo depth = image.generateRenderingAttachment(0, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore);
            cmd.beginRendering(SwPass::generateRenderingInfo(vk::Extent2D{sideLength, sideLength}, {}, depth, numViews));

            SwPass::setViewportScissors(cmd, vk::Extent3D{sideLength, sideLength, 1});
            float depthBiasConstantFactor = mShadowsSpotDepthBiasConstantFactor;
            if (lightType == SwLight::Type::Directional) depthBiasConstantFactor = mShadowsDirectionalDepthBiasConstantFactor;
            if (lightType == SwLight::Type::Point) depthBiasConstantFactor = mShadowsPointDepthBiasConstantFactor;
            const float depthBiasSlopeFactor =
                (lightType == SwLight::Type::Directional) ? mShadowsDirectionalDepthBiasSlopeFactor : mShadowsDepthBiasSlopeFactor;
            cmd.setDepthBias(depthBiasConstantFactor, mShadowsDepthBiasClamp, depthBiasSlopeFactor);

            cmd.bindDescriptorSets(
                vk::PipelineBindPoint::eGraphics,
                mResources.mShadowsDrawPipelineLayout.getHandle(),
                0,
                {mScene.getMaterialSamplersDescriptorSet().getHandle(), mScene.getMaterialTexturesDescriptorSet().getHandle()},
                nullptr
            );

            auto drawMaterial = [&](SwMaterial::Type materialType, std::uint32_t rcsPosition) {
                SwPipelineBundle& pipelineBundle =
                    (materialType == SwMaterial::Type::Opaque) ? mResources.mShadowsDrawOpaquePipelineBundle : mResources.mShadowsDrawMaskedPipelineBundle;
                std::uint32_t numRcsPerShadowView = (materialType == SwMaterial::Type::Opaque) ? mNumOpaqueRcsPerShadowView : mNumMaskRcsPerShadowView;
                std::uint32_t rcsBase = (materialType == SwMaterial::Type::Opaque)
                                            ? mNumTotalRcsPerShadowView * viewBase
                                            : mNumTotalRcsPerShadowView * viewBase + mNumOpaqueRcsPerShadowView * numViews;

                if (numRcsPerShadowView == 0) return;

                cmd.bindPipeline(pipelineBundle.getBindPoint(), pipelineBundle.getPipelineHandle());

                mResources.mShadowsDrawPc.mRcsBase = rcsBase;
                mResources.mShadowsDrawPc.mShadowViewBase = viewBase;
                cmd.pushConstants<ShadowDrawPC>(pipelineBundle.getLayoutHandle(), ShadowDrawPC::sStages, 0, mResources.mShadowsDrawPc);

                cmd.drawIndexedIndirectCount(
                    mResources.mShadowsPostRcsBuffer.getHandle(),
                    mResources.mShadowsDrawPc.mRcsBase * sizeof(SwRenderCommand),
                    mResources.mShadowsRcsCount.getHandle(),
                    rcsPosition * sizeof(std::uint32_t),
                    numRcsPerShadowView * MAX_NUM_SHADOW_VIEWS,
                    sizeof(SwRenderCommand)
                );
            };

            switch (lightType) {
                case SwLight::Type::Directional:
                    drawMaterial(SwMaterial::Type::Opaque, DIRECTIONAL_OPAQUE_RCS_POSITION);
                    drawMaterial(SwMaterial::Type::Mask, DIRECTIONAL_MASK_RCS_POSITION);
                    break;
                case SwLight::Type::Point:
                    drawMaterial(SwMaterial::Type::Opaque, POINT_OPAQUE_RCS_POSITION);
                    drawMaterial(SwMaterial::Type::Mask, POINT_MASK_RCS_POSITION);
                    break;
                case SwLight::Type::Spot:
                    drawMaterial(SwMaterial::Type::Opaque, SPOT_OPAQUE_RCS_POSITION);
                    drawMaterial(SwMaterial::Type::Mask, SPOT_MASK_RCS_POSITION);
                    break;
            }

            cmd.endRendering();
        };

        drawShadowImage(
            SwLight::Type::Directional, mResources.mDirectionalShadowMaps, DIRECTIONAL_VIEW_BASE, NUM_DIRECTIONAL_VIEWS, SHADOWS_2D_MAP_WIDTH_HEIGHT
        );
        drawShadowImage(SwLight::Type::Point, mResources.mPointShadowMaps, POINT_VIEW_BASE, NUM_POINT_VIEWS, SHADOWS_CUBEMAP_WIDTH_HEIGHT);
        drawShadowImage(SwLight::Type::Spot, mResources.mSpotShadowMaps, SPOT_VIEW_BASE, NUM_SPOT_VIEWS, SHADOWS_2D_MAP_WIDTH_HEIGHT);
    });

    // Lights Draw
    mScene.insertPass(SwPass::Type::LightingLightsDraw, [&](vk::CommandBuffer cmd) {
        const std::uint32_t numLights = static_cast<std::uint32_t>(mScene.getLightIds().size());
        if (numLights == 0) return;

        const vk::RenderingAttachmentInfo colorAttachment = SwRenderer::sRendererContext.mSwapchain->getDrawImage().generateRenderingAttachment();
        const vk::RenderingAttachmentInfo depthAttachment = SwRenderer::sRendererContext.mSwapchain->getDepthImage().generateRenderingAttachment();
        cmd.beginRendering(SwPass::generateRenderingInfo(SwRenderer::sRendererContext.mSwapchain->getWindowExtent2D(), colorAttachment, depthAttachment));

        SwPass::setViewportScissors(cmd, SwRenderer::sRendererContext.mSwapchain->getWindowExtent3D());
        cmd.bindPipeline(mResources.mLightsDrawPipelineBundle.getBindPoint(), mResources.mLightsDrawPipelineBundle.getPipelineHandle());
        cmd.pushConstants<LightsDrawPC>(mResources.mLightsDrawPipelineBundle.getLayoutHandle(), LightsDrawPC::sStages, 0, mResources.mLightsDrawPc);
        cmd.bindIndexBuffer(mResources.mMarkerIndexBuffer.getHandle(), 0, vk::IndexType::eUint32);
        cmd.drawIndexed(MARKER_NUM_WIREFRAME_INDICES, numLights, 0, 0, 0);

        cmd.endRendering();
    });
}

void SwLighting::System::reInitializeOnResize() {
    mResources.mClustersMarkActiveDescriptorSet.writeImage(
        0, SwRenderer::sRendererContext.mSwapchain->getDepthImage().getMainImageViewHandle(), nullptr, vk::ImageLayout::eShaderReadOnlyOptimal
    );
    mResources.mClustersMarkActiveDescriptorSet.pushWrites();
}

void SwLighting::System::refreshDataUsage() {
    // Reset
    {
        mResources.mResetPc.mShadowsPreRcsBuffer = mResources.mShadowsPreRcsBuffer;
        mResources.mResetPc.mShadowsRcsLimit = mScene.getRcs().size() * MAX_NUM_SHADOW_VIEWS;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingReset].getDeps();
        d.clear();
        d.mWriteBuffers.emplace_back(&mResources.mLightsVisibleIndicesBuffer, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowMapSlotsCount, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsRcsCount, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsPreRcsBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsRisIndicesBuffer, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mClustersActiveIndicesBuffer, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mClustersActiveBooleansBuffer, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightCounts, SwDependency::BufferDepType::TransferWrite);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightWriteCursorsBuffer, SwDependency::BufferDepType::TransferWrite);
    }

    // Clusters Build
    {
        mResources.mClustersBuildPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mClustersBuildPc.mClustersBuffer = mResources.mClustersBuffer;
        mResources.mClustersBuildPc.mInvProj = glm::inverse(mScene.getCamera().getPerspective().getProjVk());
        mResources.mClustersBuildPc.mTargetSize =
            glm::uvec2(SwRenderer::sRendererContext.mSwapchain->getWindowExtent2D().width, SwRenderer::sRendererContext.mSwapchain->getWindowExtent2D().height);

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersBuild].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::ComputeStorageRead
        );
        d.mWriteBuffers.emplace_back(&mResources.mClustersBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Clusters Mark Active
    {
        mResources.mClustersMarkActivePc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mClustersMarkActivePc.mClustersBuffer = mResources.mClustersBuffer;
        mResources.mClustersMarkActivePc.mClustersActiveBooleansBuffer = mResources.mClustersActiveBooleansBuffer;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersMarkActive].getDeps();
        d.clear();
        d.mReadImages.emplace_back(&SwRenderer::sRendererContext.mSwapchain->getDepthImage(), SwDependency::ImageDepType::ComputeShaderSampledRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mClustersActiveBooleansBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Clusters Compact Active
    {
        mResources.mClustersCompactActivePc.mClustersActiveBooleansBuffer = mResources.mClustersActiveBooleansBuffer;
        mResources.mClustersCompactActivePc.mClustersActiveIndicesBuffer = mResources.mClustersActiveIndicesBuffer;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersCompactActive].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(&mResources.mClustersActiveBooleansBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mClustersActiveIndicesBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
    }

    // Lights Cull
    {
        mResources.mLightsCullPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mLightsCullPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mLightsCullPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mLightsCullPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mLightsCullPc.mLightsVisibleIndicesBuffer = mResources.mLightsVisibleIndicesBuffer;
        mResources.mLightsCullPc.mShadowsViewsBuffer = mResources.mShadowsViewsBuffer;
        mResources.mLightsCullPc.mShadowMapSlotsCount = mResources.mShadowMapSlotsCount;
        mResources.mLightsCullPc.mLightsCount = mScene.getLightIds().size();

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingLightsCull].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::ComputeStorageRead
        );
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mLightsVisibleIndicesBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mLightsVisibleIndicesBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mReadBuffers.emplace_back(&mResources.mShadowMapSlotsCount, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowMapSlotsCount, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Lights Frustum
    {
        mResources.mLightsFrustumPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mLightsFrustumPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mLightsFrustumPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mLightsFrustumPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mLightsFrustumPc.mShadowsViewsBuffer = mResources.mShadowsViewsBuffer;
        mResources.mLightsFrustumPc.mLightsFrustumsBuffer = mResources.mLightsFrustumsBuffer;
        mResources.mLightsFrustumPc.mShadowViewsLimit = MAX_NUM_SHADOW_VIEWS;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingLightsFrustum].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::ComputeStorageRead
        );
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mLightsFrustumsBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Clusters Light Calc Offset
    {
        mResources.mClustersLightCalcOffsetPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mClustersLightCalcOffsetPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mClustersLightCalcOffsetPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mClustersLightCalcOffsetPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mClustersLightCalcOffsetPc.mClustersBuffer = mResources.mClustersBuffer;
        mResources.mClustersLightCalcOffsetPc.mClustersActiveIndicesBuffer = mResources.mClustersActiveIndicesBuffer;
        mResources.mClustersLightCalcOffsetPc.mLightsVisibleIndicesBuffer = mResources.mLightsVisibleIndicesBuffer;
        mResources.mClustersLightCalcOffsetPc.mClustersLightCounts = mResources.mClustersLightCounts;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersLightCalcOffset].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::ComputeStorageRead
        );
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersActiveIndicesBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mLightsVisibleIndicesBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightCounts, SwDependency::BufferDepType::ComputeStorageReadWrite);
    }

    // Clusters Light Prefix Sum Offset
    {
        mResources.mClustersLightPrefixSumOffsetPc.mClustersLightCounts = mResources.mClustersLightCounts;
        mResources.mClustersLightPrefixSumOffsetPc.mClustersLightOffsetsBuffer = mResources.mClustersLightOffsetsBuffer;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersLightPrefixSumOffset].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(&mResources.mClustersLightCounts, SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightOffsetsBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Clusters Light Select
    {
        mResources.mClustersLightSelectPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mClustersLightSelectPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mClustersLightSelectPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mClustersLightSelectPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mClustersLightSelectPc.mClustersBuffer = mResources.mClustersBuffer;
        mResources.mClustersLightSelectPc.mClustersActiveIndicesBuffer = mResources.mClustersActiveIndicesBuffer;
        mResources.mClustersLightSelectPc.mLightsVisibleIndicesBuffer = mResources.mLightsVisibleIndicesBuffer;
        mResources.mClustersLightSelectPc.mClustersLightIndicesBuffer = mResources.mClustersLightIndicesBuffer;
        mResources.mClustersLightSelectPc.mClustersLightCounts = mResources.mClustersLightCounts;
        mResources.mClustersLightSelectPc.mClustersLightOffsetsBuffer = mResources.mClustersLightOffsetsBuffer;
        mResources.mClustersLightSelectPc.mClustersLightWriteCursorsBuffer = mResources.mClustersLightWriteCursorsBuffer;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingClustersLightSelect].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::ComputeStorageRead
        );
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersActiveIndicesBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mLightsVisibleIndicesBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mClustersLightOffsetsBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightWriteCursorsBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mClustersLightIndicesBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Shadows Cull
    {
        mResources.mShadowsCullPc.mShadowsPreRcsBuffer = mResources.mShadowsPreRcsBuffer;
        mResources.mShadowsCullPc.mRisBuffer = mScene.getRisBuffer();
        mResources.mShadowsCullPc.mShadowsRisIndicesBuffer = mResources.mShadowsRisIndicesBuffer;
        mResources.mShadowsCullPc.mShadowsViewsBuffer = mResources.mShadowsViewsBuffer;
        mResources.mShadowsCullPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mShadowsCullPc.mBoundsBuffer = mScene.getBoundsBuffer();
        mResources.mShadowsCullPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mShadowsCullPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mShadowsCullPc.mLightsFrustumsBuffer = mResources.mLightsFrustumsBuffer;
        mResources.mShadowsCullPc.mNumOpaqueRcsPerShadowView = mNumOpaqueRcsPerShadowView;
        mResources.mShadowsCullPc.mNumMaskRcsPerShadowView = mNumMaskRcsPerShadowView;
        mResources.mShadowsCullPc.mNumRisPerShadowView = mScene.getRis().size();
        mResources.mShadowsCullPc.mShadowsRisLimit = mScene.getRis().size() * MAX_NUM_SHADOW_VIEWS;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingShadowsCull].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(&mResources.mShadowsPreRcsBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsPreRcsBuffer, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mReadBuffers.emplace_back(&mScene.getRisBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsRisIndicesBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
        d.mReadBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getBoundsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mLightsFrustumsBuffer, SwDependency::BufferDepType::ComputeStorageRead);
    }

    // Shadows Compact
    {
        mResources.mShadowsCompactPc.mShadowsPreRcsBuffer = mResources.mShadowsPreRcsBuffer;
        mResources.mShadowsCompactPc.mShadowsPostRcsBuffer = mResources.mShadowsPostRcsBuffer;
        mResources.mShadowsCompactPc.mShadowsRcsCount = mResources.mShadowsRcsCount;
        mResources.mShadowsCompactPc.mNumOpaqueRcsPerShadowView = mNumOpaqueRcsPerShadowView;
        mResources.mShadowsCompactPc.mNumMaskRcsPerShadowView = mNumMaskRcsPerShadowView;
        mResources.mShadowsCompactPc.mShadowsPreRcsLimit = (mNumOpaqueRcsPerShadowView + mNumMaskRcsPerShadowView) * MAX_NUM_SHADOW_VIEWS;

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingShadowsCompact].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(&mResources.mShadowsPreRcsBuffer, SwDependency::BufferDepType::ComputeStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsRcsCount, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsRcsCount, SwDependency::BufferDepType::ComputeStorageReadWrite);
        d.mWriteBuffers.emplace_back(&mResources.mShadowsPostRcsBuffer, SwDependency::BufferDepType::ComputeStorageWrite);
    }

    // Shadows Draw
    {
        mResources.mShadowsDrawPc.mShadowsRcsBuffer = mResources.mShadowsPostRcsBuffer;
        mResources.mShadowsDrawPc.mShadowsRisIndicesBuffer = mResources.mShadowsRisIndicesBuffer;
        mResources.mShadowsDrawPc.mShadowsViewsBuffer = mResources.mShadowsViewsBuffer;
        mResources.mShadowsDrawPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mShadowsDrawPc.mVertexBuffer = mScene.getVertexBuffer();
        mResources.mShadowsDrawPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mShadowsDrawPc.mInstancesBuffer = mScene.getInstancesBuffer();
        mResources.mShadowsDrawPc.mMaterialConstantsBuffer = mScene.getMaterialConstantsBuffer();
        mResources.mShadowsDrawPc.mNumRisPerShadowView = static_cast<std::uint32_t>(mScene.getRis().size());

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingShadowsDraw].getDeps();
        d.clear();
        d.mWriteImages.emplace_back(&mResources.mDirectionalShadowMaps, SwDependency::ImageDepType::DepthAttachmentReadWrite);
        d.mWriteImages.emplace_back(&mResources.mPointShadowMaps, SwDependency::ImageDepType::DepthAttachmentReadWrite);
        d.mWriteImages.emplace_back(&mResources.mSpotShadowMaps, SwDependency::ImageDepType::DepthAttachmentReadWrite);
        d.mReadBuffers.emplace_back(&mResources.mShadowsViewsBuffer, SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsPostRcsBuffer, SwDependency::BufferDepType::IndirectRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsPostRcsBuffer, SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsRcsCount, SwDependency::BufferDepType::IndirectRead);
        d.mReadBuffers.emplace_back(&mResources.mShadowsRisIndicesBuffer, SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getVertexBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getMaterialConstantsBuffer(), SwDependency::BufferDepType::VertexAndFragmentShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getIndexBuffer(), SwDependency::BufferDepType::IndexRead);
    }

    // Lights Draw
    {
        mResources.mLightsDrawPc.mFrameBuffer = SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer();
        mResources.mLightsDrawPc.mMarkerVertexBuffer = mResources.mMarkerVertexBuffer;
        mResources.mLightsDrawPc.mLightsBuffer = mScene.getLightsBuffer();
        mResources.mLightsDrawPc.mNodeTransformsBuffer = mScene.getNodeTransformsBuffer();
        mResources.mLightsDrawPc.mInstancesBuffer = mScene.getInstancesBuffer();

        SwDependency& d = mScene.mPasses[SwPass::Type::LightingLightsDraw].getDeps();
        d.clear();
        d.mWriteImages.emplace_back(&SwRenderer::sRendererContext.mSwapchain->getDrawImage(), SwDependency::ImageDepType::ColorAttachmentReadWrite);
        d.mReadImages.emplace_back(&SwRenderer::sRendererContext.mSwapchain->getDepthImage(), SwDependency::ImageDepType::DepthAttachmentReadWrite);
        d.mReadBuffers.emplace_back(
            &SwRenderer::sRendererContext.mSwapchain->getCurrentFrame().getDataBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead
        );
        d.mReadBuffers.emplace_back(&mResources.mMarkerVertexBuffer, SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mResources.mMarkerIndexBuffer, SwDependency::BufferDepType::IndexRead);
        d.mReadBuffers.emplace_back(&mScene.getLightsBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getNodeTransformsBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
        d.mReadBuffers.emplace_back(&mScene.getInstancesBuffer(), SwDependency::BufferDepType::VertexShaderStorageRead);
    }
}