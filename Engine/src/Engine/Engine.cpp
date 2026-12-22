//
// Created by Nikita on 29.12.2020.
//

#include <Engine/Engine.h>
#include <Engine/Application.h>
#include <Engine/Automation/Automation.h>
#include <Engine/EngineResources.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/SceneRunner.h>
#include <Engine/GUI/Hierarchy.h>
#include <Engine/World/EngineScene.h>
#include <Engine/Settings/ProjectSettings.h>

#include <Graphics/GUI/WidgetManager.h>
#include <Graphics/Pipeline/FidelityFXLibrary.h>
#include <Graphics/Render/RenderContext.h>
#include <Graphics/Window/Window.h>

#include <Physics/LibraryImpl.h>

#include <Audio/SoundManager.h>

#include <Scripting/Base/ScriptSystem.h>

#include <Utils/CommandManager/CmdManager.h>
#include <Utils/Input/InputDispatcher.h>
#include <Utils/Input/InputSystem.h>
#include <Utils/World/Scene.h>
#include <Utils/World/SceneUpdater.h>
#include <Utils/Common/Features.h>
#include <Utils/Common/StringAtomLiterals.h>
#include <Utils/TaskManager/ThreadWorker.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/Localization/LocalizationManager.h>
#include <Utils/Common/CLIManager.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/Platform/Platform.h>
#include <Utils/Types/GameClock.h>
#include <Utils/Types/Time.h>

#include <Codegen/Engine.generated.hpp>

namespace SR_CORE_NS {
    Engine::Engine() { }

    Engine::Engine(Application* pApplication)
        : m_application(pApplication)
    { }

    Engine::~Engine() = default;

    bool Engine::Create() {
        if (SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::AutomationPort)) {
            Automation::Instance().CaptureLog();
        }

        if (SR_UTILS_NS::CLIManager::Instance().IsFlagPresent(SR_UTILS_NS::CLIFlags::NoSystemInput)) {
            SR_UTILS_NS::Input::Instance().SetSystemInputEnabled(false);
        }

        if (SR_UTILS_NS::CLIManager::Instance().IsFlagPresent(SR_UTILS_NS::CLIFlags::Mute)) {
            SR_AUDIO_NS::SoundManager::Instance().SetMuted(true);
        }

        SR_INFO("Engine::Create() : creating main window...");

        if (SR_UTILS_NS::Features::Instance().Enabled("MainWindow", true)) {
            AddWindow(CreateMainWindow());
        }

        m_renderContext = new SR_GRAPH_NS::RenderContext();

        SR_UTILS_NS::StoreUtils::Temp::SetPointer("Engine", this);
        SR_UTILS_NS::StoreUtils::Temp::SetPointer("RenderContext", m_renderContext.Get());

        m_cmdManager = new SR_UTILS_NS::CmdManager();
        m_input = new SR_UTILS_NS::InputDispatcher();

        const bool isProjectPresent = SR_UTILS_NS::VFS::Instance().IsExists(".srproject");
        const bool isAppOpenedByProjectFile = SR_UTILS_NS::CLIManager::Instance().IsAppOpenedByProjectFile();
        const bool isGame = SR_UTILS_NS::StoreUtils::Temp::GetBool("ApplicationIsGame");
        ProjectSettings::Ptr pSettings = isProjectPresent ? CoreResLoader::Load<ProjectSettings>(".srproject") : nullptr;

        if (pSettings && !pSettings->localizationFolder.empty()) {
            SR_UTILS_NS::LocalizationManager::Instance().Init(pSettings->localizationFolder.ToStringView());
        }

        const bool isEditorEnabled = SR_UTILS_NS::Features::Instance().Enabled("Editor")
            && !SR_UTILS_NS::CLIManager::Instance().IsFlagPresent(SR_UTILS_NS::CLIFlags::DisableEditor)
            && (isAppOpenedByProjectFile || !isProjectPresent || pSettings->GetActiveProfile().packEditor)
        ;
        const bool editorOnStartupEnabled = isEditorEnabled && !isGame && SR_UTILS_NS::Features::Instance().Enabled("EditorOnStartup", false);

        SR_UTILS_NS::StoreUtils::Temp::SetBool("ApplicationIsEditor", isEditorEnabled && !isGame);
        SR_UTILS_NS::StoreUtils::Temp::SetBool("ImGuiOverlayEnabled", isEditorEnabled && SR_UTILS_NS::Features::Instance().Enabled("ImGUI", false));

