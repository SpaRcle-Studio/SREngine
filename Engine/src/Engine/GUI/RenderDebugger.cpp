//
// Created by Monika on 22.12.2026.
//

#include <Engine/GUI/RenderDebugger.h>

#include <Graphics/Pass/AutoExposurePass.h>
#include <Graphics/Pass/FrameBufferPass.h>
#include <Graphics/Pass/GroupPass.h>
#include <Graphics/Pass/MeshDrawerPass.h>
#include <Graphics/Pass/PostProcessPass.h>
#include <Graphics/Pass/SwapchainPass.h>
#include <Graphics/Render/IRenderTechnique.h>
#include <Graphics/Render/RenderContext.h>
#include <Graphics/Render/RenderQueue.h>
#include <Graphics/Render/FrameBufferController.h>
#include <Graphics/Types/Camera.h>
#include <Graphics/Types/Framebuffer.h>
#include <Graphics/Types/Shader.h>
#include <Graphics/Types/IRenderComponent.h>
#include <Graphics/Pipeline/Pipeline.h>
#include <Graphics/Overlay/Overlay.h>

#include <Utils/ECS/GameObject.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Codegen/RenderDebugger.generated.hpp>

namespace SR_CORE_GUI_NS {
    static const SR_MATH_NS::FColor RENDER_DEBUGGER_HEADER_COLOR = SR_MATH_NS::FColor(0.6f, 0.75f, 1.f, 1.f);
    static const SR_MATH_NS::FColor RENDER_DEBUGGER_DIM_COLOR = SR_MATH_NS::FColor(0.5f, 0.5f, 0.5f, 1.f);
    static const SR_MATH_NS::FColor RENDER_DEBUGGER_WARNING_COLOR = SR_MATH_NS::FColor(1.f, 0.75f, 0.2f, 1.f);

    static const char* GetPassKindTag(const SR_GRAPH_NS::BasePass& pass, SR_MATH_NS::FColor& color) {
        if (dynamic_cast<const SR_GRAPH_NS::FrameBufferPass*>(&pass)) {
            color = SR_MATH_NS::FColor(0.35f, 0.85f, 1.f, 1.f);
            return "FBO";
        }

        if (dynamic_cast<const SR_GRAPH_NS::SwapchainPass*>(&pass)) {
            color = SR_MATH_NS::FColor(0.4f, 1.f, 0.6f, 1.f);
            return "SWAP";
        }

        if (dynamic_cast<const SR_GRAPH_NS::MeshDrawerPass*>(&pass)) {
            color = SR_MATH_NS::FColor(0.9f, 0.9f, 0.9f, 1.f);
            return "MESH";
        }

        if (dynamic_cast<const SR_GRAPH_NS::PostProcessPass*>(&pass)) {
            color = SR_MATH_NS::FColor(1.f, 0.8f, 0.35f, 1.f);
            return "POST";
        }

        if (dynamic_cast<const SR_GRAPH_NS::GroupPass*>(&pass)) {
            color = SR_MATH_NS::FColor(0.65f, 0.65f, 0.65f, 1.f);
            return "GROUP";
        }

        color = SR_MATH_NS::FColor(0.75f, 0.6f, 1.f, 1.f);
        return "PASS";
    }

    static bool ContainsIgnoreCase(SR_UTILS_NS::StringView text, SR_UTILS_NS::StringView pattern) {
        if (pattern.empty()) {
            return true;
        }

        if (pattern.size() > text.size()) {
            return false;
        }

        for (SR_UTILS_NS::SizeType i = 0; i + pattern.size() <= text.size(); ++i) {
            bool isMatch = true;
            for (SR_UTILS_NS::SizeType j = 0; j < pattern.size(); ++j) {
                if (std::tolower(static_cast<unsigned char>(text[i + j])) != std::tolower(static_cast<unsigned char>(pattern[j]))) {
                    isMatch = false;
                    break;
                }
            }

            if (isMatch) {
                return true;
            }
        }

        return false;
    }

    RenderDebugger::RenderDebugger()
        : Super("Render Debugger")
    {
        SetDefaultSize(SR_MATH_NS::IVector2(1280, 800));
        m_exposureHistory.reserve(EXPOSURE_HISTORY_SIZE);
    }

    void RenderDebugger::Draw() {
        SR_TRACY_ZONE;

        m_linkIndex = 0;

        DrawTechniqueSelector();

        auto&& pTechnique = GetSelectedTechnique();
        if (!pTechnique) {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "No render techniques");
            return;
        }

        m_entries.clear();

