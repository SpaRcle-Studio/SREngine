//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_H

#include <Engine/Automation/AutomationCall.h>
#include <Engine/Automation/AutomationServer.h>

#include <Graphics/Settings/ActiveGraphicsSettings.h>

#include <Utils/Common/Singleton.h>
#include <Utils/Debug.h>
#include <Utils/Input/KeyCodes.h>
#include <Utils/Types/Pair.h>

namespace SR_CORE_NS {
    enum class AutomationLogLevel : uint8_t {
        None, Errors, Warnings, All
    };

    struct AutomationLogLine {
        uint64_t sequence = 0;
        SR_UTILS_NS::DebugLogType type = SR_UTILS_NS::DebugLogType::Log;
        SR_UTILS_NS::String text;
    };

    /// Соединение и то, что оно поменяло в движке: при отключении это возвращается
    struct AutomationClient {
        uint64_t id = 0;
        bool isAuthorized = false;
        AutomationLogLevel log = AutomationLogLevel::None;
        bool scriptEvents = false;

        SR_UTILS_NS::Vector<SR_UTILS_NS::KeyCode> heldKeys;
        bool hasPaused = false;
        bool hasChangedSpeed = false;
        bool hasChangedTimeScale = false;
        bool hasChangedGraphicsSettings = false;
        bool hasChangedShaderMacros = false;
    };

    /// Сервер слушает только 127.0.0.1. Клиенты, вызовы и события - только в потоке движка (AutomationState);
    /// из других потоков приходят лог, пакеты и вызовы скриптового API
    /// @noCopyable @noMovable
    class Automation : public SR_UTILS_NS::Singleton<Automation>, public SR_UTILS_NS::SRClass {
        SR_REGISTER_SINGLETON(Automation)
        SR_CLASS()
    public:
        static constexpr uint32_t PROTOCOL_VERSION = 2;
        static constexpr uint64_t MAX_LOG_HISTORY = 4096;
        /// Лишние строки лога между кадрами отбрасываются
        static constexpr uint64_t MAX_LOG_QUEUE = 65536;

    public:
        ~Automation() override;

        /// Лог собирается с этого момента, до Start: ошибки инициализации тоже видны клиенту
        void CaptureLog();
        /// discoveryFile пустой - файл в общей папке обнаружения
        bool Start(Engine& engine, uint16_t port, const SR_UTILS_NS::Path& discoveryFile);
        void Stop();
        void Update(Engine& engine);

        void RegisterCommand(AutomationCommand command);
        SR_NODISCARD const SR_UTILS_NS::Vector<AutomationCommand>& GetCommands() const { return m_commands; }
        SR_NODISCARD uint64_t GetFrame() const { return m_frame; }

        bool Authorize(uint64_t client, SR_UTILS_NS::StringView token);
        /// nullptr - клиент уже отключен
        SR_NODISCARD AutomationClient* FindClient(uint64_t id);
        SR_NODISCARD SR_UTILS_NS::Vector<AutomationClient>& GetClients() { return m_clients; }
        /// Отменяет отложенный вызов клиента с этим id; false - такого нет
        bool CancelCall(uint64_t client, const SR_UTILS_NS::JsonValueView& id);

        /// Пауза, скорость и масштаб игрового времени общие для клиентов: прежнее значение (как было до первого
        /// изменения из Automation) возвращается, когда отключится последний клиент, который их менял.
        /// Пауза, поставленная не через Automation, не снимается
        void TakePause(uint64_t client, Engine& engine);
        void Resume(Engine& engine);
        void ChangeSpeed(uint64_t client, Engine& engine, float_t speed);
        void ChangeTimeScale(uint64_t client, float_t timeScale);
        /// Настройки графики и макросы шейдеров RenderContext возвращаются так же; в файл пользователя не пишутся
        void ChangeGraphicsSettings(uint64_t client, Engine& engine, const SR_GRAPH_NS::ActiveGraphicsSettings& settings);
        void ChangeShaderMacro(uint64_t client, Engine& engine, SR_UTILS_NS::StringAtom macro, bool isEnabled);

        /// Только в потоке движка
        SR_NODISCARD const SR_UTILS_NS::Vector<AutomationLogLine>& GetLogHistory() const { return m_logHistory; }
        /// Номер последней записанной строки, включая еще не разобранные
        SR_NODISCARD uint64_t GetLogSequence();

        SR_NODISCARD SR_UTILS_NS::Vector<SR_UTILS_NS::String> GetFlags() const;
        void ClearFlags();

