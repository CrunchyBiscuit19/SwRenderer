#pragma once

#include <Data/SwBatch.h>
#include <Data/SwFrustum.h>
#include <Data/SwLight.h>
#include <Resource/SwBuffer.h>
#include <Resource/SwDescriptor.h>
#include <Resource/SwImage.h>
#include <Resource/SwPipeline.h>
#include <Resource/SwPushConstant.h>
#include <Resource/SwSampler.h>
#include <Scene/SwSystem.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>
#include <vulkan/vulkan.hpp>

class SwInstance;

namespace SwLighting {
struct Cluster {
    glm::vec3 mMin{0};
    glm::vec3 mMax{0};
};

struct ShadowView {
    std::uint32_t mLightIndex{0};
    std::uint32_t mFace{0};  // cube face for point lights, cascade for directional, unused (0) for spot
    glm::mat4 mViewProj{1.f};
};

static constexpr std::string_view SHADERS_PATH{SHADERS_DIR "/Lighting"};
static const std::filesystem::path RESET_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "Reset.comp.spv"};
static const std::filesystem::path CLUSTERS_BUILD_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersBuild.comp.spv"};
static const std::filesystem::path CLUSTERS_MARK_ACTIVE_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersMarkActive.comp.spv"};
static const std::filesystem::path CLUSTERS_COMPACT_ACTIVE_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersCompactActive.comp.spv"};
static const std::filesystem::path LIGHTS_CULL_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "LightsCull.comp.spv"};
static const std::filesystem::path LIGHTS_FRUSTUM_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "LightsFrustum.comp.spv"};
static const std::filesystem::path CLUSTERS_LIGHT_CALC_OFFSET_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersLightCalcOffset.comp.spv"};
static const std::filesystem::path CLUSTERS_LIGHT_PREFIX_SUM_OFFSET_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersLightPrefixSumOffset.comp.spv"};
static const std::filesystem::path CLUSTERS_LIGHT_SELECT_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ClustersLightSelect.comp.spv"};
static const std::filesystem::path SHADOWS_CULL_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ShadowsCull.comp.spv"};
static const std::filesystem::path SHADOWS_COMPACT_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ShadowsCompact.comp.spv"};
static const std::filesystem::path SHADOWS_DRAW_VERTEX_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ShadowsDraw.vert.spv"};
static const std::filesystem::path SHADOWS_DRAW_FRAGMENT_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "ShadowsDraw.frag.spv"};
static const std::filesystem::path LIGHTS_DRAW_VERTEX_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "LightsDraw.vert.spv"};
static const std::filesystem::path LIGHTS_DRAW_FRAGMENT_SHADER_PATH{std::filesystem::path(SHADERS_PATH) / "LightsDraw.frag.spv"};

static constexpr float MARKER_RADIUS{0.1f};
static constexpr std::uint32_t MARKER_NUM_RINGS{6};
static constexpr std::uint32_t MARKER_NUM_SEGMENTS{12};
static constexpr std::uint32_t MARKER_NUM_VERTICES{(MARKER_NUM_RINGS + 1) * MARKER_NUM_SEGMENTS};
static constexpr std::uint32_t MARKER_NUM_WIREFRAME_INDICES{MARKER_NUM_RINGS * MARKER_NUM_SEGMENTS * 4};
static constexpr std::uint32_t MARKER_NUM_SOLID_INDICES{MARKER_NUM_RINGS * MARKER_NUM_SEGMENTS * 6};
static constexpr vk::DeviceSize MARKER_VERTEX_BUFFER_SIZE{MARKER_NUM_VERTICES * sizeof(glm::vec3)};
static constexpr vk::DeviceSize MARKER_INDEX_BUFFER_SIZE{(MARKER_NUM_WIREFRAME_INDICES + MARKER_NUM_SOLID_INDICES) * sizeof(std::uint32_t)};

static constexpr std::uint32_t MAX_DIRECTIONAL_SHADOW_MAPS{4};
static constexpr std::uint32_t MAX_POINT_SHADOW_MAPS{4};
static constexpr std::uint32_t MAX_SPOT_SHADOW_MAPS{16};
static constexpr std::uint32_t MAX_NUM_SHADOW_CASTERS{MAX_DIRECTIONAL_SHADOW_MAPS + MAX_POINT_SHADOW_MAPS + MAX_SPOT_SHADOW_MAPS};

