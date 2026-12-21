//
// Created by Monika on 14.09.2023.
//

#include <Engine/Application.h>
#include <Engine/World/World.h>
#include <Engine/Engine.h>
#include <Engine/Settings/ProjectSettings.h>

#include <Graphics/Types/Shader.h>
#include <Graphics/Memory/CameraManager.h>
#include <Graphics/Memory/MeshManager.h>

#include <Audio/Sound.h>
#include <Audio/SoundManager.h>
#include <Audio/RawSound.h>

#include <Scripting/Base/Behaviour.h>
#include <Scripting/Base/ScriptSystem.h>

#include <Physics/PhysicsMaterial.h>
#include <Physics/PhysicsLib.h>

#include <Utils/Common/Numeric.h>
#include <Utils/Common/StringUtils.h>
#include <Utils/Serialization/SRASerialization.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/World/SceneAllocator.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/Localization/Encoding.h>
#include <Utils/Localization/LocalizationManager.h>
#include <Utils/Platform/Platform.h>
#include <Utils/ECS/LayerManager.h>
#include <Utils/Common/CLIManager.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/Types/Time.h>
#include <Utils/Common/Features.h>
#include <Utils/Common/SubscriptionMessage.h>
#include <Utils/Platform/Stacktrace.h>
#include <Utils/Network/GitHubDownloader.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/FileSystem/DirectoryVFSBackend.h>
#include <Utils/FileSystem/AndroidVFSBackend.h>
#include <Utils/FileSystem/GitHubVFSBackend.h>
#include <Utils/FileSystem/Archive.h>
#include <Utils/FileSystem/ArchiveVFSBackend.h>
#include <Utils/ECS/TagManager.h>
#include <Utils/Mods/ModManager.h>

#include <Codegen/Application.generated.hpp>

namespace SR_CORE_NS {
    Application::Application()
    {
        ApplicationManager::Instance().RegisterApplication(*this);
    }

    Application::~Application() {
        Close();
        ApplicationManager::Instance().UnRegisterApplication(*this);
        SR_UTILS_NS::Debug::DestroySingleton();
    }

    bool Application::PreInit() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::Localization::SetLocale();
        SR_UTILS_NS::Random::Initialize();

        if (SR_UTILS_NS::CLIManager::Instance().IsHeadlessMode()) {
            /// Эмулируем пустые состояния устройств ввода, так как нет возможности получать реальные данные от устройств в headless режиме.
            SR_PLATFORM_NS::SetOverriddenMouseState(SR_PLATFORM_NS::MouseState());
            SR_PLATFORM_NS::SetOverriddenKeyboardState(SR_PLATFORM_NS::KeyboardState());
        }

        SR_UTILS_NS::Path path;
        if (auto&& logPath = SR_PLATFORM_NS::GetApplicationLogPath()) {
            path = logPath.value();
        }
        else {
            path = SR_PLATFORM_NS::GetApplicationUserDataDirectory().Concat("Logs");
        }