        uint64_t AddConsoleRequest(SR_UTILS_NS::StringView line);
        /// false - ответа еще нет
        bool TakeConsoleResponse(uint64_t id, SR_UTILS_NS::String& output);
        void RemoveConsoleRequest(uint64_t id);

    public:
        /// Сервер запущен: игра может сообщать о состояниях
        /// @method @evaluate
        SR_NODISCARD bool IsEnabled() const { return m_isEnabled; }

        /// Флаг состояния игры, его ждет клиент (wait.flag)
        /// @method
        void SetFlag(SR_UTILS_NS::StringView name);
        /// @method
        void ClearFlag(SR_UTILS_NS::StringView name);
        /// @method @evaluate
        SR_NODISCARD bool HasFlag(SR_UTILS_NS::StringView name) const;

        /// Событие подписанным клиентам: имя и произвольные данные (обычно JSON)
        /// @method
        void SendEvent(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView data);

        /// Консольный запрос клиента (console.execute), который еще никто не взял; 0 - нет. Игра выполняет
        /// строку своей консолью и отвечает RespondConsole
        /// @method
        uint64_t TakeConsoleRequest();
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetConsoleRequest(uint64_t id) const;
        /// @method
        void RespondConsole(uint64_t id, SR_UTILS_NS::StringView output);

    private:
        struct ConsoleRequest {
            uint64_t id = 0;
            SR_UTILS_NS::String line;
            SR_UTILS_NS::String output;
            bool isTaken = false;
            bool isDone = false;
        };

        void OnLog(SR_UTILS_NS::StringView message, SR_UTILS_NS::DebugLogType type);
        void ReleaseLog();
        void ProcessLog();
        void ProcessScriptEvents();
        void ProcessDisconnected(Engine& engine);
        void ProcessPending(Engine& engine);
        void HandleRequest(Engine& engine, const AutomationPacket& packet);
        void RevertClient(Engine& engine, const AutomationClient& client);

        void Respond(const AutomationCall& call);
        void RespondError(uint64_t client, const SR_UTILS_NS::JsonValue& id, int64_t code, SR_UTILS_NS::StringView message);
        void SendJson(uint64_t client, const SR_UTILS_NS::JsonValue& message, const SR_UTILS_NS::JsonValue& id);
        void QueueScriptEvent(SR_UTILS_NS::JsonValue event);

        AutomationClient& GetOrCreateClient(uint64_t id);
        SR_NODISCARD const AutomationCommand* FindCommand(SR_UTILS_NS::StringView name) const;

        bool WriteDiscoveryFile(Engine& engine, const SR_UTILS_NS::Path& discoveryFile);
        void RemoveDiscoveryFile();

    private:
        std::atomic<bool> m_isEnabled = false;
        uint16_t m_port = 0;

        bool m_isPauseOwned = false;
        bool m_hasSavedSpeed = false;
        float_t m_savedSpeed = 1.f;
        bool m_hasSavedTimeScale = false;
        float_t m_savedTimeScale = 1.f;
        SR_UTILS_NS::Optional<SR_GRAPH_NS::ActiveGraphicsSettings> m_savedGraphicsSettings;
        /// Макрос и был ли он определён до первого изменения
        SR_UTILS_NS::Vector<SR_UTILS_NS::Pair<SR_UTILS_NS::StringAtom, bool>> m_savedShaderMacros;
        uint64_t m_frame = 0;
        SR_UTILS_NS::String m_token;
        SR_UTILS_NS::Path m_discoveryFile;

        AutomationServer m_server;
        SR_UTILS_NS::Vector<AutomationCommand> m_commands;
        SR_UTILS_NS::Vector<AutomationClient> m_clients;
        SR_UTILS_NS::Vector<AutomationCall*> m_pending;
        SR_UTILS_NS::Vector<AutomationPacket> m_packets;
        SR_UTILS_NS::Vector<uint64_t> m_disconnected;

        uint64_t m_logListener = 0;
        std::mutex m_logMutex;
        SR_UTILS_NS::Vector<AutomationLogLine> m_logQueue;
        SR_UTILS_NS::Vector<AutomationLogLine> m_logBatch;
        SR_UTILS_NS::Vector<AutomationLogLine> m_logHistory;
        uint64_t m_lastLogSequence = 0;

        /// Скрипты могут работать не только в потоке движка: их данные - под блокировкой, события уходят из Update
        mutable std::mutex m_stateMutex;
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> m_flags;
        SR_UTILS_NS::Vector<SR_UTILS_NS::JsonValue> m_scriptEvents;
        SR_UTILS_NS::Vector<ConsoleRequest> m_consoleRequests;
        uint64_t m_nextConsoleRequest = 1;

    };
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_H
