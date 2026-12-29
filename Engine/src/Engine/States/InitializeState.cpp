//
// Created by Monika on 13.04.2024.
//

#include <Engine/States/InitializeState.h>
#include <Engine/Engine.h>
#include <Engine/GUI/EditorGUI.h>

#include <Graphics/Render/RenderContext.h>
#include <Graphics/Window/Window.h>
#include <Graphics/Window/BasicWindowImpl.h>
#include <Graphics/Pipeline/Pipeline.h>

#include <Scripting/Base/ScriptSystem.h>

#include <Utils/Common/CLIManager.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/Platform/Platform.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/Resources/ResourceManager.h>

#include <Codegen/InitializeState.generated.hpp>

namespace SR_CORE_NS {
    SR_UTILS_NS::ThreadWorkerResult InitializeState::ExecuteImpl() {
        if (m_isInitialized) {
            return SR_UTILS_NS::ThreadWorkerResult::Success;
        }

        Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");
        auto&& pRenderContext = pEngine->GetRenderContext();
        if (pRenderContext->GetPipeline() && pRenderContext->GetPipeline()->IsAsyncEarlyInit()) {
            SR_LOG("InitializeState::Execute() : waiting for async early initialization of the render pipeline...");
            SR_PLATFORM_NS::Sleep(100);
            return SR_UTILS_NS::ThreadWorkerResult::Repeat;
        }

        auto&& pWindow = pEngine->GetMainWindow();
        auto&& pWindowImpl = pWindow ? pWindow->GetImplementation<SR_GRAPH_NS::BasicWindowImpl>() : nullptr;

        if (pWindow && pWindowImpl && !m_windowInititalized) {
            if (!pWindow->Open()) {
                SR_ERROR("Engine::InitializeRender() : failed to open the main window!");
                GetThreadsWorker()->StopAsync();
                return SR_UTILS_NS::ThreadWorkerResult::Break;
            }

            const auto resolution = SR_MATH_NS::UVector2(
                SR_UTILS_NS::StoreUtils::User::GetInt("MainWindowWidth", 0),
                SR_UTILS_NS::StoreUtils::User::GetInt("MainWindowHeight", 0)
            );

            const auto position = SR_MATH_NS::IVector2(
                SR_UTILS_NS::StoreUtils::User::GetInt("MainWindowPosX", SR_INT32_MAX),
                SR_UTILS_NS::StoreUtils::User::GetInt("MainWindowPosY", SR_INT32_MAX)
            );

            const auto windowRect = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::WindowRect);

            if (windowRect.has_value()) {
                int32_t x = 0;
                int32_t y = 0;
                int32_t width = 0;
                int32_t height = 0;

                if (std::sscanf(windowRect.value().c_str(), "%d,%d,%d,%d", &x, &y, &width, &height) == 4 && width > 0 && height > 0) {
                    pWindowImpl->Move(x, y);
                    pWindowImpl->Resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                }
                else {
                    SR_ERROR("InitializeState::Execute() : invalid --window-rect \"{}\", expected x,y,width,height", windowRect.value());
                }
            }
            else if (!resolution.HasZero() && position.x != SR_INT32_MAX && position.y != SR_INT32_MAX) {
                const bool isMaximized = SR_UTILS_NS::StoreUtils::User::GetBool("MainWindowIsMaximized", false);

                pWindowImpl->Move(position.x, position.y);
                pWindowImpl->Resize(resolution.x, resolution.y);

                if (isMaximized) {
                    pWindowImpl->Maximize();
                }
            }
            else {
                /// Первый запуск: сохранённой геометрии нет, открываем окно на весь экран.
                pWindowImpl->Centralize();
                pWindowImpl->Maximize();
            }

            pRenderContext->SwitchWindow(pWindow);

            m_windowInititalized = true;
        }

        if (!SR_THIS_THREAD) {
            SR_ERROR("Engine::InitializeRender() : this thread is nullptr!");
            GetThreadsWorker()->StopAsync();
            return SR_UTILS_NS::ThreadWorkerResult::Break;
        }

        if (!pRenderContext) {
            SR_ERROR("Engine::InitializeRender() : failed to get render context!");
            GetThreadsWorker()->StopAsync();
            return SR_UTILS_NS::ThreadWorkerResult::Break;
        }

        if (!pRenderContext->Init()) {
            SR_ERROR("Engine::InitializeRender() : failed to initialize the render context!");
            GetThreadsWorker()->StopAsync();
            return SR_UTILS_NS::ThreadWorkerResult::Break;
        }

        if (auto&& pEditor = pEngine->GetEditor(); pEditor && pEditor->Enabled()) {
            pEditor->Init();
        }

        pEngine->LoadStartupScene();

        m_isInitialized = true;

        return SR_UTILS_NS::ThreadWorkerResult::Success;
    }

    void InitializeState::FinalizeImpl() {
        Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");

        auto&& pWindow = pEngine->GetMainWindow();
        auto&& pWindowImpl = pWindow ? pWindow->GetImplementation<SR_GRAPH_NS::BasicWindowImpl>() : nullptr;

        /// Окно, заданное --window-rect, не меняет сохраненную пользователем геометрию
        const bool isWindowRectGiven = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::WindowRect).has_value();

        if (pWindow && pWindowImpl && pWindowImpl->GetType() != SR_GRAPH_NS::WindowType::Headless && !isWindowRectGiven) {
            if (!pWindow->GetSize().HasZero()) {
                SR_UTILS_NS::StoreUtils::User::SetInt("MainWindowWidth", pWindow->GetSize().x);
                SR_UTILS_NS::StoreUtils::User::SetInt("MainWindowHeight", pWindow->GetSize().y);
            }

            if (!pWindow->IsWindowCollapsed()) {
                SR_UTILS_NS::StoreUtils::User::SetInt("MainWindowPosX", pWindow->GetPosition().x);
                SR_UTILS_NS::StoreUtils::User::SetInt("MainWindowPosY", pWindow->GetPosition().y);
                SR_UTILS_NS::StoreUtils::User::SetBool("MainWindowIsMaximized", pWindow->IsMaximized());
            }

            SR_UTILS_NS::StoreUtils::Storage::Instance().Save();
        }

        if (auto&& pEditor = pEngine->GetEditor(); pEditor && pEditor->IsInitialized()) {
            pEditor->DeInit();
        }

        pEngine->AddSceneToQueue(SR_WORLD_NS::Scene::Ptr());

        do {
            SR_INFO("InitializeState::Finalize() : flushing scene...");
        }
        while (pEngine->FlushScene());

        pEngine->DestroyEditor();

        SR_SCRIPTING_NS::ScriptSystem::Instance().WaitForIdle();

        SR_UTILS_NS::TaskManager::Instance().RemoveDiscardable();
        SR_UTILS_NS::TaskManager::Instance().WaitForIdle();

        /// шаблоны префабов держат свои Behaviour, их нужно освободить до уничтожения скриптовой системы
        SR_UTILS_NS::ResourceManager::Instance().Update(true);

        SR_SCRIPTING_NS::ScriptSystem::DestroySingleton();

        auto&& pRenderContext = pEngine->GetRenderContext();
        if (pRenderContext) {
            pRenderContext->Close();
        }
    }
}