        m_autoReloadResources = SR_UTILS_NS::Features::Instance().Enabled("AutoReloadResources", false);
        m_threadsWorker = SR_UTILS_NS::ThreadsWorker::Load("Engine/Configs/Threads.sras");
        if (!m_threadsWorker) {
            SR_ERROR("Engine::Create() : failed to load threads worker!");
            return false;
        }

        if (!SR_SCRIPTING_NS::ScriptSystem::Instance().IsInitialized()) {
            const bool enabledByFeature = SR_UTILS_NS::Features::Instance().Enabled("ScriptCompilation", true);
            const bool isCompilationEnabled = !isGame && enabledByFeature && (!pSettings || pSettings->enableCppScripts);
            if (!SR_SCRIPTING_NS::ScriptSystem::Instance().Init(isCompilationEnabled)) {
                if (SR_UTILS_NS::StoreUtils::User::GetBool("CompilerUserCanceled", false)) {
                    SR_INFO("Engine::Init() : user canceled scripts usage!");
                }
                else {
                    SR_ERROR("Engine::Init() : failed to initialize script system!");
                }
            }
        }

        if (!m_renderContext->PreInit()) {
            SR_ERROR("Engine::Create() : failed to pre-initialize render context!");
            return false;
        }

        if (isEditorEnabled) {
            SR_LOG("Engine::Create() : editor is enabled.");
            m_editor = new SR_CORE_GUI_NS::EditorGUI(GetThis());
            m_editor->SetRenderContext(m_renderContext.Get());
            SR_PLATFORM_NS::RegisterApplication();
        }
        else {
            SR_LOG("Engine::Create() : editor is disabled.");
        }

        if (m_isCreate) {
            SR_ERROR("Engine::Create() : game engine is already created!");
            return false;
        }

        SR_INFO("Engine::Create() : creating game engine...");

        m_input->Register(&Graphics::GUI::GlobalWidgetManager::Instance());

        if (m_editor) {
            m_input->Register(m_editor);
        }

        SetGameMode(!editorOnStartupEnabled);

        m_timeStart = Clock::now();

        m_isCreate = true;

