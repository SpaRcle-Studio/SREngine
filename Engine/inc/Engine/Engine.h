//
// Created by Nikita on 29.12.2020.
//

#ifndef SR_ENGINE_ENGINE_H
#define SR_ENGINE_ENGINE_H

#include <Engine/stdInclude.h>

#include <Graphics/Settings/ActiveGraphicsSettings.h>

#include <Utils/Types/RefObject.h>
#include <Utils/Types/SafeQueue.h>
#include <Utils/Types/Optional.h>

namespace SR_GRAPH_NS {
    class Render;
    class RenderScene;
    class RenderContext;
    class Window;
}

namespace SR_PHYSICS_NS {
    class PhysicsScene;
}

namespace SR_GTYPES_NS {
    class Camera;
}

namespace SR_WORLD_NS {
    class Scene;
    class SceneUpdater;
}

namespace SR_UTILS_NS {
    class CmdManager;
    class Debug;
    class InputDispatcher;
    class ThreadsWorker;
}

namespace SR_CORE_GUI_NS {
    class EditorGUI;
}

namespace SR_CORE_NS {
    class EngineScene;
    class Application;

    /// @noCopyable @noMovable
    class Engine : public SR_HTYPES_NS::RefObject<Engine>, public SR_UTILS_NS::Serializable {
        SR_CLASS()
        using Super = SR_HTYPES_NS::RefObject<Engine>;
        using WindowPtr = SR_HTYPES_NS::Ref<SR_GRAPH_NS::Window>;
        using RenderContextPtr = SR_HTYPES_NS::Ref<SR_GRAPH_NS::RenderContext>;
        using CameraPtr = SR_GTYPES_NS::Camera*;
        using Clock = std::chrono::high_resolution_clock;
        using PhysicsScenePtr = SR_HTYPES_NS::Ref<SR_PHYSICS_NS::PhysicsScene>;
        using ScenePtr = SR_HTYPES_NS::Ref<SR_WORLD_NS::Scene>;
        using RenderScenePtr = SR_HTYPES_NS::Ref<SR_GRAPH_NS::RenderScene>;
    public:
        using Ptr = SR_HTYPES_NS::Ref<Engine>;

    public:
        Engine();
        explicit Engine(Application* pApplication);
        ~Engine() override;

        SR_NODISCARD bool Execute();

        void Reload();

        /// @method
        bool RunSceneGameMode(const SR_UTILS_NS::Path& path, bool gameMode);

        void AddSceneToQueue(const ScenePtr& scene);
        /// Не сохранять редактируемую сцену при ближайшей смене сцены
        void DropEditedScene() noexcept { m_isEditedSceneDropped = true; }
        void SetActive(bool isActive);
        void SetPaused(bool isPaused);
        void SetSpeed(float_t speed);
        void SetGameMode(bool enabled);
        void SetOneFramePauseSkip(bool enabled) { m_oneFramePauseSkip = enabled; }
        /// Шаги выполняются по одному фиксированному шагу за кадр; пауза остается
        void AddPausedFixedSteps(uint32_t count) { m_pausedFixedSteps += count; }
        void ClearPausedFixedSteps() { m_pausedFixedSteps = 0; }
        void ConsumePausedFixedStep();
        SR_NODISCARD uint32_t GetPausedFixedSteps() const { return m_pausedFixedSteps; }
        SR_NODISCARD float_t GetSpeed() const { return m_speed; }

        bool IsNeedReloadResources();

        void ProcessInput(float_t dt);
        void FixedUpdate();
        bool FlushScene();
        void LoadStartupScene();

        void AddWindow(WindowPtr pWindow);

        SR_NODISCARD bool HasSceneInQueue() const { return !m_sceneQueue.Empty(); }
        SR_NODISCARD const ScenePtr& GetScene() const;
        SR_NODISCARD const RenderContextPtr& GetRenderContext() const { return m_renderContext; }
        SR_NODISCARD const RenderScenePtr& GetRenderScene() const;
        SR_NODISCARD const SR_HTYPES_NS::Ref<SR_UTILS_NS::ThreadsWorker>& GetThreadsWorker() const;
        SR_NODISCARD const PhysicsScenePtr& GetPhysicsScene() const;
        SR_NODISCARD WindowPtr GetMainWindow() const { return m_windows.empty() ? SR_HTYPES_NS::Ref<SR_GRAPH_NS::Window>() : m_windows.front(); }
        SR_NODISCARD WindowPtr GetFocusedWindow() const;
        SR_NODISCARD SR_WORLD_NS::SceneUpdater* GetSceneBuilder() const;
        SR_NODISCARD bool IsActive() const { return m_isActive; }
        SR_NODISCARD bool IsRun() const { return m_isRun; }
        /// Сцена обновляется: false и в кадрах покадрового шага (SetOneFramePauseSkip, AddPausedFixedSteps)
        SR_NODISCARD bool IsPaused() const { return m_isPaused && !m_oneFramePauseSkip && m_pausedFixedSteps == 0; }
        /// Пауза, включенная пользователем, без учета покадрового шага
        SR_NODISCARD bool IsPauseRequested() const { return m_isPaused; }
        SR_NODISCARD bool IsGameMode() const { return m_isGameMode; }
        SR_NODISCARD SR_CORE_GUI_NS::EditorGUI* GetEditor() const { return m_editor; }
        SR_NODISCARD SR_UTILS_NS::CmdManager* GetCmdManager() const { return m_cmdManager; }
        SR_NODISCARD EngineScene* GetEngineScene() const { return m_engineScene; }

