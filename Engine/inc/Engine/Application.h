//
// Created by Monika on 14.09.2023.
//

#ifndef SR_ENGINE_CORE_APPLICATION_H
#define SR_ENGINE_CORE_APPLICATION_H

#include <Engine/stdInclude.h>

#include <Utils/Types/RefObject.h>
#include <Utils/FileSystem/Path.h>
#include <Utils/Platform/PlatformType.h>

namespace SR_CORE_NS {
    class Engine;

    /// @noCopyable @noMovable
    class Application : public SR_HTYPES_NS::RefObject<Application>, public SR_UTILS_NS::Serializable {
        SR_CLASS()
        using Super = SR_HTYPES_NS::RefObject<Application>;
    public:
        Application();
        ~Application() override;

    public:
        bool PreInit();
        bool EarlyInit();
        bool Init();
        bool Execute();
        bool MainLoop();
        void Close();
        /// Глобальные системы, которые не освобождает общее уничтожение синглтонов: настройки держат свои ресурсы
        static void DestroyGlobalSingletons();

        void Reload();

        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::PlatformType GetPlatformType() const;
        /// @method @evaluate
        SR_NODISCARD const SR_HTYPES_NS::Ref<Engine>& GetEngine() const { return m_engine; }
        SR_NODISCARD SR_HTYPES_NS::Ref<Engine>& GetEngine() { return m_engine; }

    protected:
        bool InitializeResourcesFolder();

    private:
        bool InitLogger(const SR_UTILS_NS::Path& logDir);
        void RemoveOldLogs(const SR_UTILS_NS::Path& logDir);

    private:
        bool m_hasErrors = false;
        std::atomic<bool> m_isNeedReload = false;

        SR_HTYPES_NS::Ref<Engine> m_engine;

    };

    /// @noCopyable @noMovable
    class ApplicationManager : public SR_UTILS_NS::Singleton<ApplicationManager>, public SR_UTILS_NS::SRClass {
        SR_REGISTER_SINGLETON(ApplicationManager)
        SR_CLASS()
    public:
        void RegisterApplication(Application& application);
        void UnRegisterApplication(Application& application);

        /// @method @evaluate
        SR_HTYPES_NS::Ref<Application> GetApplication() const;

    private:
        SR_UTILS_NS::Vector<Application*> m_applications;

    };
}

#endif //SR_ENGINE_CORE_APPLICATION_H