static constexpr std::uint32_t NUM_DIRECTIONAL_CASCADES{4};
static constexpr std::uint32_t VIEWS_PER_DIRECTIONAL{NUM_DIRECTIONAL_CASCADES};
static constexpr std::uint32_t VIEWS_PER_POINT{6};
static constexpr std::uint32_t VIEWS_PER_SPOT{1};
static constexpr std::uint32_t NUM_DIRECTIONAL_VIEWS{MAX_DIRECTIONAL_SHADOW_MAPS * VIEWS_PER_DIRECTIONAL};
static constexpr std::uint32_t NUM_POINT_VIEWS{MAX_POINT_SHADOW_MAPS * VIEWS_PER_POINT};
static constexpr std::uint32_t NUM_SPOT_VIEWS{MAX_SPOT_SHADOW_MAPS * VIEWS_PER_SPOT};
static constexpr std::uint32_t DIRECTIONAL_VIEW_BASE{0};
static constexpr std::uint32_t POINT_VIEW_BASE{NUM_DIRECTIONAL_VIEWS};
static constexpr std::uint32_t SPOT_VIEW_BASE{POINT_VIEW_BASE + NUM_POINT_VIEWS};
static constexpr std::uint32_t MAX_NUM_SHADOW_VIEWS{SPOT_VIEW_BASE + NUM_SPOT_VIEWS};

static constexpr std::uint32_t SHADOWS_2D_MAP_WIDTH_HEIGHT{1 << 11};
static constexpr std::uint32_t SHADOWS_CUBEMAP_WIDTH_HEIGHT{1 << 11};

static constexpr std::uint32_t DIRECTIONAL_OPAQUE_RCS_POSITION{0};
static constexpr std::uint32_t DIRECTIONAL_MASK_RCS_POSITION{1};
static constexpr std::uint32_t POINT_OPAQUE_RCS_POSITION{2};
static constexpr std::uint32_t POINT_MASK_RCS_POSITION{3};
static constexpr std::uint32_t SPOT_OPAQUE_RCS_POSITION{4};
static constexpr std::uint32_t SPOT_MASK_RCS_POSITION{5};

static constexpr vk::DeviceSize SHADOWS_VIEWS_BUFFER_SIZE{MAX_NUM_SHADOW_VIEWS * sizeof(ShadowView)};
static constexpr vk::DeviceSize LIGHTS_FRUSTUMS_BUFFER_SIZE{MAX_NUM_SHADOW_VIEWS * sizeof(SwFrustum)};
static constexpr vk::DeviceSize SHADOW_MAP_SLOTS_COUNT_SIZE{SwLight::NUM_TYPES * sizeof(std::uint32_t)};
static constexpr std::uint32_t NUM_SHADOW_RCS_SEGMENTS{6};
static constexpr vk::DeviceSize SHADOWS_RCS_COUNT_SIZE{NUM_SHADOW_RCS_SEGMENTS * sizeof(std::uint32_t)};
static constexpr vk::Format SHADOWS_MAP_FORMAT{vk::Format::eD32Sfloat};

static constexpr glm::uvec3 CLUSTERS_DIMENSIONS{16, 9, 24};
static constexpr std::uint32_t NUM_CLUSTERS{CLUSTERS_DIMENSIONS.x * CLUSTERS_DIMENSIONS.y * CLUSTERS_DIMENSIONS.z};
static constexpr vk::DeviceSize CLUSTERS_BUFFER_SIZE{NUM_CLUSTERS * sizeof(Cluster)};
static constexpr vk::DeviceSize CLUSTERS_ACTIVE_BOOLEANS_BUFFER_SIZE{NUM_CLUSTERS * sizeof(bool)};
static constexpr vk::DeviceSize CLUSTERS_ACTIVE_INDICES_BUFFER_SIZE{(1 + NUM_CLUSTERS) * sizeof(std::uint32_t)};
static constexpr vk::DeviceSize CLUSTERS_LIGHT_COUNTS_SIZE{NUM_CLUSTERS * sizeof(std::uint32_t)};
static constexpr vk::DeviceSize CLUSTERS_LIGHT_OFFSETS_SIZE{NUM_CLUSTERS * sizeof(std::uint32_t)};
static constexpr vk::DeviceSize CLUSTERS_LIGHT_WRITE_CURSORS_SIZE{NUM_CLUSTERS * sizeof(std::uint32_t)};