        /// @method @evaluate
        SR_NODISCARD bool IsApplicationFocused() const;
        /// @method @evaluate
        SR_NODISCARD float_t GetFramerate() const;

        /// @method
        void RequestQuit();
        /// @method
        void SetFullscreen(bool value);
        /// @method @evaluate
        SR_NODISCARD bool IsFullscreen() const;

        /// Копия настроек графики с учетом еще не примененных SetGraphicsSettings
        /// @method @evaluate
        SR_NODISCARD SR_GRAPH_NS::ActiveGraphicsSettings GetGraphicsSettings() const;
        /// Применяются в начале отрисовки следующего кадра: отправка прошлого кадра к этому моменту завершена
        /// @method
        void SetGraphicsSettings(const SR_GRAPH_NS::ActiveGraphicsSettings& settings);
        /// Сохраняет GetGraphicsSettings в данные пользователя, при запуске они загружаются до создания шейдеров
        /// @method
        bool SaveGraphicsSettings() const;
        /// @method @evaluate
        SR_NODISCARD SR_GRAPH_NS::UpscalerState GetUpscalerState() const;
        /// Версия апскейлера, который рисует кадр; пусто - апскейлер не работает
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetActiveUpscalerVersion() const;
        void ApplyPendingGraphicsSettings();
        SR_NODISCARD bool HasPendingGraphicsSettings() const { return m_pendingGraphicsSettings.has_value(); }

        /// Команды запуска для игры - аргументы командной строки "+команда параметры" (CLIManager::GetLaunchCommands)
        /// @method @evaluate
        SR_NODISCARD uint32_t GetLaunchCommandsCount() const;
        /// "команда параметры", пусто - нет такой
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetLaunchCommand(uint32_t index) const;

        SR_NODISCARD SR_UTILS_NS::Debug& GetDebugger() const;

    public:
        bool Create();
        bool Init();
        bool Run();
        bool Close();
        void DestroyEditor();
        void StopEngine();

    private:
        static WindowPtr CreateMainWindow();

    private:
        mutable std::recursive_mutex m_mutex;

        std::atomic<bool> m_isCreate  = false;
        std::atomic<bool> m_isInit = false;
        std::atomic<bool> m_isRun = false;

        std::atomic<bool> m_isGameMode = false;
        std::atomic<bool> m_isActive = false;
        bool m_isEditedSceneDropped = false;
        std::atomic<bool> m_isPaused = false;
        std::atomic<bool> m_oneFramePauseSkip = false;
        std::atomic<uint32_t> m_pausedFixedSteps = 0;
        std::atomic<bool> m_autoReloadResources = false;

        float_t m_speed = 1.f;
        SR_UTILS_NS::TimePointType m_timeStart;

        SR_HTYPES_NS::Ref<SR_UTILS_NS::ThreadsWorker> m_threadsWorker;

        SR_UTILS_NS::CmdManager* m_cmdManager  = nullptr;
        SR_UTILS_NS::InputDispatcher* m_input = nullptr;

        SR_HTYPES_NS::SafeQueue<ScenePtr> m_sceneQueue;

        EngineScene* m_engineScene = nullptr;
        Application* m_application = nullptr;

        SR_CORE_GUI_NS::EditorGUI* m_editor = nullptr;

        RenderContextPtr m_renderContext = { };
        SR_UTILS_NS::Optional<SR_GRAPH_NS::ActiveGraphicsSettings> m_pendingGraphicsSettings;

        SR_UTILS_NS::Vector<WindowPtr> m_windows;
        /// std::optional<Utils::CursorLock> m_cursorLockOpt = std::nullopt;

    };
}

#endif //SR_ENGINE_ENGINE_H