        return true;
    }

    Engine::WindowPtr Engine::CreateMainWindow() {
        SR_LOG("Engine::CreateMainWindow() : trying to find screen resolution...");

        auto&& resolutions = SR_PLATFORM_NS::GetScreenResolutions();

        if (resolutions.empty()) {
            SR_ERROR("Engine::CreateMainWindow() : supported resolutions are not found! Window can not be created!");
            return nullptr;
        }
        else {
            SR_UTILS_NS::String logResolutions;
            uint32_t index = 0;
            for (auto&& resolution : resolutions) {
                logResolutions += "\n\t{}: {}x{}"_format(++index, resolution.x, resolution.y);
            }
            SR_LOG("Engine::CreateMainWindow() : found {} resolutions:{}", resolutions.size(), logResolutions);
        }

        SR_MATH_NS::UVector2 resolution = resolutions[SR_MAX(static_cast<uint32_t>(resolutions.size() / 2), 0)];

        SR_LOG("Engine::CreateMainWindow() : selected resolution {}x{}", resolution.x, resolution.y);

        if (resolution.HasZero()) {
            SR_ERROR("Engine::CreateMainWindow() : resolution can not be {}x{}!", resolution.x, resolution.y);
            return nullptr;
        }

        SR_GRAPH_NS::Window::Ptr pWindow = new SR_GRAPH_NS::Window();

        if (!pWindow->Initialize("SpaRcle Engine", resolution)) {
            SR_ERROR("Engine::CreateMainWindow() : failed to initialize window!");
            return nullptr;
        }

        SR_LOG("Engine::CreateMainWindow() : initializing window callbacks...");

        pWindow->SetFocusCallback([](bool focus) {
            //SR_SYSTEM_LOG("Window focus state: {}", focus ? "True" : "False");
            SR_UTILS_NS::Input::Instance().Reload();
        });

        pWindow->SetScrollCallback([](double_t xOffset, double_t yOffset) {
            SR_UTILS_NS::Input::Instance().SetMouseScroll(xOffset, yOffset);
        });

        /// pWindow->SetFocusCallback([](bool focus) {
        ///     if (!focus) {
        ///         auto&& input = SR_UTILS_NS::Input::Instance();
        ///         input.ForceUnlockCursor();
        ///     }
        /// });

        return pWindow;
    }

    bool Engine::Init() {
        if (!m_isCreate) {
            SR_ERROR("Engine::Init() : engine is not created!");
            return false;
        }

        if (m_isInit) {
            SR_ERROR("Engine::Init() : engine is already initialized!");
            return false;
        }

        SR_INFO("Engine::Init() : initializing game engine...");

        m_isInit = true;

        return true;
    }

    bool Engine::Run() {
        if (!m_isInit) {
            SR_ERROR("Engine::Run() : engine is not initialized!");
            return false;
        }

        if (m_isRun) {
            SR_ERROR("Engine::Run() : engine is already running!");
            return false;
        }

        SR_INFO("Engine::Run() : running game engine...");

        m_isRun = true;

        auto&& cli = SR_UTILS_NS::CLIManager::Instance();
        if (auto&& automationPort = cli.GetOptionValue(SR_UTILS_NS::CLIOptions::AutomationPort)) {
            uint16_t port = 0;
            auto&& text = automationPort.value();
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), port);
            const SR_UTILS_NS::Path discoveryFile(cli.GetOptionValue(SR_UTILS_NS::CLIOptions::AutomationFile).value_or(SR_UTILS_NS::String()));

            if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size()) {
                SR_ERROR("Engine::Run() : invalid --automation-port '{}'", text);
                Automation::Instance().Stop();
            }
            else if (!Automation::Instance().Start(*this, port, discoveryFile)) {
                SR_ERROR("Engine::Run() : failed to start automation on port {}", port);
            }
        }

        if (m_threadsWorker) {
            m_threadsWorker->Start();
        }

        return true;
    }

    void Engine::DestroyEditor() {
        SR_SYSTEM_LOG("Engine::DestroyEditor() : destroying editor...");

        if (m_editor && m_editor->Enabled()) {
            SR_SYSTEM_LOG("Engine::DestroyEditor() : saving editor gui...");
            m_editor->Save();
        }

        SR_INFO("Engine::DestroyEditor() : destroying the editor...");

        if (m_editor && m_editor->Enabled()) {
            SR_SYSTEM_LOG("Engine::DestroyEditor() : disabling editor gui...");
            m_editor->Enable(false);
            m_input->Unregister(m_editor);
        }
        SR_SAFE_DELETE_PTR(m_editor);
    }

    void Engine::StopEngine() {
        SR_SYSTEM_LOG("Engine::StopEngine() : stopping the engine...");
        m_isRun = false;
    }

    bool Engine::Close() {
        SR_TRACY_ZONE;

        SR_INFO("Engine::Close() : closing game engine...");

        if (m_threadsWorker && m_threadsWorker->IsActive()) {
            SR_LOG("Engine::Close() : stopping threads worker...");
            m_threadsWorker->Stop();
            m_threadsWorker.Reset();
        }

        /// Команды выполняются в потоке движка: останавливать только после него
        Automation::Instance().Stop();

        SRAssert2(!m_editor, "Engine::Close() : editor is not destroyed! Call DestroyEditor() before closing the engine!");

        m_isRun = false;

        if (m_threadsWorker) {
            if (m_threadsWorker->IsActive()) {
                m_threadsWorker->Stop();
            }
            m_threadsWorker.Reset();
        }

        if (m_input) {
            m_input->UnregisterAll();
        }
        SR_SAFE_DELETE_PTR(m_input);

        SR_SAFE_DELETE_PTR(m_cmdManager);

        m_renderContext.AutoFree();

        for (auto&& pWindow : m_windows) {
            if (pWindow) {
                pWindow->Close();
            }
            pWindow.AutoFree();
        }

        return true;
    }

    void Engine::AddSceneToQueue(const SR_HTYPES_NS::Ref<SR_WORLD_NS::Scene>& pScene)  {
        SR_TRACY_ZONE;
        if (m_sceneQueue.Contains(pScene)) {
            return;
        }
        m_sceneQueue.Push(pScene);
    }

    void Engine::Reload() {
        SR_TRACY_ZONE;
        m_application->Reload();
    }

    void Engine::FixedUpdate() {
        SR_TRACY_ZONE;

        const auto&& pFocusedWindow = GetFocusedWindow();

        if (m_editor && pFocusedWindow) {
            m_editor->FixedUpdate();
        }
    }

    void Engine::SetActive(bool isActive) {
        if (m_isActive == isActive) {
            return;
        }

        m_isActive = isActive;

        /// Каждый запуск симуляции - новая игра: время из сохранения восстанавливает сама игра
        SR_HTYPES_NS::GameClock::Instance().Reset();
        SR_HTYPES_NS::Time::Instance().ResetFixedTick();

        if (m_engineScene) {
            m_engineScene->SetActive(isActive);
        }
    }

    void Engine::SetSpeed(float_t speed) {
        m_speed = speed;
    }

    void Engine::ConsumePausedFixedStep() {
        uint32_t steps = m_pausedFixedSteps.load();
        while (steps > 0 && !m_pausedFixedSteps.compare_exchange_weak(steps, steps - 1)) {
            SR_NOOP;
        }
    }

    void Engine::SetPaused(bool isPaused) {
        if (m_isPaused == isPaused) {
            return;
        }

        m_isPaused = isPaused;

        if (m_engineScene) {
            m_engineScene->SetPaused(isPaused);
        }
    }

    bool Engine::FlushScene() {
        SR_TRACY_ZONE;

        if (m_sceneQueue.Empty()) {
            return false;
        }

        m_sceneQueue.Flush([this](auto&& newScene) {
            if (m_cmdManager) {
                m_cmdManager->Clear();
            }

            /// Запущенная сцена и ее копия для запуска хранят игровое состояние, а не редактируемое
            const bool isDropped = std::exchange(m_isEditedSceneDropped, false);
            if (m_engineScene && m_engineScene->pScene && !m_isActive && !isDropped
                && !m_engineScene->pScene->GetPath().Contains(SR_WORLD_NS::Scene::RuntimeScenePath)) {
                m_engineScene->pScene->SaveScene();
            }

            SR_SAFE_DELETE_PTR(m_engineScene);

            if (!newScene) {
                return;
            }

            m_engineScene = new EngineScene(newScene, this);
            if (!m_engineScene->Init()) {
                SR_ERROR("Engine::FlushScene() : failed to initialize scene!");
                SR_SAFE_DELETE_PTR(m_engineScene);
            }
        });

        if (m_editor && m_engineScene) {
            m_editor->SetScene(m_engineScene->pScene);
        }

        if (m_engineScene && m_engineScene->pScene) {
            m_engineScene->pScene->GetEntityController()->SetActiveController();
        }

        return true;
    }

    void Engine::LoadStartupScene() {
        SR_TRACY_ZONE;

        SR_LOG("Engine::LoadStartupScene() : loading startup scene...");

        auto&& optionPath = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::RunScene);
        if (optionPath.has_value()) {
            SR_LOG("Engine::LoadStartupScene() : command line option to run scene detected: {}", optionPath.value());

            SR_UTILS_NS::Path scenePath(optionPath.value());
            if (!scenePath.IsFile()) {
                scenePath = CoreResLoader::GetResPath().Concat(scenePath);
            }
            RunSceneGameMode(scenePath, true);
        }
        else if (SR_UTILS_NS::StoreUtils::Temp::GetBool("ApplicationIsGame")) {
            if (auto&& pSettings = CoreResLoader::Load<ProjectSettings>(".srproject")) {
                if (auto&& scenePath = CoreResLoader::GetResPath().Concat(pSettings->mainScene); scenePath.IsFile()) {
                    RunSceneGameMode(scenePath, true);
                }
            }
            else {
                SRHalt("Engine::LoadStartupScene() : application is a game, but project file isn't present!");
            }
        }

        if (m_sceneQueue.Empty()) {
            if (!m_engineScene && (m_editor && !m_editor->LoadSceneFromCachedPath())) {
                if (auto&& pScene = SR_WORLD_NS::Scene::NewScene(SR_WORLD_NS::SceneLogicType::Asset)) {
                    AddSceneToQueue(pScene);
                    SR_LOG("Engine::LoadStartupScene() : new startup scene created successfully!");
                }
                else {
                    SR_ERROR("Engine::Create() : failed to create new scene!");
                }
            }
            else {
                SR_LOG("Engine::LoadStartupScene() : no startup scene found.");
                return;
            }
        }
    }

    bool Engine::RunSceneGameMode(const SR_UTILS_NS::Path& path, bool gameMode) {
        SR_TRACY_ZONE;

        if (!SR_WORLD_NS::Scene::PlayScene(path)) {
            SR_ERROR("Engine::RunSceneGameMode() : failed to run scene \"{}\"", path);
            return false;
        }

        if (gameMode) {
            SetGameMode(true);
        }
        SetActive(true);
        SR_LOG("Engine::RunSceneGameMode() : running scene \"{}\"...", path);
        return true;
    }

    void Engine::SetGameMode(bool enabled) {
        SR_TRACY_ZONE;

        m_isGameMode = enabled;

        if (m_editor) {
            if (m_isGameMode) {
                m_editor->HideAll();
                //m_cursorLockOpt.emplace();
            }
            else {
                m_editor->ShowAll();
                //m_cursorLockOpt = std::nullopt;
            }
        }

        if (m_engineScene) {
            m_engineScene->SetGameMode(m_isGameMode);
        }

        if (m_editor) {
            m_editor->Enable(!m_isGameMode);
        }
    }

    bool Engine::IsNeedReloadResources() {
        /// Игра из редактора (Play) - тоже разработка; без редактора игровой режим ресурсы не перезагружает
        return m_autoReloadResources && (!IsGameMode() || m_editor);
    }

    const Engine::ScenePtr& Engine::GetScene() const {
        static ScenePtr nullScene;
        return m_engineScene ? m_engineScene->pScene : nullScene;
    }

    SR_WORLD_NS::SceneUpdater* Engine::GetSceneBuilder() const {
        return m_engineScene ? m_engineScene->pSceneUpdater : nullptr;
    }

    const Engine::RenderScenePtr& Engine::GetRenderScene() const {
        if (m_engineScene) {
            return m_engineScene->pRenderScene;
        }
        static RenderScenePtr nullRenderScene;
        return nullRenderScene;
    }

    const Engine::PhysicsScenePtr& Engine::GetPhysicsScene() const {
        if (m_engineScene) {
            return m_engineScene->pPhysicsScene;
        }
        static PhysicsScenePtr nullPhysicsScene;
        return nullPhysicsScene;
    }

    bool Engine::Execute() {
        SR_TRACY_ZONE;
        SR_LOCK_GUARD;

        bool isAlive = true;

        if (!IsRun()) {
            SR_SYSTEM_LOG("Engine::Execute() : engine is not running!");
            isAlive = false;
        }

        if (!m_threadsWorker->IsAlive()) {
            SR_SYSTEM_LOG("Engine::Execute() : threads worker is not alive!");
            isAlive = false;
        }
        else {
            m_threadsWorker->Execute();
        }

        if (m_threadsWorker && !isAlive && m_threadsWorker->IsActive()) {
            m_threadsWorker->Stop();
            m_threadsWorker.Reset();
        }

        return isAlive;
    }

    void Engine::AddWindow(Engine::WindowPtr pWindow) {
        pWindow->SetResizeCallback([this](auto&& size) {
            if (m_renderContext) {
                m_renderContext->OnResize(size);
            }
        });

        m_windows.emplace_back(std::move(pWindow));
    }

    bool Engine::IsApplicationFocused() const {
        return GetFocusedWindow();
    }

    void Engine::RequestQuit() {
        SR_TRACY_ZONE;
        StopEngine();
    }

    void Engine::SetFullscreen(bool value) {
        if (auto&& pWindow = GetMainWindow()) {
            pWindow->SetFullScreen(value);
        }
    }

    bool Engine::IsFullscreen() const {
        auto&& pWindow = GetMainWindow();
        return pWindow && pWindow->IsFullScreen();
    }

    SR_GRAPH_NS::ActiveGraphicsSettings Engine::GetGraphicsSettings() const {
        if (m_pendingGraphicsSettings.has_value()) {
            return m_pendingGraphicsSettings.value();
        }

        if (m_renderContext) {
            return m_renderContext->GetActiveGraphicsSettings();
        }

        return SR_GRAPH_NS::ActiveGraphicsSettings();
    }

    void Engine::SetGraphicsSettings(const SR_GRAPH_NS::ActiveGraphicsSettings& settings) {
        m_pendingGraphicsSettings = settings;
    }

    bool Engine::SaveGraphicsSettings() const {
        return SR_GRAPH_NS::RenderContext::SaveGraphicsSettings(GetGraphicsSettings());
    }

    SR_GRAPH_NS::UpscalerState Engine::GetUpscalerState() const {
        return SR_GRAPH_NS::FidelityFXLibrary::Instance().GetUpscalerState();
    }

    SR_UTILS_NS::String Engine::GetActiveUpscalerVersion() const {
        auto&& library = SR_GRAPH_NS::FidelityFXLibrary::Instance();
        if (!m_renderContext || !library.IsActive(m_renderContext->GetActiveGraphicsSettings(), nullptr)) {
            return SR_UTILS_NS::String();
        }
        return library.GetActiveVersionName();
    }

    void Engine::ApplyPendingGraphicsSettings() {
        if (!m_pendingGraphicsSettings.has_value()) {
            return;
        }

        if (m_renderContext && m_renderContext->GetActiveGraphicsSettings() != m_pendingGraphicsSettings.value()) {
            m_renderContext->SetGraphicsSettings(m_pendingGraphicsSettings.value());
        }

        m_pendingGraphicsSettings.reset();
    }

    uint32_t Engine::GetLaunchCommandsCount() const {
        return static_cast<uint32_t>(SR_UTILS_NS::CLIManager::Instance().GetLaunchCommands().size());
    }

    SR_UTILS_NS::String Engine::GetLaunchCommand(uint32_t index) const {
        auto&& commands = SR_UTILS_NS::CLIManager::Instance().GetLaunchCommands();
        if (index >= commands.size()) {
            return SR_UTILS_NS::String();
        }

        return commands[index];
    }

    float_t Engine::GetFramerate() const {
        if (m_threadsWorker) {
            static const SR_UTILS_NS::StringAtom deltaTimeKey = "DeltaTime";
            if (const float_t dt = SR_UTILS_NS::StoreUtils::Temp::GetFloat(deltaTimeKey, 0.f); dt > 0.f) {
                return 1.f / dt;
            }
        }
        return 0.f;
    }

    SR_UTILS_NS::Debug& Engine::GetDebugger() const {
        return SR_UTILS_NS::Debug::Instance();
    }

    Engine::WindowPtr Engine::GetFocusedWindow() const {
        for (auto&& pWindow : m_windows) {
            if (pWindow->IsWindowFocus()) {
                return pWindow;
            }
        }
        static WindowPtr nullWindow;
        return nullWindow;
    }

    const SR_HTYPES_NS::Ref<SR_UTILS_NS::ThreadsWorker>& Engine::GetThreadsWorker() const {
        return m_threadsWorker;
    }

    void Engine::ProcessInput(float_t dt) {
        SR_TRACY_ZONE;

        const auto&& pFocusedWindow = GetFocusedWindow();

        if (pFocusedWindow) {
            SR_UTILS_NS::Input::Instance().SetFocusedWindowRect(pFocusedWindow->GetWindowRect());
        }
        else {
            SR_UTILS_NS::Input::Instance().SetFocusedWindowRect({});
        }

        SR_UTILS_NS::Input::Instance().SetPlayMode(!IsPaused() && IsGameMode());
        SR_UTILS_NS::Input::Instance().Update(dt);

        if (pFocusedWindow) {
            if (m_input) {
                m_input->Check();
            }

            bool lShiftPressed = SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::LShift);

            if (m_cmdManager && !IsGameMode() && SR_UTILS_NS::Input::Instance().GetKey(SR_UTILS_NS::KeyCode::LCtrl)) {
                if (SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::Z)) {
                    m_cmdManager->Cancel();
                }

                if (SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::Y)) {
                    if (!m_cmdManager->Redo()) {
                        SR_WARN("Engine::FixedUpdate() : failed to redo \"{}\" command!", m_cmdManager->GetLastCmdName());
                    }
                }
            }

            /// if (!IsGameMode() && m_editor && SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::F1)) {
            ///     m_editor->SetDockingEnabled(!m_editor->IsDockingEnabled());
            /// }

            if (m_editor && IsActive() && SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::F2)) {
                SetGameMode(!IsGameMode());
            }

            if (SR_UTILS_NS::Input::Instance().GetKeyDown(SR_UTILS_NS::KeyCode::F3) && lShiftPressed) {
                Reload();
            }
        }
    }
}
