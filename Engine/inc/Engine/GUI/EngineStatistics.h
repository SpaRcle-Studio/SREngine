//
// Created by Monika on 26.03.2022.
//

#ifndef SR_ENGINE_ENGINESTATISTICS_H
#define SR_ENGINE_ENGINESTATISTICS_H

#include <Engine/stdInclude.h>

#include <Graphics/GUI/Widget.h>

namespace EvoVulkan {
    struct SubmitInfo;
}

namespace SR_CORE_NS::GUI {
    class EngineStatistics : public SR_GRAPH_GUI_NS::Widget {
        SR_CLASS()
    public:
        EngineStatistics();
        ~EngineStatistics() override = default;

    protected:
        void Draw() override;

    private:
        void CommonPage();
        void ResourcesPage();
        void ThreadsPage();
        void WidgetsPage();
        void VideoMemoryPage();
        void SubmitQueuePage();
        void RenderStrategyPage();
        void StringAtoms();

        void DrawSubmitInfo(const EvoVulkan::SubmitInfo& submitInfo);

    private:
        SR_HTYPES_NS::FastMemoryArray<float_t> m_framerateHistory;
        static constexpr uint32_t m_framerateHistorySize = 1001;

        SR_UTILS_NS::String m_stringCache;
        bool m_showShaderMacros = false;
        bool m_showShaderPrograms = false;
        bool m_showUnusedShaders = false;

    };
}

#endif //SR_ENGINE_ENGINESTATISTICS_H