static constexpr float SHADOWS_DIRECTIONAL_DEPTH_BIAS_CONSTANT_FACTOR{-128.f};
static constexpr float SHADOWS_POINT_DEPTH_BIAS_CONSTANT_FACTOR{-128.f};
static constexpr float SHADOWS_SPOT_DEPTH_BIAS_CONSTANT_FACTOR{-128.f};
static constexpr float SHADOWS_DIRECTIONAL_DEPTH_BIAS_SLOPE_FACTOR{-3.f};  // covers the reach of the PCF kernel in texels
static constexpr float SHADOWS_DEPTH_BIAS_SLOPE_FACTOR{-1.5f};
static constexpr float SHADOWS_DEPTH_BIAS_CLAMP{0.f};

struct ResetPC : SwPC<ResetPC> {
    vk::DeviceAddress mShadowsPreRcsBuffer{0};
    std::uint32_t mShadowsRcsLimit{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersBuildPC : SwPC<ClustersBuildPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mClustersBuffer{0};
    glm::mat4 mInvProj{1.f};
    glm::uvec2 mTargetSize{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersMarkActivePC : SwPC<ClustersMarkActivePC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mClustersBuffer{0};
    vk::DeviceAddress mClustersActiveBooleansBuffer{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersCompactActivePC : SwPC<ClustersCompactActivePC> {
    vk::DeviceAddress mClustersActiveIndicesBuffer{0};
    vk::DeviceAddress mClustersActiveBooleansBuffer{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct LightsCullPC : SwPC<LightsCullPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mLightsVisibleIndicesBuffer{0};
    vk::DeviceAddress mShadowsViewsBuffer{0};
    vk::DeviceAddress mShadowMapSlotsCount{0};
    std::uint32_t mLightsCount{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct LightsFrustumPC : SwPC<LightsFrustumPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mShadowsViewsBuffer{0};
    vk::DeviceAddress mLightsFrustumsBuffer{0};
    std::uint32_t mShadowViewsLimit{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersLightCalcOffsetPC : SwPC<ClustersLightCalcOffsetPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mClustersBuffer{0};
    vk::DeviceAddress mClustersActiveIndicesBuffer{0};
    vk::DeviceAddress mLightsVisibleIndicesBuffer{0};
    vk::DeviceAddress mClustersLightCounts{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersLightPrefixSumOffsetPC : SwPC<ClustersLightPrefixSumOffsetPC> {
    vk::DeviceAddress mClustersLightCounts{0};
    vk::DeviceAddress mClustersLightOffsetsBuffer{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ClustersLightSelectPC : SwPC<ClustersLightSelectPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mClustersBuffer{0};
    vk::DeviceAddress mClustersActiveIndicesBuffer{0};
    vk::DeviceAddress mLightsVisibleIndicesBuffer{0};
    vk::DeviceAddress mClustersLightIndicesBuffer{0};
    vk::DeviceAddress mClustersLightCounts{0};
    vk::DeviceAddress mClustersLightOffsetsBuffer{0};
    vk::DeviceAddress mClustersLightWriteCursorsBuffer{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ShadowsCompactPC : SwPC<ShadowsCompactPC> {
    vk::DeviceAddress mShadowsPreRcsBuffer{0};
    vk::DeviceAddress mShadowsPostRcsBuffer{0};
    vk::DeviceAddress mShadowsRcsCount{0};
    std::uint32_t mNumOpaqueRcsPerShadowView{0};
    std::uint32_t mNumMaskRcsPerShadowView{0};
    std::uint32_t mShadowsPreRcsLimit{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ShadowsCullPC : SwPC<ShadowsCullPC> {
    vk::DeviceAddress mShadowsPreRcsBuffer{0};
    vk::DeviceAddress mRisBuffer{0};
    vk::DeviceAddress mShadowsRisIndicesBuffer{0};
    vk::DeviceAddress mShadowsViewsBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mBoundsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mLightsFrustumsBuffer{0};
    std::uint32_t mNumOpaqueRcsPerShadowView{0};
    std::uint32_t mNumMaskRcsPerShadowView{0};
    std::uint32_t mNumRisPerShadowView{0};
    std::uint32_t mShadowsRisLimit{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eCompute;
};

struct ShadowDrawPC : SwPC<ShadowDrawPC> {
    vk::DeviceAddress mShadowsRcsBuffer{0};
    vk::DeviceAddress mShadowsRisIndicesBuffer{0};
    vk::DeviceAddress mShadowsViewsBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mVertexBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};
    vk::DeviceAddress mMaterialConstantsBuffer{0};
    std::uint32_t mNumRisPerShadowView{0};
    std::uint32_t mRcsBase{0};
    std::uint32_t mShadowViewBase{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
};

struct LightsDrawPC : SwPC<LightsDrawPC> {
    vk::DeviceAddress mFrameBuffer{0};
    vk::DeviceAddress mMarkerVertexBuffer{0};
    vk::DeviceAddress mLightsBuffer{0};
    vk::DeviceAddress mNodeTransformsBuffer{0};
    vk::DeviceAddress mInstancesBuffer{0};

    static constexpr vk::ShaderStageFlags sStages = vk::ShaderStageFlagBits::eVertex;
};

struct Resources {
    static SwDescriptorLayout sShadowsConsumeDescriptorLayout;

    static void init();
    static void cleanup();

    SwDepthImage2D mDirectionalShadowMaps;
    SwDepthImageCubemap mPointShadowMaps;
    SwDepthImage2D mSpotShadowMaps;
    SwSampler mShadowsMapsSampler;
    SwDescriptorSet mShadowsMapsDescriptorSet;

    SwAllocatedBuffer mLightsVisibleIndicesBuffer;  // 1st 4 bytes as count
    SwAllocatedBuffer mLightsFrustumsBuffer;
    SwAllocatedBuffer mShadowsViewsBuffer;
    SwAllocatedBuffer mShadowsPreRcsBuffer;
    SwAllocatedBuffer mShadowsPostRcsBuffer;
    SwAllocatedBuffer mShadowsRcsCount;
    SwAllocatedBuffer mShadowsRisIndicesBuffer;
    SwAllocatedBuffer mShadowMapSlotsCount;

    SwAllocatedBuffer mClustersBuffer;
    SwAllocatedBuffer mClustersActiveBooleansBuffer;
    SwAllocatedBuffer mClustersActiveIndicesBuffer;  // 1st 4 bytes as count
    SwAllocatedBuffer mClustersLightIndicesBuffer;
    SwAllocatedBuffer mClustersLightCounts;
    SwAllocatedBuffer mClustersLightOffsetsBuffer;
    SwAllocatedBuffer mClustersLightWriteCursorsBuffer;

    ResetPC mResetPc;
    SwPipelineLayout mResetPipelineLayout;
    SwComputePipelineBundle mResetPipelineBundle;

    ClustersBuildPC mClustersBuildPc;
    SwPipelineLayout mClustersBuildPipelineLayout;
    SwComputePipelineBundle mClustersBuildPipelineBundle;

    ClustersMarkActivePC mClustersMarkActivePc;
    SwDescriptorLayout mClustersMarkActiveDescriptorLayout;
    SwDescriptorSet mClustersMarkActiveDescriptorSet;
    SwPipelineLayout mClustersMarkActivePipelineLayout;
    SwComputePipelineBundle mClustersMarkActivePipelineBundle;

    ClustersCompactActivePC mClustersCompactActivePc;
    SwPipelineLayout mClustersCompactActivePipelineLayout;
    SwComputePipelineBundle mClustersCompactActivePipelineBundle;

    LightsCullPC mLightsCullPc;
    SwPipelineLayout mLightsCullPipelineLayout;
    SwComputePipelineBundle mLightsCullPipelineBundle;

    LightsFrustumPC mLightsFrustumPc;
    SwPipelineLayout mLightsFrustumPipelineLayout;
    SwComputePipelineBundle mLightsFrustumPipelineBundle;

    ClustersLightCalcOffsetPC mClustersLightCalcOffsetPc;
    SwPipelineLayout mClustersLightCalcOffsetPipelineLayout;
    SwComputePipelineBundle mClustersLightCalcOffsetPipelineBundle;

    ClustersLightPrefixSumOffsetPC mClustersLightPrefixSumOffsetPc;
    SwPipelineLayout mClustersLightPrefixSumOffsetPipelineLayout;
    SwComputePipelineBundle mClustersLightPrefixSumOffsetPipelineBundle;

    ClustersLightSelectPC mClustersLightSelectPc;
    SwPipelineLayout mClustersLightSelectPipelineLayout;
    SwComputePipelineBundle mClustersLightSelectPipelineBundle;

    ShadowsCullPC mShadowsCullPc;
    SwPipelineLayout mShadowsCullPipelineLayout;
    SwComputePipelineBundle mShadowsCullPipelineBundle;

    ShadowsCompactPC mShadowsCompactPc;
    SwPipelineLayout mShadowsCompactPipelineLayout;
    SwComputePipelineBundle mShadowsCompactPipelineBundle;

    ShadowDrawPC mShadowsDrawPc;
    SwPipelineLayout mShadowsDrawPipelineLayout;
    SwGraphicsPipelineBundle mShadowsDrawOpaquePipelineBundle;
    SwGraphicsPipelineBundle mShadowsDrawMaskedPipelineBundle;

    // One sphere shared by every point and spot light.
    SwAllocatedBuffer mMarkerVertexBuffer;
    SwAllocatedBuffer mMarkerIndexBuffer;  // wireframe line indices followed by solid triangle indices
    LightsDrawPC mLightsDrawPc;
    SwPipelineLayout mLightsDrawPipelineLayout;
    SwGraphicsPipelineBundle mLightsDrawPipelineBundle;
};

class System : public SwSystem, public SwSystem::Resizable {
private:
    Resources mResources;

    std::uint32_t mNumOpaqueRcsPerShadowView{0};
    std::uint32_t mNumMaskRcsPerShadowView{0};
    std::uint32_t mNumTotalRcsPerShadowView{0};

    float mShadowsDirectionalDepthBiasConstantFactor{SHADOWS_DIRECTIONAL_DEPTH_BIAS_CONSTANT_FACTOR};
    float mShadowsPointDepthBiasConstantFactor{SHADOWS_POINT_DEPTH_BIAS_CONSTANT_FACTOR};
    float mShadowsSpotDepthBiasConstantFactor{SHADOWS_SPOT_DEPTH_BIAS_CONSTANT_FACTOR};
    float mShadowsDirectionalDepthBiasSlopeFactor{SHADOWS_DIRECTIONAL_DEPTH_BIAS_SLOPE_FACTOR};
    float mShadowsDepthBiasSlopeFactor{SHADOWS_DEPTH_BIAS_SLOPE_FACTOR};
    float mShadowsDepthBiasClamp{SHADOWS_DEPTH_BIAS_CLAMP};

    void initializeResources() override;
    void initializePasses() override;
    void refreshDataUsage() override;

    void reInitializeOnResize() override;


public:
    System(SwScene& scene);

    void regenerateShadowsRcs(vk::DeviceSize opaqueRcsOffset, vk::DeviceSize opaqueRcsBytes, vk::DeviceSize maskRcsOffset, vk::DeviceSize maskRcsBytes);

    inline SwDescriptorSet& getShadowsMapsDescriptorSet() { return mResources.mShadowsMapsDescriptorSet; }

    inline Resources& getResources() { return mResources; }

    inline float& getShadowsDirectionalDepthBiasConstantFactor() { return mShadowsDirectionalDepthBiasConstantFactor; }
    inline float& getShadowsPointDepthBiasConstantFactor() { return mShadowsPointDepthBiasConstantFactor; }
    inline float& getShadowsSpotDepthBiasConstantFactor() { return mShadowsSpotDepthBiasConstantFactor; }
    inline float& getShadowsDirectionalDepthBiasSlopeFactor() { return mShadowsDirectionalDepthBiasSlopeFactor; }
    inline float& getShadowsDepthBiasSlopeFactor() { return mShadowsDepthBiasSlopeFactor; }
    inline float& getShadowsDepthBiasClamp() { return mShadowsDepthBiasClamp; }
};

}  // namespace SwLighting
