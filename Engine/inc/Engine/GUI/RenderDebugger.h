//
// Created by Monika on 22.12.2026.
//

#ifndef SR_ENGINE_CORE_GUI_RENDER_DEBUGGER_H
#define SR_ENGINE_CORE_GUI_RENDER_DEBUGGER_H

#include <Engine/stdInclude.h>

#include <Graphics/GUI/Widget.h>

#include <Utils/Types/FastMemoryArray.h>

namespace SR_GRAPH_NS {
    class BasePass;
    class IRenderTechnique;
    class FrameBufferPass;
    class RenderQueue;
    class SamplersPassData;
}

namespace SR_CORE_GUI_NS {
    /// Проходы техники рендера в порядке выполнения: входы прохода, его кадровый буфер с превью слоёв
    /// и проходы, которые этот буфер читают
    class RenderDebugger : public SR_GRAPH_GUI_NS::Widget {
        SR_CLASS()
        using Super = SR_GRAPH_GUI_NS::Widget;

        struct PassEntry {
            SR_GRAPH_NS::BasePass* pPass = nullptr;
            uint32_t depth = 0;
        };

    public:
        RenderDebugger();

    protected:
        void Draw() override;

    private:
        void DrawTechniqueSelector();
        void CollectPasses(SR_GRAPH_NS::BasePass* pPass, uint32_t depth);
        void DrawPassList();
        void DrawPassRow(uint32_t index, const PassEntry& entry);
        void DrawPassDetails(SR_GRAPH_NS::BasePass& pass);
        void DrawPassPath(SR_GRAPH_NS::BasePass& pass);
        void DrawPassInputs(SR_GRAPH_NS::BasePass& pass);
        void DrawFrameBufferInfo(SR_GRAPH_NS::FrameBufferPass& frameBufferPass);
        void DrawFrameBufferPreview(SR_GRAPH_NS::FrameBufferPass& frameBufferPass);
        void DrawFrameBufferReaders(SR_UTILS_NS::StringAtom frameBufferName);
        void DrawRenderQueue(const SR_GRAPH_NS::RenderQueue& renderQueue);
        void DrawBuffersTab();
        void DrawPassLink(SR_GRAPH_NS::BasePass& pass);
        void DrawFrameBufferLink(SR_UTILS_NS::StringAtom frameBufferName);

        void SelectPass(SR_GRAPH_NS::BasePass* pPass);

        SR_NODISCARD SR_GRAPH_NS::IRenderTechnique* GetSelectedTechnique() const;
        SR_NODISCARD SR_GRAPH_NS::BasePass* FindSelectedPass() const;
        SR_NODISCARD SR_GRAPH_NS::FrameBufferPass* FindFrameBufferPass(SR_UTILS_NS::StringAtom name) const;
        SR_NODISCARD bool IsPassReadingFrameBuffer(SR_GRAPH_NS::BasePass& pass, SR_UTILS_NS::StringAtom frameBufferName) const;
        SR_NODISCARD bool IsPassMatchingFilter(const SR_GRAPH_NS::BasePass& pass) const;

        SR_NODISCARD static SR_GRAPH_NS::SamplersPassData* GetPassSamplers(SR_GRAPH_NS::BasePass& pass);
        SR_NODISCARD static SR_GRAPH_NS::FrameBufferPass* FindOutputFrameBufferPass(SR_GRAPH_NS::BasePass& pass);

    private:
        static constexpr uint32_t EXPOSURE_HISTORY_SIZE = 600;

        SR_UTILS_NS::Vector<PassEntry> m_entries;
        SR_HTYPES_NS::FastMemoryArray<float_t> m_exposureHistory;
        SR_UTILS_NS::String m_filter;

        int32_t m_techniqueIndex = 0;
        uint32_t m_linkIndex = 0;
        SR_GRAPH_NS::BasePass* m_pSelectedPass = nullptr;
        SR_UTILS_NS::StringAtom m_selectedPassName;

        /// -1 - слой глубины
        int32_t m_previewLayer = 0;
        /// 0 - RGB, 1..3 - один канал
        int32_t m_previewChannel = 0;
        float_t m_previewZoom = 1.f;
        SR_MATH_NS::FVector2 m_previewCenter = SR_MATH_NS::FVector2(0.5f);
    };
}

#endif //SR_ENGINE_CORE_GUI_RENDER_DEBUGGER_H
