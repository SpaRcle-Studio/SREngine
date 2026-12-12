//
// Created by Monika on 13.04.2024.
//

#include <Engine/States/DrawState.h>
#include <Engine/Engine.h>
#include <Engine/World/EngineScene.h>

#include <Graphics/Window/Window.h>
#include <Graphics/Pipeline/Pipeline.h>
#include <Graphics/Window/BasicWindowImpl.h>

#include <Utils/Common/StoreUtils.h>
#include <Utils/Types/Thread.h>

#include <Codegen/DrawState.generated.hpp>

namespace SR_CORE_NS {
    SR_UTILS_NS::ThreadWorkerResult DrawState::ExecuteImpl() {
        SR_TRACY_ZONE;

        if (!m_isFirstFrame.has_value()) {
            m_isFirstFrame = true;
            SR_UTILS_NS::StoreUtils::Temp::SetBool("IsFirstFrame", true);
        }

        Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");
        auto&& pRenderContext = pEngine->GetRenderContext();

        auto&& pWindow = pEngine->GetMainWindow();
        if (!pWindow || !pWindow->IsVisible()) {
            return SR_UTILS_NS::ThreadWorkerResult::Break;
        }
        if (const auto implementation = pWindow->GetBaseWindow(); implementation && !implementation->IsSurfaceAvailable()) {
            SR_HTYPES_NS::Thread::Sleep(16);
            return SR_UTILS_NS::ThreadWorkerResult::Success;
        }
        pEngine->ApplyPendingGraphicsSettings();

        if (pRenderContext) {
            pRenderContext->PrepareFrame();
            const auto pipeline = pRenderContext->GetPipeline();
            if (pipeline && !pipeline->IsFrameReady()) {
                return SR_UTILS_NS::ThreadWorkerResult::Success;
            }
        }

        const bool isCollapsed = pWindow->IsWindowCollapsed();

        if (auto&& pRenderScene = pEngine->GetRenderScene(); pRenderScene && !isCollapsed) {
            if (auto&& pWin = pWindow->GetImplementation<SR_GRAPH_NS::BasicWindowImpl>()) {
                const bool isOverlay = pRenderScene->IsOverlayEnabled();
                const bool isMaximized = pWin->IsMaximized();
                const bool isHeaderEnabled = pWin->IsHeaderEnabled();

                /// В полноэкранном режиме заголовок снят намеренно; оконный стиль восстановится при выходе из него.
                if (isHeaderEnabled != !isOverlay && !pWin->IsFullScreen()) {
                    pWin->SetHeaderEnabled(!isOverlay);
                    if (isMaximized) {
                        pWin->Maximize();
                    }
                }
            }

            pRenderScene->Render();
        }
        else if (auto&& pPipeline = pRenderContext->GetPipeline()) {
            pPipeline->OnFrameBuildBegin();
            pPipeline->BindCmdBuffer(SR_ID_INVALID);
            if (pPipeline->BeginCmdBuffer()) {
                SR_GRAPH_NS::RenderScene::RenderBlackScreen(pPipeline.Get(), false);
                pPipeline->EndCmdBuffer();
            }
            pPipeline->OnFrameBuildEnd();
        }

        if (m_isFirstFrame.value()) {
            m_isFirstFrame = false;
            SR_UTILS_NS::StoreUtils::Temp::SetBool("IsFirstFrame", false);
        }

        return SR_UTILS_NS::ThreadWorkerResult::Success;
    }
}