        if (auto&& pRoot = pTechnique->GetRenderTechniqueData().pass) {
            if (auto&& pRootGroup = dynamic_cast<SR_GRAPH_NS::GroupPass*>(pRoot.Get())) {
                for (auto&& pChild : pRootGroup->GetPasses()) {
                    CollectPasses(pChild.Get(), 0);
                }
            }
            else {
                CollectPasses(pRoot.Get(), 0);
            }
        }

        m_pSelectedPass = FindSelectedPass();

        if (!SR_IMMEDIATE_GUI_NS::BeginTabBar("##RenderDebuggerTabs")) {
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Passes")) {
            DrawPassList();

            SR_IMMEDIATE_GUI_NS::SameLine();

            if (SR_IMMEDIATE_GUI_NS::BeginChild("##RenderDebuggerDetails", SR_MATH_NS::FVector2(), SR_IMMEDIATE_GUI_NS::ChildWindowFlags::Borders)) {
                if (m_pSelectedPass) {
                    DrawPassDetails(*m_pSelectedPass);
                }
                else {
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "Select a pass on the left");
                }
            }
            SR_IMMEDIATE_GUI_NS::EndChild();

            SR_IMMEDIATE_GUI_NS::EndTabItem();
        }

        if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Buffers")) {
            DrawBuffersTab();
            SR_IMMEDIATE_GUI_NS::EndTabItem();
        }

        SR_IMMEDIATE_GUI_NS::EndTabBar();
    }

    void RenderDebugger::DrawTechniqueSelector() {
        auto&& techniques = GetContext()->GetRenderTechniques();
        if (techniques.empty()) {
            return;
        }

        m_techniqueIndex = SR_CLAMP(m_techniqueIndex, 0, static_cast<int32_t>(techniques.size()) - 1);

        auto&& formatLabel = [](const SR_GRAPH_NS::IRenderTechnique& technique, std::array<char, 160>& label) {
            auto&& pCamera = technique.GetCamera();
            if (pCamera && pCamera->IsEditorCamera()) {
                std::snprintf(label.data(), label.size(), "%s  [%s camera]", technique.GetName().c_str(),
                    SR_UTILS_NS::EnumReflector::ToStringAtom(pCamera->GetCameraType()).c_str());
            }
            else if (pCamera) {
                std::snprintf(label.data(), label.size(), "%s  [%s camera, priority %d]", technique.GetName().c_str(),
                    SR_UTILS_NS::EnumReflector::ToStringAtom(pCamera->GetCameraType()).c_str(), pCamera->GetPriority());
            }
            else {
                std::snprintf(label.data(), label.size(), "%s  [no camera]", technique.GetName().c_str());
            }
        };

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        std::array<char, 160> label = { };
        formatLabel(*techniques[m_techniqueIndex], label);

        SR_IMMEDIATE_GUI_NS::PushItemWidth(460.f * dpiScale);
        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Technique", label.data())) {
            for (int32_t i = 0; i < static_cast<int32_t>(techniques.size()); ++i) {
                formatLabel(*techniques[i], label);

                SR_IMMEDIATE_GUI_NS::PushID(i);
                if (SR_IMMEDIATE_GUI_NS::Selectable(label.data(), i == m_techniqueIndex)) {
                    m_techniqueIndex = i;
                }
                SR_IMMEDIATE_GUI_NS::PopID();
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }
        SR_IMMEDIATE_GUI_NS::PopItemWidth();

        SR_IMMEDIATE_GUI_NS::SameLine();

        SR_IMMEDIATE_GUI_NS::PushItemWidth(200.f * dpiScale);
        SR_IMMEDIATE_GUI_NS::InputText("Filter", &m_filter);
        SR_IMMEDIATE_GUI_NS::PopItemWidth();
    }

    void RenderDebugger::CollectPasses(SR_GRAPH_NS::BasePass* pPass, uint32_t depth) {
        if (!pPass) {
            return;
        }

        m_entries.emplace_back(PassEntry { pPass, depth });

        if (auto&& pGroup = dynamic_cast<SR_GRAPH_NS::GroupPass*>(pPass)) {
            for (auto&& pChild : pGroup->GetPasses()) {
                CollectPasses(pChild.Get(), depth + 1);
            }
        }
    }

    void RenderDebugger::DrawPassList() {
        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();
        const auto flags = static_cast<SR_IMMEDIATE_GUI_NS::ChildWindowFlags>(SR_IMMEDIATE_GUI_NS::ChildWindowFlags::Borders | SR_IMMEDIATE_GUI_NS::ChildWindowFlags::ResizeX);

        if (SR_IMMEDIATE_GUI_NS::BeginChild("##RenderDebuggerPasses", SR_MATH_NS::FVector2(380.f * dpiScale, 0.f), flags)) {
            for (uint32_t i = 0; i < m_entries.size(); ++i) {
                if (IsPassMatchingFilter(*m_entries[i].pPass)) {
                    DrawPassRow(i, m_entries[i]);
                }
            }
        }
        SR_IMMEDIATE_GUI_NS::EndChild();
    }

    void RenderDebugger::DrawPassRow(uint32_t index, const PassEntry& entry) {
        auto&& pass = *entry.pPass;
        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        SR_MATH_NS::FColor kindColor;
        const char* pKindTag = GetPassKindTag(pass, kindColor);
        const bool isActive = pass.IsActive();

        SR_IMMEDIATE_GUI_NS::PushID(entry.pPass);

        const float_t startX = SR_IMMEDIATE_GUI_NS::GetCursorPos().x;
        if (SR_IMMEDIATE_GUI_NS::Selectable("##PassRow", entry.pPass == m_pSelectedPass)) {
            SelectPass(entry.pPass);
        }

        SR_IMMEDIATE_GUI_NS::SameLine(startX);
        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%3u", index + 1);

        SR_IMMEDIATE_GUI_NS::SameLine(startX + (34.f + 14.f * static_cast<float_t>(entry.depth)) * dpiScale);
        SR_IMMEDIATE_GUI_NS::TextColored(isActive ? kindColor : RENDER_DEBUGGER_DIM_COLOR, "%-5s", pKindTag);

        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::TextColored(isActive ? SR_MATH_NS::FColor::White() : RENDER_DEBUGGER_DIM_COLOR, "%s", pass.GetPassName().c_str());

        if (auto&& pFrameBufferPass = dynamic_cast<SR_GRAPH_NS::FrameBufferPass*>(&pass)) {
            if (auto&& pFramebuffer = pFrameBufferPass->GetFrameBuffer()) {
                SR_IMMEDIATE_GUI_NS::SameLine();
                SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%dx%d", pFramebuffer->GetSize().x, pFramebuffer->GetSize().y);
            }
        }

        SR_IMMEDIATE_GUI_NS::PopID();
    }

    void RenderDebugger::DrawPassDetails(SR_GRAPH_NS::BasePass& pass) {
        SR_MATH_NS::FColor kindColor;
        const char* pKindTag = GetPassKindTag(pass, kindColor);

        SR_IMMEDIATE_GUI_NS::TextColored(kindColor, "%s", pass.GetPassName().c_str());
        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s, %s", pKindTag, pass.GetMeta() ? pass.GetMeta()->GetFactoryName().c_str() : "?");

        DrawPassPath(pass);

        if (!pass.IsActive()) {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "Inactive");
        }

        if (auto&& pMeshDrawerPass = dynamic_cast<SR_GRAPH_NS::MeshDrawerPass*>(&pass)) {
            SR_IMMEDIATE_GUI_NS::Separator();
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "Mesh drawer");
            SR_IMMEDIATE_GUI_NS::Text("Frustum culling: %s, projection jitter: %s, depth prepass: %s",
                pMeshDrawerPass->IsFrustumCullingEnabled() ? "yes" : "no",
                pMeshDrawerPass->IsProjectionJitter() ? "yes" : "no",
                pMeshDrawerPass->IsDepthPrepass() ? "yes" : "no");

            SR_IMMEDIATE_GUI_NS::Text("Layers:");
            for (auto&& layer : pMeshDrawerPass->GetAllowedLayers()) {
                SR_IMMEDIATE_GUI_NS::SameLine();
                SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s", layer.c_str());
            }

            if (!pMeshDrawerPass->GetShaderDefines().empty()) {
                SR_IMMEDIATE_GUI_NS::Text("Defines:");
                for (auto&& define : pMeshDrawerPass->GetShaderDefines()) {
                    SR_IMMEDIATE_GUI_NS::SameLine();
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s", define.c_str());
                }
            }

            if (SR_IMMEDIATE_GUI_NS::CollapsingHeader("Render queues")) {
                for (auto&& pRenderQueue : pMeshDrawerPass->GetRenderQueues()) {
                    if (pRenderQueue) {
                        DrawRenderQueue(*pRenderQueue);
                    }
                }
            }
        }

        if (auto&& pAutoExposurePass = dynamic_cast<SR_GRAPH_NS::AutoExposurePass*>(&pass)) {
            auto&& exposure = pAutoExposurePass->GetExposure();

            SR_IMMEDIATE_GUI_NS::Separator();
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "Exposure");
            SR_IMMEDIATE_GUI_NS::Text("Previous: %.4f, current: %.4f", exposure.first, exposure.second);

            m_exposureHistory.push_back(exposure.first);
            if (m_exposureHistory.size() > EXPOSURE_HISTORY_SIZE) {
                m_exposureHistory.erase(m_exposureHistory.begin());
            }

            if (SR_IMMEDIATE_GUI_NS::BeginPlot("##ExposureHistory")) {
                SR_IMMEDIATE_GUI_NS::PlotLine("Exposure", m_exposureHistory.data(), static_cast<int>(m_exposureHistory.size()), SR_IMMEDIATE_GUI_NS::ImmediateDataType::Float);
                SR_IMMEDIATE_GUI_NS::EndPlot();
            }
        }

        DrawPassInputs(pass);

        if (auto&& pFrameBufferPass = FindOutputFrameBufferPass(pass)) {
            SR_IMMEDIATE_GUI_NS::Separator();
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "Output");

            if (pFrameBufferPass != &pass) {
                SR_IMMEDIATE_GUI_NS::Text("Draws into");
                SR_IMMEDIATE_GUI_NS::SameLine();
                DrawPassLink(*pFrameBufferPass);
            }

            DrawFrameBufferInfo(*pFrameBufferPass);
            DrawFrameBufferReaders(pFrameBufferPass->GetPassName());
            DrawFrameBufferPreview(*pFrameBufferPass);
        }
        else {
            for (SR_GRAPH_NS::BasePass* pParent = &pass; pParent; pParent = pParent->GetParent()) {
                if (dynamic_cast<SR_GRAPH_NS::SwapchainPass*>(pParent)) {
                    SR_IMMEDIATE_GUI_NS::Separator();
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "Output: swapchain");
                    break;
                }
            }
        }
    }

    void RenderDebugger::DrawPassPath(SR_GRAPH_NS::BasePass& pass) {
        std::array<SR_GRAPH_NS::BasePass*, 16> parents = { };
        uint32_t count = 0;

        /// Корневая группа техники безымянна и в пути не показывается
        for (SR_GRAPH_NS::BasePass* pParent = pass.GetParent(); pParent && pParent->GetParent() && count < parents.size(); pParent = pParent->GetParent()) {
            parents[count] = pParent;
            ++count;
        }

        if (count == 0) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "In:");
        for (uint32_t i = count; i > 0; --i) {
            SR_IMMEDIATE_GUI_NS::SameLine();
            DrawPassLink(*parents[i - 1]);
        }
    }

    void RenderDebugger::DrawPassInputs(SR_GRAPH_NS::BasePass& pass) {
        auto&& pSamplers = GetPassSamplers(pass);
        auto&& pPostProcessPass = dynamic_cast<SR_GRAPH_NS::PostProcessPass*>(&pass);

        const bool hasSamplers = pSamplers && pSamplers->HasSamplers();
        const bool hasSSBO = pPostProcessPass && !pPostProcessPass->GetSSBOUsagePasses().empty();
        if (!hasSamplers && !hasSSBO) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "Inputs");

        if (!SR_IMMEDIATE_GUI_NS::BeginTable("##RenderDebuggerInputs", 2)) {
            return;
        }

        if (hasSamplers) {
            for (auto&& sampler : pSamplers->GetSamplers()) {
                SR_IMMEDIATE_GUI_NS::PushID(&sampler);
                SR_IMMEDIATE_GUI_NS::TableNextRow();

                SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(0);
                SR_IMMEDIATE_GUI_NS::Text("%s", sampler.id.c_str());

                SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(1);
                if (sampler.IsFrameBufferUsage()) {
                    DrawFrameBufferLink(sampler.fboName);
                    SR_IMMEDIATE_GUI_NS::SameLine();
                    if (sampler.IsFrameBufferDepthUsage()) {
                        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "depth%s", sampler.global ? ", global" : "");
                    }
                    else {
                        SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "layer %llu%s", static_cast<unsigned long long>(sampler.index), sampler.global ? ", global" : "");
                    }
                }
                else {
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s", sampler.texturePath.c_str());
                }

                SR_IMMEDIATE_GUI_NS::PopID();
            }
        }

        if (hasSSBO) {
            for (auto&& passName : pPostProcessPass->GetSSBOUsagePasses()) {
                SR_IMMEDIATE_GUI_NS::TableNextRow();

                SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(0);
                SR_IMMEDIATE_GUI_NS::Text("SSBO");

                SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(1);
                auto&& pTechnique = GetSelectedTechnique();
                if (auto&& pSourcePass = pTechnique ? pTechnique->FindPass(passName) : nullptr) {
                    DrawPassLink(*pSourcePass);
                }
                else {
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "%s (not found)", passName.c_str());
                }
            }
        }

        SR_IMMEDIATE_GUI_NS::EndTable();
    }

    void RenderDebugger::DrawFrameBufferInfo(SR_GRAPH_NS::FrameBufferPass& frameBufferPass) {
        auto&& pFramebuffer = frameBufferPass.GetFrameBuffer();
        if (!pFramebuffer) {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "Framebuffer is not created");
            return;
        }

        SR_IMMEDIATE_GUI_NS::Text("Size: %dx%d, samples: %u, depth: %s", pFramebuffer->GetSize().x, pFramebuffer->GetSize().y,
            static_cast<uint32_t>(pFramebuffer->GetSamplesCount()), pFramebuffer->IsDepthEnabled() ? "yes" : "no");

        if (pFramebuffer->GetArrayLayersCount() > 1) {
            SR_IMMEDIATE_GUI_NS::Text("Array layers: %u", pFramebuffer->GetArrayLayersCount());
        }

        const SR_GRAPH_NS::FrameBufferController* pController = nullptr;
        if (auto&& pTechnique = GetSelectedTechnique()) {
            for (auto&& pTechniqueController : pTechnique->GetFrameBufferControllers()) {
                if (pTechniqueController && pTechniqueController->GetName() == frameBufferPass.GetPassName()) {
                    pController = pTechniqueController.Get();
                    break;
                }
            }
        }

        for (uint32_t i = 0; i < pFramebuffer->GetColorLayersCount(); ++i) {
            const char* pFormat = "?";
            if (pController && i < pController->GetColorFormats().size()) {
                pFormat = SR_UTILS_NS::EnumReflector::ToStringAtom(pController->GetColorFormats()[i]).c_str();
            }
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "  layer %u: %s", i, pFormat);
        }
    }

    void RenderDebugger::DrawFrameBufferPreview(SR_GRAPH_NS::FrameBufferPass& frameBufferPass) {
        auto&& pFramebuffer = frameBufferPass.GetFrameBuffer();
        if (!pFramebuffer) {
            return;
        }

        if (pFramebuffer->GetArrayLayersCount() > 1) {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "Preview of array framebuffers is not supported");
            return;
        }

        const auto colorLayers = static_cast<int32_t>(pFramebuffer->GetColorLayersCount());
        const bool hasDepth = pFramebuffer->GetDepthAspect() == SR_GRAPH_NS::ImageAspect::Depth;
        if (colorLayers == 0 && !hasDepth) {
            return;
        }

        if (m_previewLayer >= colorLayers || (m_previewLayer < 0 && !hasDepth)) {
            m_previewLayer = colorLayers > 0 ? 0 : -1;
        }

        /// Элементы Combo через '\0', список завершается вторым '\0'
        std::array<char, 256> layerItems = { };
        SR_UTILS_NS::SizeType offset = 0;
        for (int32_t i = 0; i < colorLayers && offset + 16 < layerItems.size(); ++i) {
            offset += static_cast<SR_UTILS_NS::SizeType>(std::snprintf(layerItems.data() + offset, layerItems.size() - offset, "Color %d", i)) + 1;
        }
        if (hasDepth && offset + 16 < layerItems.size()) {
            offset += static_cast<SR_UTILS_NS::SizeType>(std::snprintf(layerItems.data() + offset, layerItems.size() - offset, "Depth")) + 1;
        }

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        int32_t layerIndex = m_previewLayer >= 0 ? m_previewLayer : colorLayers;
        SR_IMMEDIATE_GUI_NS::PushItemWidth(110.f * dpiScale);
        if (SR_IMMEDIATE_GUI_NS::Combo("Layer", &layerIndex, layerItems.data())) {
            m_previewLayer = layerIndex < colorLayers ? layerIndex : -1;
        }
        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::Combo("Channel", &m_previewChannel, "RGB\0R\0G\0B\0\0");
        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::SliderFloat("Zoom", &m_previewZoom, 1.f, 16.f, "%.1fx");
        SR_IMMEDIATE_GUI_NS::PopItemWidth();
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::SmallButton("Reset")) {
            m_previewZoom = 1.f;
            m_previewCenter = SR_MATH_NS::FVector2(0.5f);
        }

        const uint8_t frame = pFramebuffer->GetPipeline()->GetCurrentImageIndex();
        const int32_t textureId = m_previewLayer >= 0 ? pFramebuffer->GetColorTexture(static_cast<uint32_t>(m_previewLayer), frame) : pFramebuffer->GetDepthTexture(0, frame);
        if (textureId == SR_ID_INVALID) {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "Texture is not created");
            return;
        }

        void* pDescriptor = GetContext()->GetPipeline()->GetOverlay(SR_GRAPH_NS::OverlayType::ImGui)->GetTextureDescriptorSet(static_cast<uint32_t>(textureId));
        if (!pDescriptor) {
            return;
        }

        const SR_MATH_NS::IVector2 frameBufferSize = pFramebuffer->GetSize();
        if (frameBufferSize.x <= 0 || frameBufferSize.y <= 0) {
            return;
        }

        /// Под картинкой остаётся строка координат пикселя, иначе при наведении появляется прокрутка
        const SR_MATH_NS::FVector2 available = SR_IMMEDIATE_GUI_NS::GetContentRegionAvail();
        const float_t aspect = static_cast<float_t>(frameBufferSize.y) / static_cast<float_t>(frameBufferSize.x);
        const float_t maxWidth = SR_MAX(available.x, 64.f * dpiScale);
        const float_t maxHeight = SR_MAX(available.y - SR_IMMEDIATE_GUI_NS::GetFrameHeightWithSpacing(), 64.f * dpiScale);
        const float_t width = SR_MIN(maxWidth, maxHeight / aspect);
        const SR_MATH_NS::FVector2 size(width, width * aspect);

        m_previewZoom = SR_CLAMP(m_previewZoom, 1.f, 16.f);
        const float_t halfExtent = 0.5f / m_previewZoom;
        m_previewCenter.x = SR_CLAMP(m_previewCenter.x, halfExtent, 1.f - halfExtent);
        m_previewCenter.y = SR_CLAMP(m_previewCenter.y, halfExtent, 1.f - halfExtent);

        const SR_MATH_NS::FVector2 uv0(m_previewCenter.x - halfExtent, m_previewCenter.y - halfExtent);
        const SR_MATH_NS::FVector2 uv1(m_previewCenter.x + halfExtent, m_previewCenter.y + halfExtent);

        SR_MATH_NS::FColor tint = SR_MATH_NS::FColor(1.f, 1.f, 1.f, 1.f);
        switch (m_previewChannel) {
            case 1:
                tint = SR_MATH_NS::FColor(1.f, 0.f, 0.f, 1.f);
                break;
            case 2:
                tint = SR_MATH_NS::FColor(0.f, 1.f, 0.f, 1.f);
                break;
            case 3:
                tint = SR_MATH_NS::FColor(0.f, 0.f, 1.f, 1.f);
                break;
            default:
                break;
        }

        SR_IMMEDIATE_GUI_NS::DrawImage(pDescriptor, size, uv0, uv1, tint, SR_MATH_NS::FColor(0.f, 0.f, 0.f, 0.f), false);

        if (SR_IMMEDIATE_GUI_NS::IsItemHovered()) {
            const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();
            const SR_MATH_NS::FVector2 imageMin = SR_IMMEDIATE_GUI_NS::GetItemRectMin();
            const SR_MATH_NS::FVector2 uv(
                uv0.x + (uv1.x - uv0.x) * (mouse.x - imageMin.x) / size.x,
                uv0.y + (uv1.y - uv0.y) * (mouse.y - imageMin.y) / size.y
            );

            if (SR_IMMEDIATE_GUI_NS::IsItemClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
                m_previewCenter = uv;
            }

            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "Pixel %d, %d  (click to zoom here)",
                static_cast<int32_t>(uv.x * static_cast<float_t>(frameBufferSize.x)),
                static_cast<int32_t>(uv.y * static_cast<float_t>(frameBufferSize.y)));
        }
    }

    void RenderDebugger::DrawFrameBufferReaders(SR_UTILS_NS::StringAtom frameBufferName) {
        SR_IMMEDIATE_GUI_NS::Text("Read by:");

        bool hasReaders = false;
        for (auto&& entry : m_entries) {
            if (IsPassReadingFrameBuffer(*entry.pPass, frameBufferName)) {
                SR_IMMEDIATE_GUI_NS::SameLine();
                DrawPassLink(*entry.pPass);
                hasReaders = true;
            }
        }

        if (!hasReaders) {
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "no pass of this technique");
        }
    }

    void RenderDebugger::DrawRenderQueue(const SR_GRAPH_NS::RenderQueue& renderQueue) {
        for (auto&& [layer, queue] : renderQueue.GetQueues()) {
            SR_IMMEDIATE_GUI_NS::Text("Layer %s: %llu objects", layer.c_str(), static_cast<unsigned long long>(queue.size()));

            const SR_GTYPES_NS::Shader* pShader = nullptr;
            bool isFirst = true;

            for (auto&& meshInfo : queue) {
                if (isFirst || pShader != meshInfo.pShader) {
                    pShader = meshInfo.pShader;
                    SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "    %s", pShader ? pShader->GetResourceId().c_str() : "[no shader]");
                }
                isFirst = false;

                const char* pObjectName = "[unknown geometry]";
                if (meshInfo.pObject && meshInfo.pObject->GetGameObject()) {
                    pObjectName = meshInfo.pObject->GetGameObject()->GetName().c_str();
                }

                auto&& hasState = [&meshInfo](auto flag) {
                    return SR_UTILS_NS::Math::IsMaskIncludedSubMask(meshInfo.state, flag);
                };

                SR_MATH_NS::FColor color = SR_MATH_NS::FColor::White();
                const char* pState = "";
                if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_VBO_ERROR)) {
                    color = SR_MATH_NS::FColor(1.f, 0.35f, 0.35f, 1.f);
                    pState = "VBO error";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_SHADER_ERROR)) {
                    color = SR_MATH_NS::FColor(1.f, 0.35f, 0.35f, 1.f);
                    pState = "shader error";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_MISSING_SHADER)) {
                    color = SR_MATH_NS::FColor(1.f, 0.35f, 0.35f, 1.f);
                    pState = "missing shader";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_WAIT_REGISTER)) {
                    color = RENDER_DEBUGGER_WARNING_COLOR;
                    pState = "wait register";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_NOT_RENDERED)) {
                    color = RENDER_DEBUGGER_WARNING_COLOR;
                    pState = "not rendered";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_INVISIBLE)) {
                    color = RENDER_DEBUGGER_DIM_COLOR;
                    pState = "invisible";
                }
                else if (meshInfo.state == SR_GRAPH_NS::RenderQueue::QUEUE_STATE_OK) {
                    pState = "ok";
                }
                else if (hasState(SR_GRAPH_NS::RenderQueue::QUEUE_STATE_ERROR)) {
                    color = SR_MATH_NS::FColor(1.f, 0.4f, 1.f, 1.f);
                    pState = "inactive";
                }

                SR_IMMEDIATE_GUI_NS::TextColored(color, "        %s  (priority %lld, VBO %d)  %s", pObjectName, static_cast<long long>(meshInfo.priority),
                    meshInfo.vbo == SR_GRAPH_NS::RenderQueue::NoVBO ? -1 : static_cast<int32_t>(meshInfo.vbo), pState);
            }
        }
    }

    void RenderDebugger::DrawBuffersTab() {
        auto&& pTechnique = GetSelectedTechnique();
        if (!pTechnique) {
            return;
        }

        if (!SR_IMMEDIATE_GUI_NS::BeginTable("##RenderDebuggerBuffers", 5)) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::TableNextRow();
        static constexpr std::array<const char*, 5> pHeaders = { "Buffer", "Size", "Layers", "Written by", "Read by" };
        for (int32_t i = 0; i < static_cast<int32_t>(pHeaders.size()); ++i) {
            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(i);
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_HEADER_COLOR, "%s", pHeaders[i]);
        }

        for (auto&& pController : pTechnique->GetFrameBufferControllers()) {
            if (!pController) {
                continue;
            }

            const SR_UTILS_NS::StringAtom name = pController->GetName();
            auto&& pWriterPass = FindFrameBufferPass(name);

            SR_IMMEDIATE_GUI_NS::PushID(pController.Get());
            SR_IMMEDIATE_GUI_NS::TableNextRow();

            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(0);
            SR_IMMEDIATE_GUI_NS::Text("%s", name.c_str());

            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(1);
            if (auto&& pFramebuffer = pController->GetFramebuffer()) {
                SR_IMMEDIATE_GUI_NS::Text("%dx%d", pFramebuffer->GetSize().x, pFramebuffer->GetSize().y);
            }
            else {
                SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "not created");
            }

            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(2);
            for (auto&& format : pController->GetColorFormats()) {
                SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s", SR_UTILS_NS::EnumReflector::ToStringAtom(format).c_str());
            }

            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(3);
            if (pWriterPass) {
                DrawPassLink(*pWriterPass);
            }
            else {
                SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_WARNING_COLOR, "no pass");
            }

            SR_IMMEDIATE_GUI_NS::TableSetColumnIndex(4);
            for (auto&& entry : m_entries) {
                if (IsPassReadingFrameBuffer(*entry.pPass, name)) {
                    DrawPassLink(*entry.pPass);
                }
            }

            SR_IMMEDIATE_GUI_NS::PopID();
        }

        SR_IMMEDIATE_GUI_NS::EndTable();
    }

    void RenderDebugger::DrawPassLink(SR_GRAPH_NS::BasePass& pass) {
        /// Ссылка на один проход встречается в окне несколько раз: ID только по указателю конфликтует
        SR_IMMEDIATE_GUI_NS::PushID(static_cast<int>(m_linkIndex));
        ++m_linkIndex;
        if (SR_IMMEDIATE_GUI_NS::SmallButton(pass.GetPassName().c_str())) {
            SelectPass(&pass);
        }
        SR_IMMEDIATE_GUI_NS::PopID();
    }

    void RenderDebugger::DrawFrameBufferLink(SR_UTILS_NS::StringAtom frameBufferName) {
        if (auto&& pFrameBufferPass = FindFrameBufferPass(frameBufferName)) {
            DrawPassLink(*pFrameBufferPass);
        }
        else {
            SR_IMMEDIATE_GUI_NS::TextColored(RENDER_DEBUGGER_DIM_COLOR, "%s", frameBufferName.c_str());
        }
    }

    void RenderDebugger::SelectPass(SR_GRAPH_NS::BasePass* pPass) {
        m_pSelectedPass = pPass;
        m_selectedPassName = pPass ? pPass->GetPassName() : SR_UTILS_NS::StringAtom();
    }

    SR_GRAPH_NS::IRenderTechnique* RenderDebugger::GetSelectedTechnique() const {
        auto&& techniques = GetContext()->GetRenderTechniques();
        if (techniques.empty()) {
            return nullptr;
        }

        const int32_t index = SR_CLAMP(m_techniqueIndex, 0, static_cast<int32_t>(techniques.size()) - 1);
        return const_cast<SR_GRAPH_NS::IRenderTechnique*>(techniques[index].Get());
    }

    SR_GRAPH_NS::BasePass* RenderDebugger::FindSelectedPass() const {
        if (!m_pSelectedPass && m_selectedPassName.Empty()) {
            return nullptr;
        }

        for (auto&& entry : m_entries) {
            if (entry.pPass == m_pSelectedPass) {
                return entry.pPass;
            }
        }

        /// Техника пересобрана (смена настроек графики): тот же проход ищется по имени
        for (auto&& entry : m_entries) {
            if (entry.pPass->GetPassName() == m_selectedPassName) {
                return entry.pPass;
            }
        }

        return nullptr;
    }

    SR_GRAPH_NS::FrameBufferPass* RenderDebugger::FindFrameBufferPass(SR_UTILS_NS::StringAtom name) const {
        for (auto&& entry : m_entries) {
            if (auto&& pFrameBufferPass = dynamic_cast<SR_GRAPH_NS::FrameBufferPass*>(entry.pPass); pFrameBufferPass && pFrameBufferPass->GetPassName() == name) {
                return pFrameBufferPass;
            }
        }

        return nullptr;
    }

    bool RenderDebugger::IsPassReadingFrameBuffer(SR_GRAPH_NS::BasePass& pass, SR_UTILS_NS::StringAtom frameBufferName) const {
        auto&& pSamplers = GetPassSamplers(pass);
        if (!pSamplers) {
            return false;
        }

        for (auto&& sampler : pSamplers->GetSamplers()) {
            if (sampler.IsFrameBufferUsage() && sampler.fboName == frameBufferName) {
                return true;
            }
        }

        return false;
    }

    bool RenderDebugger::IsPassMatchingFilter(const SR_GRAPH_NS::BasePass& pass) const {
        return ContainsIgnoreCase(pass.GetPassName().ToStringView(), m_filter);
    }

    SR_GRAPH_NS::SamplersPassData* RenderDebugger::GetPassSamplers(SR_GRAPH_NS::BasePass& pass) {
        if (auto&& pPostProcessPass = dynamic_cast<SR_GRAPH_NS::PostProcessPass*>(&pass)) {
            return &pPostProcessPass->GetSamplersData();
        }

        if (auto&& pMeshDrawerPass = dynamic_cast<SR_GRAPH_NS::MeshDrawerPass*>(&pass)) {
            return &pMeshDrawerPass->GetSamplersData();
        }

        if (auto&& pAutoExposurePass = dynamic_cast<SR_GRAPH_NS::AutoExposurePass*>(&pass)) {
            return &pAutoExposurePass->GetSamplersData();
        }

        return nullptr;
    }

    SR_GRAPH_NS::FrameBufferPass* RenderDebugger::FindOutputFrameBufferPass(SR_GRAPH_NS::BasePass& pass) {
        for (SR_GRAPH_NS::BasePass* pPass = &pass; pPass; pPass = pPass->GetParent()) {
            if (auto&& pFrameBufferPass = dynamic_cast<SR_GRAPH_NS::FrameBufferPass*>(pPass)) {
                return pFrameBufferPass;
            }
        }

        return nullptr;
    }
}