        SR_UTILS_NS::Path logDir = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::LogDir).value_or(path.ToString());

        return InitLogger(logDir);
    }

    bool Application::EarlyInit() {
        SR_TRACY_ZONE;

        if (!SR_UTILS_NS::Debug::Instance().IsInitialized()) {
            SR_PLATFORM_NS::WriteConsoleError("Logger is not initialized!\n");
            return false;
        }

        SR_SYSTEM_LOG("Application::EarlyInit() : early initializing application...");

        SR_CORE_NS::ProjectSettings::Ptr pSettings;
        if (SR_UTILS_NS::VFS::Instance().IsExists(".srproject")) {
            pSettings = SR_UTILS_NS::ResourceManager::Instance().Find<SR_CORE_NS::ProjectSettings>(".srproject"_atom, nullptr);
            if (pSettings && !pSettings->Reload()) {
                SR_ERROR("Application::EarlyInit() : failed to reload project settings!");
                return false;
            }
            if (!pSettings) {
                pSettings = CoreResLoader::Load<SR_CORE_NS::ProjectSettings>(".srproject");
            }
            if (!pSettings) {
                SR_ERROR("Application::EarlyInit() : failed to load project settings!");
                return false;
            }
        }

        const bool isEditorDisabled = SR_UTILS_NS::CLIManager::Instance().IsFlagPresent(SR_UTILS_NS::CLIFlags::DisableEditor);
        const bool isOpenedByProjectFile = SR_UTILS_NS::CLIManager::Instance().IsAppOpenedByProjectFile();
        if (pSettings && (!isOpenedByProjectFile || isEditorDisabled)) {
            if (!pSettings->buildProfiles.empty()) {
                auto&& profiles = pSettings->buildProfiles;
                const uint32_t profileIndex = pSettings->activeBuildProfile < profiles.size() ? pSettings->activeBuildProfile : 0;
                const auto& profile = profiles[profileIndex];
                SR_PLATFORM_NS::SetApplicationInfo({
                   .name = pSettings->projectName,
                   .project = {},
                   .organization = profile.organization,
                   .version = pSettings->version,
                   .engineVersion = SR_ENGINE_VERSION
                });
            }
            SR_UTILS_NS::StoreUtils::Temp::SetBool("ApplicationIsGame", true);
            SR_INFO("Application::EarlyInit() : application is a game!");
        }
        else {
            SR_UTILS_NS::StoreUtils::Temp::SetBool("ApplicationIsGame", false);
            SR_INFO("Application::EarlyInit() : application isn't a game!");
            if (pSettings) {
                SR_PLATFORM_NS::ApplicationInfo appInfo = SR_PLATFORM_NS::GetApplicationInfo();
                appInfo.project = SR_UTILS_NS::String(pSettings->projectName);
                SR_PLATFORM_NS::SetApplicationInfo(appInfo);
            }
        }

        auto&& appInfo = SR_PLATFORM_NS::GetApplicationInfo();
        auto&& userDataAppPath = SR_PLATFORM_NS::GetUserDataDirectory().Concat(appInfo.organization).Concat(appInfo.name);
        SR_SYSTEM_LOG("Application::EarlyInit() : application info: \n\tName: {}\n\tOrganization: {}\n\tProject: {}\n\tVersion: {}\n\tEngine version: {}\n\tUser data path: {}",
              appInfo.name, appInfo.organization, appInfo.project, appInfo.version, appInfo.engineVersion, userDataAppPath
        );
        SR_UTILS_NS::VFS::Instance().Mount(userDataAppPath, new SR_UTILS_NS::DirectoryVFSBackend(userDataAppPath), 0);

        SR_UTILS_NS::Path modsFolder;
        if (pSettings && !pSettings->modsFolder.empty()) {
            modsFolder = CoreResLoader::GetResPath().Concat(pSettings->modsFolder);
        }
        const SR_UTILS_NS::Path extraModsFolder = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::ExtraMods).value_or(SR_UTILS_NS::String());
        SR_UTILS_NS::ModManager::Instance().Init(modsFolder, extraModsFolder,
            !SR_UTILS_NS::CLIManager::Instance().IsFlagPresent(SR_UTILS_NS::CLIFlags::NoMods));

        if (!SR_UTILS_NS::ResourceManager::Instance().InitCache()) {
            SR_ERROR("Application::EarlyInit() : failed to initialize cache!");
            return false;
        }

        if (SR_MATH_NS::HasSSE41()) {
            SR_SYSTEM_LOG("Application::EarlyInit() : SSE4.1 is supported.");
        }
        else {
            SR_SYSTEM_LOG("Application::EarlyInit() : SSE4.1 is NOT supported.");
        }

        SR_HTYPES_NS::Thread::Factory::Instance().SetMainThread();
        SR_HTYPES_NS::Time::Instance().Update();

        SR_UTILS_NS::Features::Instance().SetPath(CoreResLoader::GetResPath().Concat("Engine/Configs/Features.xml"));
        SR_UTILS_NS::Features::Instance().Reload();

        if (SR_UTILS_NS::Features::Instance().Enabled("SegmentationHandler", false)) {
            SR_PLATFORM_NS::InitSegmentationHandler();
        }

        if (SR_UTILS_NS::Features::Instance().Enabled("DisableStackTrace", false)) {
            SR_UTILS_NS::DisableStacktrace();
        }

        if (SR_UTILS_NS::Features::Instance().Enabled("ResourceUsePointStackTraceProfiling", false)) {
            SR_UTILS_NS::ResourceManager::Instance().EnableStackTraceProfiling();
        }

        SR_UTILS_NS::StoreUtils::Storage::Instance().Load();

        return true;
    }

    bool Application::InitializeResourcesFolder() {
        SR_TRACY_ZONE;
        SR_LOG("Application::InitializeResourcesFolder() : initializing resources folder...");

        auto&& resourcesPath = CoreResLoader::GetResPath();

        SR_UTILS_NS::VFS::Instance().UnmountAll();
        SR_PLATFORM_NS::ResetApplicationInfo();
        SR_UTILS_NS::StoreUtils::Temp::SetBool("ApplicationHasEmbeddedResources", false);
        bool embeddedResourcesMounted = false;

    #if defined(SR_DESKTOP)
        {
            auto* pArchive = new SR_UTILS_NS::ArchiveVFSBackend(SR_PLATFORM_NS::GetApplicationPath(), SR_UTILS_NS::ArchiveVFSBackendMode::File);
            if (pArchive->IsValid()) {
                if (SR_UTILS_NS::CLIManager::Instance().GetProjectPath()) {
                    pArchive->AddIgnoredPath(".srproject");
                }
                SR_UTILS_NS::VFS::Instance().Mount("", pArchive, 0);
                SR_UTILS_NS::StoreUtils::Temp::SetBool("ApplicationHasEmbeddedResources", true);
                embeddedResourcesMounted = true;
            }
            else {
                delete pArchive;
            }
        }
    #endif

        const auto engineResourcesPath = embeddedResourcesMounted
            ? SR_UTILS_NS::Path() : SR_PLATFORM_NS::GetApplicationResourcesPath();

        bool projectPathMounted = false;

        if (SR_PLATFORM_NS::GetType() == SR_UTILS_NS::PlatformType::Android) {
            /// ресурсы упакованы в assets вместе с папкой "Resources", поэтому бекенд монтируется
            /// в корень и виртуальные пути совпадают с путями внутри apk
            SR_UTILS_NS::VFS::Instance().Mount("", new SR_UTILS_NS::AndroidVFSBackend(), -100);
            projectPathMounted = true;
        }

    #ifdef SR_EMSCRIPTEN
        for (const char* directory : {"/Persistent", "/Downloads"}) {
            if (!SR_UTILS_NS::VFS::Instance().HaveMount(directory)) {
                SR_UTILS_NS::VFS::Instance().Mount(directory, new SR_UTILS_NS::DirectoryVFSBackend(directory), 200, true);
            }
        }
    #endif

        /// в assets писать нельзя, поэтому всё изменяемое (кеш, конфиги) уходит в папку данных
        /// приложения. Она монтируется поверх ресурсов, чтобы изменённые файлы имели приоритет
        if (auto&& dataPath = SR_PLATFORM_NS::GetApplicationDataPath(); dataPath && !dataPath->empty()) {
            SR_UTILS_NS::VFS::Instance().Mount("", new SR_UTILS_NS::DirectoryVFSBackend(*dataPath), -75);
            if (SR_PLATFORM_NS::GetType() == SR_UTILS_NS::PlatformType::Android &&
                !SR_UTILS_NS::VFS::Instance().CreateDirectories(dataPath->Concat(resourcesPath).ToStringView()))
            {
                SR_ERROR("Application::InitializeResourcesFolder() : failed to create writable Android resources directory!");
                return false;
            }
        }

        if (auto&& appFolder = SR_PLATFORM_NS::GetApplicationDirectory(); !appFolder.empty()) {
            SR_UTILS_NS::VFS::Instance().Mount("Bin", new SR_UTILS_NS::ReadOnlyDirectoryVFSBackend(appFolder), -50);
        }

        if (embeddedResourcesMounted && !SR_UTILS_NS::CLIManager::Instance().GetProjectPath()) {
            return true;
        }

        SR_UTILS_NS::Path selectedProjectFile;
        if (auto&& projectPath = SR_UTILS_NS::CLIManager::Instance().GetProjectPath()) {
            selectedProjectFile = SR_PLATFORM_NS::GetPathType(*projectPath) == SR_UTILS_NS::FSItemType::File
                ? *projectPath : projectPath->Concat(".srproject");
            auto&& projectResourcesPath = SR_PLATFORM_NS::GetPathType(*projectPath) == SR_UTILS_NS::FSItemType::File
                ? projectPath->GetFolder().Concat("Resources")
                : projectPath->Concat("Resources");

            if (SR_PLATFORM_NS::IsDirectoryExists(projectResourcesPath) &&
                (embeddedResourcesMounted || projectResourcesPath != engineResourcesPath)) {
                if (!embeddedResourcesMounted) {
                    auto&& pEngineReadOnlyBackend = new SR_UTILS_NS::ReadOnlyDirectoryVFSBackend(engineResourcesPath);

                    pEngineReadOnlyBackend->AddIgnoredExtension("so");
                    pEngineReadOnlyBackend->AddIgnoredExtension("pdb");
                    pEngineReadOnlyBackend->AddIgnoredExtension("dll");

                    SR_UTILS_NS::VFS::Instance().Mount(resourcesPath, pEngineReadOnlyBackend, 0);
                }
                SR_UTILS_NS::VFS::Instance().Mount(resourcesPath, new SR_UTILS_NS::DirectoryVFSBackend(projectResourcesPath), 100);
                SR_UTILS_NS::Features::Instance().Reload();
                projectPathMounted = true;
            }
            else if (embeddedResourcesMounted) {
                SR_ERROR("Application::InitializeResourcesFolder() : project resources folder does not exist: {}", projectResourcesPath);
                return false;
            }
        }

        if (auto&& gameLink = SR_UTILS_NS::CLIManager::Instance().GetOptionValue(SR_UTILS_NS::CLIOptions::GameLink)) {
            SR_INFO("Application::InitializeResourcesFolder() : game link detected: \"{}\".", gameLink.value());
            if (!embeddedResourcesMounted) {
                SR_UTILS_NS::VFS::Instance().Mount(resourcesPath, new SR_UTILS_NS::DirectoryVFSBackend(engineResourcesPath), 0);
            }
            SR_UTILS_NS::VFS::Instance().Mount("", new SR_UTILS_NS::GitHubVFSBackend(gameLink.value()), 50);
            SR_UTILS_NS::Features::Instance().Reload();
            projectPathMounted = true;
        }

        if (!projectPathMounted) {
            SR_UTILS_NS::VFS::Instance().Mount(resourcesPath, new SR_UTILS_NS::DirectoryVFSBackend(engineResourcesPath), 0);
        }

        SR_UTILS_NS::Path homePath = CoreResLoader::GetResPath();
        if (!SR_UTILS_NS::VFS::Instance().ResolvePath(homePath, SR_UTILS_NS::FileMode::Write)) {
            SRHaltTerminate("Application::InitializeResourcesFolder() : failed to resolve resources folder! Terminate because it's possible destructive launch!");
        }
        const auto projectPath = selectedProjectFile.empty() ? homePath.GetFolder().Concat(".srproject") : selectedProjectFile;

        if (SR_PLATFORM_NS::GetPathType(projectPath) == SR_UTILS_NS::FSItemType::File) {
            SR_UTILS_NS::VFS::Instance().Mount(".srproject", new SR_UTILS_NS::SingleFileDirectoryVFSBackend(projectPath), 150);
        }

        return true;
    }

    bool Application::InitLogger(const SR_UTILS_NS::Path& logDir) {
        if (SR_UTILS_NS::Debug::Instance().IsInitialized()) {
            return true;
        }

        /// Свой файл на каждый запуск, иначе одновременно запущенные процессы пишут в один файл.
        /// PID в имени совпадает с именем краш-дампа процесса
        const std::time_t time = std::time(nullptr);
        std::tm calendar = { };
        std::array<char, 32> date = { };
        if (!SR_LOCALTIME(time, calendar) || std::strftime(date.data(), date.size(), "%Y-%m-%d_%H-%M-%S", &calendar) == 0) {
            date[0] = '\0';
        }

        const SR_UTILS_NS::String fileName = "srengine_{}_{}.log"_format(date.data(), SR_PLATFORM_NS::GetCurrentProcessId());

        SR_UTILS_NS::Debug::Instance().Initialize(logDir.Concat(fileName), true, SR_UTILS_NS::Debug::Theme::Dark);
        SR_UTILS_NS::Debug::Instance().SetLevel(SR_UTILS_NS::Debug::Level::Low);

        RemoveOldLogs(logDir);

        return true;
    }

    void Application::RemoveOldLogs(const SR_UTILS_NS::Path& logDir) {
    #ifndef SR_EMSCRIPTEN
        /// Вместе с логом текущего запуска
        constexpr SR_UTILS_NS::SizeType maxLogsCount = 15;

        auto&& vfs = SR_UTILS_NS::VFS::Instance();
        const SR_UTILS_NS::StringView directory = logDir.ToStringView();

        if (!vfs.HaveMount(directory)) {
            vfs.Mount(directory, new SR_UTILS_NS::DirectoryVFSBackend(directory), 0, true);
        }

        SR_UTILS_NS::Vector<SR_UTILS_NS::Path> logs;
        vfs.GetFilesInDirectory(logs, directory, false, false);

        for (SR_UTILS_NS::SizeType i = 0; i < logs.size(); ) {
            const SR_UTILS_NS::StringView name(logs[i].GetBaseNameAndExtView());
            if (name.starts_with("srengine_") && name.ends_with(".log")) {
                ++i;
            }
            else {
                logs.erase(logs.begin() + i);
            }
        }

        if (logs.size() <= maxLogsCount) {
            return;
        }

        /// Дата и время в начале имени: порядок имен совпадает с порядком запусков
        std::sort(logs.begin(), logs.end());

        const SR_UTILS_NS::SizeType removeCount = logs.size() - maxLogsCount;
        for (SR_UTILS_NS::SizeType i = 0; i < removeCount; ++i) {
            vfs.Delete(logs[i].ToStringView());
        }
    #endif
    }

    bool Application::Init() {
        SR_TRACY_ZONE;

        SR_SYSTEM_LOG("Application::Init() : initializing application...");

        SR_LOG("Application::Init() : loaded {} tags.", SR_UTILS_NS::TagManager::Instance().GetTags().size());

        SR_WORLD_NS::SceneAllocator::Instance().Init(
            []() -> SR_WORLD_NS::Scene* {
                return new SR_CORE_NS::World();
            },
            [](const SR_WORLD_NS::Scene::Ptr& pScene) {
                Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");
                pEngine->AddSceneToQueue(pScene);
            }
        );

        m_engine = SR_CORE_NS::Engine::MakeShared(this);

        if (!m_engine->Create()) {
            SR_ERROR("Application::Init() : failed to create game engine!");
            return false;
        }

        if (!m_engine->Init()) {
            SR_ERROR("Application::Init() : failed to initialize game engine!");
            return false;
        }

        if (!m_engine->Run()) {
            SR_ERROR("Application::Init() : failed to run game engine!");
            return false;
        }

        SR_SYSTEM_LOG("Application::Init() : all systems started successfully!");

        return true;
    }

    bool AppMainLoop(void* pApplication) {
        return static_cast<Application*>(pApplication)->MainLoop();
    }

    bool Application::MainLoop() {
        SR_TRACY_ZONE;

        if (!SR_PLATFORM_NS::IsSupportThreads()) {
            SR_HTYPES_NS::Thread::Factory::Instance().ManuallyUpdateThreads();
        }

        if (m_isNeedReload) {
            SR_SCRIPTING_NS::ScriptSystem::Instance().WaitForIdle();
            Close();
            if (!InitializeResourcesFolder()) {
                SR_ERROR("Application::MainLoop() : failed to initialize resources folder!");
                m_hasErrors = true;
                return false;
            }

            if (!EarlyInit()) {
                SR_ERROR("Application::MainLoop() : failed to initialize project state!");
                m_hasErrors = true;
                return false;
            }

            m_hasErrors |= !Init();
            m_isNeedReload = false;
            if (m_hasErrors) {
                SR_ERROR("Application::MainLoop() : failed to reload application!");
                return false;
            }
        }

        if (!m_engine) {
            SR_ERROR("Application::MainLoop() : engine lost!");
            m_hasErrors = true;
            return false;
        }

        if (!m_engine->Execute()) {
            SR_SYSTEM_LOG("Application::MainLoop() : engine is not alive!");
            return false;
        }

        return true;
    }

    bool Application::Execute() {
        SR_TRACY_ZONE;
        SR_INFO("Application::Execute() : waiting for the application to close...");
        m_hasErrors = false;
        SR_PLATFORM_NS::SetApplicationMainLoop(AppMainLoop, this);
        return !m_hasErrors;
    }

    void Application::Close() {
        SR_TRACY_ZONE;

        if (m_engine) {
            m_engine->Close();
        }

        m_engine.AutoFree();

        DestroyGlobalSingletons();

        SR_UTILS_NS::Debug::Instance().System("Application::Close() : all systems were successfully closed!");
    }

    void Application::DestroyGlobalSingletons() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::TagManager::DestroySettings();
        SR_UTILS_NS::LayerManager::DestroySingleton();
        SR_UTILS_NS::LocalizationManager::DestroySingleton();

        SR_AUDIO_NS::SoundManager::DestroySingleton();
        SR_PHYSICS_NS::PhysicsLibrary::DestroySingleton();
        SR_GRAPH_NS::Memory::CameraManager::DestroySingleton();
        SR_UTILS_NS::TaskManager::DestroySingleton();
        SR_GRAPH_NS::MeshManager::DestroySingleton();
    }

    void Application::Reload() {
        m_isNeedReload = true;
    }

    SR_UTILS_NS::PlatformType Application::GetPlatformType() const {
        return SR_PLATFORM_NS::GetType();
    }

    void ApplicationManager::RegisterApplication(Application& application) {
        SR_LOCK_GUARD;
        m_applications.emplace_back(&application);
    }

    void ApplicationManager::UnRegisterApplication(Application& application) {
        SR_LOCK_GUARD;
        auto&& pIt = m_applications.find_if([&application](const Application* pApp) {
            return pApp == &application;
        });
        if (pIt == m_applications.end()) {
            SRHalt("ApplicationManager::UnRegisterApplication() : application not found!");
            return;
        }
        m_applications.erase(pIt);
    }

    SR_HTYPES_NS::Ref<Application> ApplicationManager::GetApplication() const {
        if (!m_applications.empty()) {
            return m_applications.back()->GetThis();
        }
        return nullptr;
    }
}
