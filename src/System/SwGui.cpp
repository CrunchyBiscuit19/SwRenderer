#include <Renderer/SwEvents.h>
#include <Renderer/SwRenderer.h>
#include <Renderer/SwSwapchain.h>
#include <Scene/SwScene.h>
#include <System/SwGui.h>
#include <System/SwInput.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <imgui_internal.h>

#include <format>
#include <glm/gtc/type_ptr.hpp>
#include <magic_enum.hpp>
#include <numeric>
#include <ranges>
#include <vulkan/vulkan_raii.hpp>

SwGui::System::System(SwScene& scene) : SwSystem(scene) {}

void SwGui::System::initializeResources() {
    ImGui::CreateContext();
    ImGui_ImplSDL3_InitForVulkan(SwRenderer::sRendererContext.mSwapchain->getWindowPtr());

    vk::PipelineRenderingCreateInfo pipelineRenderingCreateInfo;
    pipelineRenderingCreateInfo.colorAttachmentCount = 1;
    pipelineRenderingCreateInfo.pColorAttachmentFormats = &SwSwapchain::SRGB_FORMAT;
    pipelineRenderingCreateInfo.depthAttachmentFormat = SwSwapchain::DEPTH_FORMAT;

    std::array<SwPoolSizeRatio, 1> ratios{
        {vk::DescriptorType::eCombinedImageSampler, 1000},
    };
    mResources.mDescriptorPool = SwRenderer::sRendererContext.mDescriptorAllocator->createDescriptorPool(ratios, 100);

    ImGui_ImplVulkan_InitInfo initInfo = {};
    initInfo.Instance = **SwRenderer::sRendererContext.mInstance;
    initInfo.PhysicalDevice = **SwRenderer::sRendererContext.mChosenGPU;
    initInfo.Device = **SwRenderer::sRendererContext.mDevice;
    initInfo.Queue = **SwRenderer::sRendererContext.mGraphicsQueue;
    initInfo.DescriptorPool = mResources.mDescriptorPool.getHandle();
    initInfo.MinImageCount = SwSwapchain::NUM_SWAPCHAIN_IMAGES;
    initInfo.ImageCount = SwSwapchain::NUM_SWAPCHAIN_IMAGES;
    initInfo.UseDynamicRendering = true;
    initInfo.MSAASamples = static_cast<VkSampleCountFlagBits>(vk::SampleCountFlagBits::e1);
    initInfo.UseDynamicRendering = true;
    initInfo.PipelineRenderingCreateInfo = pipelineRenderingCreateInfo;
    ImGui_ImplVulkan_Init(&initInfo);

    ImGui_ImplVulkan_CreateFontsTexture();
    ImGui_ImplVulkan_DestroyFontsTexture();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigNavCaptureKeyboard = false;

    // Hack solution of applying a gamma correction factor to reduce brightness
    ImGuiStyle& style = ImGui::GetStyle();
    constexpr float gamma = 2.2f;
    for (std::uint32_t i = 0; i < ImGuiCol_COUNT; i++) {
        ImVec4& col = style.Colors[i];
        col.x = pow(col.x, gamma);
        col.y = pow(col.y, gamma);
        col.z = pow(col.z, gamma);
    }

    mResources.mSelectAssetsFileBrowser =
        ImGui::FileBrowser::FileBrowser(ImGuiFileBrowserFlags_MultipleSelection | ImGuiFileBrowserFlags_ConfirmOnEnter, ASSETS_PATH);
    mResources.mSelectAssetsFileBrowser.SetTitle("Select GLTF / GLB File");
    mResources.mSelectAssetsFileBrowser.SetTypeFilters({".glb", ".gltf"});

    mResources.mSelectSkyboxFileBrowser = ImGui::FileBrowser::FileBrowser(0, SKYBOXES_PATH);
    mResources.mSelectSkyboxFileBrowser.SetTitle("Select HDR / EXR Skybox Image");
    mResources.mSelectSkyboxFileBrowser.SetTypeFilters({".hdr", ".exr"});

    mResources.mGuiComponents[SwGuiComponent::Camera] = [this]() {
        ImGui::Text("Camera Mode: %s", magic_enum::enum_name(mScene.getCamera().getMovementMode()).data());
        ImGui::Text("Mouse Mode: %s", (mScene.getCamera().getRelativeMode() ? "RELATIVE" : "NORMAL"));
        glm::vec3 camPos = mScene.getCamera().getPosition();
        ImGui::Text("Position: [%.1f, %.1f, %.1f]", camPos.x, camPos.y, camPos.z);
        ImGui::Text("Pitch & Yaw: [%.1f, %.1f]", mScene.getCamera().getPitch(), mScene.getCamera().getYaw());
        ImGui::Text("Speed: %.2f / %.2f", mScene.getCamera().getSpeed(), SwCamera::MAX_CAMERA_SPEED);
    };
    mResources.mGuiComponents[SwGuiComponent::Assets] = [this]() {
        ImGui::Indent();

        for (auto& asset : mScene.getAssets() | std::views::values) {
            if (asset.isStandaloneLight()) continue;
            const auto name = asset.getName();
            ImGui::PushStyleColor(ImGuiCol_Header, static_cast<ImVec4>(IMGUI_HEADER_GREEN));
            if (ImGui::CollapsingHeader(name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::Button(std::format("Add Instance##{}", name).c_str())) {
                    asset.createInstance(mScene.getCamera().getSpawnTransform());
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, static_cast<ImVec4>(IMGUI_BUTTON_RED));
                if (ImGui::Button(std::format("Delete Asset##{}", name).c_str())) {
                    asset.markDelete();
                }
                ImGui::PopStyleColor();

                for (std::uint32_t instanceId : asset.getInstanceIds()) {
                    SwInstance& instance = mScene.getInstance(instanceId);
                    if (ImGui::TreeNode(std::format("{}-{}", name, instance.getId()).c_str())) {
                        ImGui::PushID(std::format("{}-{}", name, instance.getId()).c_str());
                        glm::vec3 translation, rotation, scale;
                        ImGuizmo::DecomposeMatrixToComponents(
                            glm::value_ptr(instance.getData().mTransformMatrix), glm::value_ptr(translation), glm::value_ptr(rotation), glm::value_ptr(scale)
                        );
                        for (std::uint32_t i = 0; i < 3; i++) {
                            rotation[i] = glm::radians(rotation[i]);
                        }
                        ImGui::InputFloat3("Translation", glm::value_ptr(translation), "%.3f", ImGuiInputTextFlags_ReadOnly);
                        ImGui::InputFloat3("Rotation", glm::value_ptr(rotation), "%.3f", ImGuiInputTextFlags_ReadOnly);
                        ImGui::InputFloat3("Scale", glm::value_ptr(scale), "%.3f", ImGuiInputTextFlags_ReadOnly);

                        ImGui::PopID();
                        ImGui::TreePop();
                    }
                }
            }
            ImGui::PopStyleColor();
        }

        ImGui::Unindent();
    };
    mResources.mGuiComponents[SwGuiComponent::Lighting] = [this]() {
        ImGui::Indent();

        if (ImGui::CollapsingHeader("Skybox", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button("Change Skybox")) {
                mResources.mSelectSkyboxFileBrowser.Open();
            }
            ImGui::SameLine();
            if (ImGui::Button("Toggle Skybox")) {
                mScene.getIBLSystem().toggleActive();
            }
            ImGui::SliderFloat("IBL Intensity", mScene.getIBLSystem().getIblIntensityPtr(), 0.f, 2.f, "%.2f");

            SwIBL::Component* iblComponents = mScene.getIBLSystem().getIblComponentsPtr();
            ImGui::TextUnformatted("IBL Components");
            if (ImGui::RadioButton("Diffuse", *iblComponents == SwIBL::Component::Diffuse)) {
                *iblComponents = SwIBL::Component::Diffuse;
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Specular", *iblComponents == SwIBL::Component::Specular)) {
                *iblComponents = SwIBL::Component::Specular;
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Both", *iblComponents == (SwIBL::Component::Diffuse | SwIBL::Component::Specular))) {
                *iblComponents = SwIBL::Component::Diffuse | SwIBL::Component::Specular;
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("None", *iblComponents == SwIBL::Component::None)) {
                *iblComponents = SwIBL::Component::None;
            }
        }

        mResources.mSelectSkyboxFileBrowser.Display();
        if (mResources.mSelectSkyboxFileBrowser.HasSelected()) {
            std::filesystem::path selectedSkyboxFile = mResources.mSelectSkyboxFileBrowser.GetSelected();
            mScene.getIBLSystem().reinitializeOnUpdate(selectedSkyboxFile);
            mResources.mSelectSkyboxFileBrowser.ClearSelected();
        }

        if (ImGui::CollapsingHeader("Tone-Mapping", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Exposure", mScene.getPostProcessSystem().getExposurePtr(), 0.f, 8.f, "%.2f");
        }

        if (ImGui::CollapsingHeader("Lights", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::TextUnformatted("Spawn Light:");
            ImGui::SameLine();
            if (ImGui::Button("Directional")) {
                mScene.spawnStandaloneLight(SwLight::Type::Directional);
            }
            ImGui::SameLine();
            if (ImGui::Button("Point")) {
                mScene.spawnStandaloneLight(SwLight::Type::Point);
            }
            ImGui::SameLine();
            if (ImGui::Button("Spot")) {
                mScene.spawnStandaloneLight(SwLight::Type::Spot);
            }

            // Every light in the scene, one entry per instance of its owning asset.
            for (auto& [lightId, light] : mScene.getLights()) {
                SwLight::Params& params = light.getParams();
                SwAsset& owningAsset = mScene.getAsset(light.getAssetId());
                const bool standalone = owningAsset.isStandaloneLight();

                const std::string label = std::format("{}{} Light {}", standalone ? "" : "[Asset] ", magic_enum::enum_name(params.mType), light.getId());
                ImGui::PushID(label.c_str());
                if (ImGui::TreeNode(label.c_str())) {
                    bool edited = false;
                    edited |= ImGui::ColorEdit3("Color", glm::value_ptr(params.mColor));
                    edited |= ImGui::SliderFloat("Intensity", &params.mIntensity, 0.f, 100.f, "%.1f");
                    if (params.mType != SwLight::Type::Directional) {
                        // Range is a soft cutoff that only bites as the surface distance approaches it.
                        // Slider reaches small values (logarithmic) where shrinking the range visibly tightens the light.
                        edited |= ImGui::SliderFloat("Range", &params.mRange, 0.1f, 100.f, "%.2f", ImGuiSliderFlags_Logarithmic);
                    }

                    // Asset lights transform with their owning asset, so only standalone lights expose transform controls.
                    if (standalone) {
                        SwInstance& instance = mScene.getInstance(light.getInstanceId());
                        glm::mat4& transform = instance.getData().mTransformMatrix;
                        glm::vec3 translation, rotation, scale;
                        ImGuizmo::DecomposeMatrixToComponents(
                            glm::value_ptr(transform), glm::value_ptr(translation), glm::value_ptr(rotation), glm::value_ptr(scale)
                        );

                        bool transformEdited = false;
                        switch (params.mType) {
                            case SwLight::Type::Directional: {
                                const glm::mat4& nodeTransform = owningAsset.getNodes()[light.getRelativeNodeIndex()]->getWorldTransform();
                                const glm::vec3 toLight = -light.worldDirection(transform, nodeTransform);
                                float azimuth = glm::degrees(std::atan2(toLight.z, toLight.x));
                                float elevation = glm::degrees(std::atan2(toLight.y, glm::length(glm::vec2(toLight.x, toLight.z))));

                                // Azimuth is read back from the direction, so elevation stops just short of vertical where azimuth would be lost.
                                constexpr float maxElevation = 89.9f;
                                transformEdited |= ImGui::SliderFloat("Azimuth", &azimuth, -180.f, 180.f, "%.1f deg");
                                transformEdited |=
                                    ImGui::SliderFloat("Elevation", &elevation, -maxElevation, maxElevation, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);

                                if (transformEdited) {
                                    const float azimuthRad = glm::radians(azimuth);
                                    const float elevationRad = glm::radians(glm::clamp(elevation, -maxElevation, maxElevation));
                                    const glm::vec3 newToLight{
                                        std::cos(azimuthRad) * std::cos(elevationRad), std::sin(elevationRad), std::sin(azimuthRad) * std::cos(elevationRad)
                                    };
                                    const glm::vec3 unrotatedDirection = light.worldDirection(glm::mat4(1.f), nodeTransform);
                                    transform = glm::translate(glm::mat4(1.f), translation) * glm::toMat4(glm::rotation(unrotatedDirection, -newToLight)) *
                                                glm::scale(glm::mat4(1.f), scale);
                                }
                                break;
                            }
                            case SwLight::Type::Point:
                                transformEdited |= ImGui::DragFloat3("Position", glm::value_ptr(translation), 0.1f);
                                break;
                            case SwLight::Type::Spot:
                                transformEdited |= ImGui::DragFloat3("Rotation", glm::value_ptr(rotation), 1.f);
                                transformEdited |= ImGui::DragFloat3("Position", glm::value_ptr(translation), 0.1f);
                                break;
                        }

                        if (transformEdited) {
                            if (params.mType != SwLight::Type::Directional) {
                                ImGuizmo::RecomposeMatrixFromComponents(
                                    glm::value_ptr(translation), glm::value_ptr(rotation), glm::value_ptr(scale), glm::value_ptr(transform)
                                );
                            }
                            owningAsset.setReloadInstancesFlag(true);
                            edited = true;
                        }

                        ImGui::PushStyleColor(ImGuiCol_Button, static_cast<ImVec4>(IMGUI_BUTTON_RED));
                        if (ImGui::Button("Remove")) {
                            instance.markDelete();
                        }
                        ImGui::PopStyleColor();
                    }

                    if (edited) {
                        mScene.mFlags.mLightEdited = true;
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }

        if (ImGui::CollapsingHeader("Shadow Depth Bias", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::DragFloat("Directional Constant Factor", &mScene.getLightingSystem().getShadowsDirectionalDepthBiasConstantFactor(), 64.f);
            ImGui::DragFloat("Point Constant Factor", &mScene.getLightingSystem().getShadowsPointDepthBiasConstantFactor(), 64.f);
            ImGui::DragFloat("Spot Constant Factor", &mScene.getLightingSystem().getShadowsSpotDepthBiasConstantFactor(), 64.f);
            ImGui::DragFloat("Directional Slope Factor", &mScene.getLightingSystem().getShadowsDirectionalDepthBiasSlopeFactor(), 0.05f);
            ImGui::DragFloat("Point and Spot Slope Factor", &mScene.getLightingSystem().getShadowsDepthBiasSlopeFactor(), 0.05f);
            ImGui::DragFloat("Clamp", &mScene.getLightingSystem().getShadowsDepthBiasClamp(), 0.0001f, 0.f, 0.f, "%.5f");
        }

        ImGui::Unindent();
    };
    mResources.mGuiComponents[SwGuiComponent::Effects] = [this]() { ImGui::Checkbox("Toggle FXAA", mScene.getPostProcessSystem().getFXAAActivePtr()); };
    mResources.mGuiComponents[SwGuiComponent::Stats] = [this]() {
        const float frameTime = SwRenderer::sRendererContext.mStats->mFrameTime;

        const float fps = 1000.f / frameTime;

        constexpr std::size_t frameTimeHistorySize = 120;
        static std::array<float, frameTimeHistorySize> frameTimeHistory{};
        static std::array<float, frameTimeHistorySize> fpsHistory{};
        static std::size_t frameTimeHistoryOffset = 0;
        frameTimeHistory[frameTimeHistoryOffset] = frameTime;
        fpsHistory[frameTimeHistoryOffset] = fps;
        frameTimeHistoryOffset = (frameTimeHistoryOffset + 1) % frameTimeHistorySize;

        const float maxFrameTime = *std::ranges::max_element(frameTimeHistory);
        const float maxFps = *std::ranges::max_element(fpsHistory);

        // Averaging over the history smooths the per-frame jitter so the readout stays legible at runtime.
        const float avgFrameTime = std::reduce(frameTimeHistory.begin(), frameTimeHistory.end()) / frameTimeHistorySize;
        const float avgFps = std::reduce(fpsHistory.begin(), fpsHistory.end()) / frameTimeHistorySize;
        const std::string frameTimeOverlay = std::format("Avg {:.2f} ms", avgFrameTime);
        const std::string fpsOverlay = std::format("Avg {:.0f} FPS", avgFps);

        ImGui::Text("VALIDATION MODE: %s", magic_enum::enum_name(SwRenderer::VALIDATION_MODE).data());
        ImGui::Text("Frame Time");
        ImGui::PlotLines(
            "##FrameTimeGraph",
            frameTimeHistory.data(),
            static_cast<int>(frameTimeHistorySize),
            static_cast<int>(frameTimeHistoryOffset),
            frameTimeOverlay.c_str(),
            0.f,
            maxFrameTime * 1.2f,
            ImVec2(0.f, 60.f)
        );
        ImGui::Text("FPS");
        ImGui::PlotLines(
            "##FpsGraph",
            fpsHistory.data(),
            static_cast<int>(frameTimeHistorySize),
            static_cast<int>(frameTimeHistoryOffset),
            fpsOverlay.c_str(),
            0.f,
            maxFps * 1.2f,
            ImVec2(0.f, 60.f)
        );
        ImGui::Text("Draws: %i", SwRenderer::sRendererContext.mStats->mNumDrawCall);
        ImGui::Text("Pre-Cull Render Items: %i", SwRenderer::sRendererContext.mStats->mNumInitialRis);
        ImGui::Text("Post-Cull Render Items: %i", *static_cast<std::uint32_t*>(SwRenderer::sRendererContext.mStats->mRisPublishedCount.getMappedPtr()));
        ImGui::Checkbox("Freeze Culling", mScene.getCullSystem().getFreezePtr());
        if (ImGui::Button("Create Render Graph")) {
            mScene.getRenderGraph().requestRenderGraph();
        }
    };
    mResources.mGuiComponents[SwGuiComponent::Controls] = [this]() {
        SwInput::System& input = mScene.getInputSystem();
        for (const std::string& action : input.getActionOrder()) {
            const SwInput::SwBinding* binding = input.getBinding(action);
            if (binding == nullptr || binding->mDescription.empty()) continue;
            ImGui::Text("[%s] %s", input.bindingLabel(action).c_str(), binding->mDescription.c_str());
        }
        ImGui::Text("[Mouse Scroll] Control Camera Speed");
    };
}

void SwGui::System::initializePasses() {
    // Gui
    mScene.insertPass(SwPass::Type::Gui, [&](vk::CommandBuffer cmd) {
        const vk::RenderingInfo renderInfo = SwPass::generateRenderingInfo(
            SwRenderer::sRendererContext.mSwapchain->getWindowExtent2D(),
            SwRenderer::sRendererContext.mSwapchain->getCurrentSwapchainImage().generateRenderingAttachment(vk::AttachmentLoadOp::eDontCare),
            nullptr
        );
        cmd.beginRendering(renderInfo);
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
        cmd.endRendering();
    });
}

void SwGui::System::refresh() {
    SwInput::System& input = mScene.getInputSystem();

    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    if (!ImGui::GetIO().WantCaptureKeyboard) {
        if (input.wasTriggered(SwInput::TOGGLE_GUI)) mCollapsed = !mCollapsed;
        if (input.wasTriggered(SwInput::CYCLE_TRANSFORM)) mScene.getPickSystem().changePickOperation();
        if (input.wasTriggered(SwInput::IMPORT_ASSET)) {
            mResources.mSelectAssetsFileBrowser.Open();
            mScene.getCamera().setRelativeMode(false);
        }
    }

    createDockSpace();
    createOptionsWindow();
    mScene.getPickSystem().generatePickFrame();

    mResources.mSelectAssetsFileBrowser.Display();
    if (mResources.mSelectAssetsFileBrowser.HasSelected()) {
        auto selectedFiles = mResources.mSelectAssetsFileBrowser.GetMultiSelected();
        mScene.loadAssets(selectedFiles);
        mResources.mSelectAssetsFileBrowser.ClearSelected();
    }

    ImGui::Render();

    SwSystem::refresh();
}

void SwGui::System::refreshDataUsage() {
    // Gui
    {
        SwDependency& d = mScene.mPasses[SwPass::Type::Gui].getDeps();
        d.clear();
        d.mReadBuffers.emplace_back(&SwRenderer::sRendererContext.mStats->mRisPublishedCount, SwDependency::BufferDepType::HostRead);
        d.mWriteImages.emplace_back(&SwRenderer::sRendererContext.mSwapchain->getCurrentSwapchainImage(), SwDependency::ImageDepType::ColorAttachmentReadWrite);
    }
}

void SwGui::System::createDockSpace() {
    static ImGuiDockNodeFlags dockSpaceFlags = ImGuiDockNodeFlags_NoDockingOverCentralNode | ImGuiDockNodeFlags_PassthruCentralNode;
    static ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                          ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                                          ImGuiWindowFlags_NoBackground;

    ImGuiViewport* mainViewport = ImGui::GetMainViewport();

    ImGui::SetNextWindowPos(mainViewport->WorkPos);
    ImGui::SetNextWindowSize(mainViewport->WorkSize);
    ImGui::SetNextWindowViewport(mainViewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    ImGui::Begin("DockSpace Window", &mCollapsed, windowFlags);
    static ImGuiID mainDockSpace = ImGui::GetID("MainDockSpace");
    ImGui::DockSpace(mainDockSpace, ImVec2(0.0f, 0.0f), dockSpaceFlags);
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void SwGui::System::createOptionsWindow() const {
    if (mCollapsed) return;
    if (!ImGui::Begin("Options", nullptr, ImGuiWindowFlags_NoDecoration)) {
        ImGui::End();
        return;
    }
    if (ImGui::IsWindowCollapsed()) {
        ImGui::End();
        return;
    }
    for (auto& component : mResources.mGuiComponents) {
        if (!ImGui::CollapsingHeader(magic_enum::enum_name(component.first).data())) continue;
        component.second();
    }
    ImGui::End();
}

SwGui::System::~System() {
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
}
