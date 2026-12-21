//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/Automation.h>
#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Engine.h>

#include <Graphics/Render/RenderContext.h>

#include <Utils/Common/CLIManager.h>
#include <Utils/Input/InputSystem.h>
#include <Utils/Platform/Platform.h>
#include <Utils/Types/GameClock.h>

#include <Codegen/Automation.generated.hpp>

namespace SR_CORE_NS {
    Automation::~Automation() {
        Stop();
    }

    void Automation::ReleaseLog() {
        if (m_logListener != 0) {
            SR_UTILS_NS::Debug::Instance().RemoveListener(m_logListener);
            m_logListener = 0;
        }

        std::lock_guard lock(m_logMutex);
        m_logQueue.clear();
    }

    void Automation::CaptureLog() {
        if (m_logListener != 0) {
            return;
        }

        m_logListener = SR_UTILS_NS::Debug::Instance().AddListener([this](SR_UTILS_NS::StringView message, SR_UTILS_NS::DebugLogType type) {
            OnLog(message, type);
        });
    }

    bool Automation::Start(Engine& engine, uint16_t port, const SR_UTILS_NS::Path& discoveryFile) {
        SR_TRACY_ZONE;

        if (m_isEnabled) {
            return true;
        }

        CaptureLog();

        if (!m_server.Start(port)) {
            ReleaseLog();
            return false;
        }

        m_port = port;

        std::random_device randomDevice;
        m_token.clear();
        for (uint32_t i = 0; i < 4; ++i) {
            m_token += "{:08x}"_format(randomDevice());
        }

        if (m_commands.empty()) {
            AutomationCommands::RegisterAll(*this);
        }

        m_isEnabled = true;

        if (!WriteDiscoveryFile(engine, discoveryFile)) {
            SR_ERROR("Automation::Start() : failed to write the discovery file '{}'", m_discoveryFile.ToStringView());
            Stop();
            return false;
        }

        SR_LOG("Automation::Start() : listening on 127.0.0.1:{}, discovery file '{}'", m_port, m_discoveryFile.ToStringView());

        return true;
    }

    void Automation::Stop() {
        ReleaseLog();

        if (!m_isEnabled) {
            return;
        }

        m_isEnabled = false;

        for (auto&& pCall : m_pending) {
            delete pCall;
        }
        m_pending.clear();

        m_server.Stop();
        RemoveDiscoveryFile();
        m_clients.clear();

        std::lock_guard lock(m_stateMutex);
        m_consoleRequests.clear();
        m_scriptEvents.clear();
    }

    void Automation::RegisterCommand(AutomationCommand command) {
        for (auto&& existing : m_commands) {
            if (existing.name == command.name) {
                SR_ERROR("Automation::RegisterCommand() : command '{}' is already registered!", command.name);
                return;
            }
        }

        m_commands.emplace_back(std::move(command));
    }

    void Automation::Update(Engine& engine) {
        SR_TRACY_ZONE;

        if (!m_isEnabled) {
            return;
        }

        ++m_frame;

        /// Пауза снята не через Automation (кнопка редактора): клиентам больше нечего возвращать
        if (m_isPauseOwned && !engine.IsPauseRequested()) {
            m_isPauseOwned = false;
            for (auto&& client : m_clients) {
                client.hasPaused = false;
            }
        }

        ProcessLog();

        m_server.TakeEvents(m_packets, m_disconnected);
        for (auto&& packet : m_packets) {
            HandleRequest(engine, packet);
        }
        m_packets.clear();

        ProcessDisconnected(engine);
        ProcessPending(engine);
        ProcessScriptEvents();
    }

    void Automation::OnLog(SR_UTILS_NS::StringView message, SR_UTILS_NS::DebugLogType type) {
        std::lock_guard lock(m_logMutex);

        if (m_logQueue.size() >= MAX_LOG_QUEUE) {
            return;
        }

        AutomationLogLine line;
        line.sequence = m_lastLogSequence + m_logQueue.size() + 1;
        line.type = type;
        line.text = message;
        m_logQueue.emplace_back(std::move(line));
    }

    uint64_t Automation::GetLogSequence() {
        std::lock_guard lock(m_logMutex);
        return m_lastLogSequence + m_logQueue.size();
    }

    void Automation::ProcessLog() {
        {
            std::lock_guard lock(m_logMutex);
            m_logBatch.swap(m_logQueue);
            m_logQueue.clear();

            if (!m_logBatch.empty()) {
                m_lastLogSequence = m_logBatch.back().sequence;
            }
        }

        if (m_logBatch.empty()) {
            return;
        }

        for (auto&& line : m_logBatch) {
            const bool isError = SR_UTILS_NS::IsErrorLogType(line.type);
            const bool isWarning = SR_UTILS_NS::IsWarningLogType(line.type);

            SR_UTILS_NS::String body;
            for (auto&& client : m_clients) {
                const bool isWanted = client.isAuthorized && (client.log == AutomationLogLevel::All
                    || (client.log == AutomationLogLevel::Warnings && (isError || isWarning))
                    || (client.log == AutomationLogLevel::Errors && isError));
                if (!isWanted) {
                    continue;
                }

                if (body.empty()) {
                    auto&& params = AutomationJson::MakeObject();
                    params.Set("type", AutomationJson::MakeString("log"));
                    params.Set("sequence", AutomationJson::MakeInt(static_cast<int64_t>(line.sequence)));
                    params.Set("level", AutomationJson::MakeString(SR_UTILS_NS::EnumReflector::ToStringAtom(line.type).ToStringView()));
                    params.Set("text", AutomationJson::MakeString(line.text));

                    auto&& event = AutomationJson::MakeObject();
                    event.Set("jsonrpc", AutomationJson::MakeString("2.0"));
                    event.Set("method", AutomationJson::MakeString("event"));
                    event.Set("params", params);
                    body = event.View().ToCompactJson();
                }

                if (!body.empty()) {
                    m_server.Send(client.id, body);
                }
            }

            m_logHistory.emplace_back(std::move(line));
        }

        m_logBatch.clear();

        if (m_logHistory.size() > MAX_LOG_HISTORY + MAX_LOG_HISTORY / 4) {
            const auto excess = m_logHistory.size() - MAX_LOG_HISTORY;
            m_logHistory.erase(m_logHistory.begin(), m_logHistory.begin() + static_cast<int64_t>(excess));
        }
    }

    void Automation::ProcessScriptEvents() {
        SR_UTILS_NS::Vector<SR_UTILS_NS::JsonValue> events;
        {
            std::lock_guard lock(m_stateMutex);
            events.swap(m_scriptEvents);
        }

        for (auto&& params : events) {
            auto&& event = AutomationJson::MakeObject();
            event.Set("jsonrpc", AutomationJson::MakeString("2.0"));
            event.Set("method", AutomationJson::MakeString("event"));
            event.Set("params", params);
            const auto body = event.View().ToCompactJson();
            if (body.empty()) {
                continue;
            }

            for (auto&& client : m_clients) {
                if (client.isAuthorized && client.scriptEvents) {
                    m_server.Send(client.id, body);
                }
            }
        }
    }

    void Automation::ProcessDisconnected(Engine& engine) {
        for (const uint64_t clientId : m_disconnected) {
            for (uint64_t i = 0; i < m_pending.size(); ) {
                if (m_pending[i]->GetClient() != clientId) {
                    ++i;
                    continue;
                }

                delete m_pending[i];
                m_pending.erase(m_pending.begin() + static_cast<int64_t>(i));
            }

            for (uint64_t i = 0; i < m_clients.size(); ++i) {
                if (m_clients[i].id == clientId) {
                    RevertClient(engine, m_clients[i]);
                    m_clients.erase(m_clients.begin() + static_cast<int64_t>(i));
                    break;
                }
            }
        }

        m_disconnected.clear();
    }

    void Automation::RevertClient(Engine& engine, const AutomationClient& client) {
        auto&& input = SR_UTILS_NS::Input::Instance();
        for (auto&& key : client.heldKeys) {
            input.SetVirtualKey(key, false);
        }

        bool isPausedByOthers = false;
        bool isSpeedChangedByOthers = false;
        bool isTimeScaleChangedByOthers = false;
        bool isGraphicsSettingsChangedByOthers = false;
        bool isShaderMacrosChangedByOthers = false;
        for (auto&& other : m_clients) {
            if (other.id == client.id) {
                continue;
            }
            isPausedByOthers |= other.hasPaused;
            isSpeedChangedByOthers |= other.hasChangedSpeed;
            isTimeScaleChangedByOthers |= other.hasChangedTimeScale;
            isGraphicsSettingsChangedByOthers |= other.hasChangedGraphicsSettings;
            isShaderMacrosChangedByOthers |= other.hasChangedShaderMacros;
        }

        bool isReverted = !client.heldKeys.empty();

        if (client.hasPaused && !isPausedByOthers && m_isPauseOwned) {
            m_isPauseOwned = false;
            engine.ClearPausedFixedSteps();
            engine.SetPaused(false);
            isReverted = true;
        }

        if (client.hasChangedSpeed && !isSpeedChangedByOthers && m_hasSavedSpeed) {
            m_hasSavedSpeed = false;
            engine.SetSpeed(m_savedSpeed);
            isReverted = true;
        }

        if (client.hasChangedTimeScale && !isTimeScaleChangedByOthers && m_hasSavedTimeScale) {
            m_hasSavedTimeScale = false;
            SR_HTYPES_NS::GameClock::Instance().SetTimeScale(m_savedTimeScale);
            isReverted = true;
        }

        if (client.hasChangedGraphicsSettings && !isGraphicsSettingsChangedByOthers && m_savedGraphicsSettings.has_value()) {
            engine.SetGraphicsSettings(m_savedGraphicsSettings.value());
            m_savedGraphicsSettings.reset();
            isReverted = true;
        }

        if (client.hasChangedShaderMacros && !isShaderMacrosChangedByOthers && !m_savedShaderMacros.empty()) {
            if (auto&& pRenderContext = engine.GetRenderContext()) {
                for (auto&& [macro, isDefined] : m_savedShaderMacros) {
                    pRenderContext->SwitchMacro(macro, isDefined);
                }
                pRenderContext->ReloadShaders();
            }
            m_savedShaderMacros.clear();
            isReverted = true;
        }

        if (isReverted) {
            SR_LOG("Automation::RevertClient() : client {} disconnected, its keys and the pause, time, graphics settings and shader macro changes no other client holds are reverted", client.id);
        }
    }

    void Automation::TakePause(uint64_t client, Engine& engine) {
        if (!engine.IsPauseRequested()) {
            engine.SetPaused(true);
            m_isPauseOwned = true;
        }

        if (auto&& pClient = FindClient(client); pClient && m_isPauseOwned) {
            pClient->hasPaused = true;
        }
    }

    void Automation::Resume(Engine& engine) {
        engine.ClearPausedFixedSteps();
        engine.SetPaused(false);
        m_isPauseOwned = false;

        for (auto&& other : m_clients) {
            other.hasPaused = false;
        }
    }

    void Automation::ChangeSpeed(uint64_t client, Engine& engine, float_t speed) {
        if (!m_hasSavedSpeed) {
            m_hasSavedSpeed = true;
            m_savedSpeed = engine.GetSpeed();
        }

        if (auto&& pClient = FindClient(client)) {
            pClient->hasChangedSpeed = true;
        }

        engine.SetSpeed(speed);
    }

    void Automation::ChangeTimeScale(uint64_t client, float_t timeScale) {
        auto&& clock = SR_HTYPES_NS::GameClock::Instance();
        if (!m_hasSavedTimeScale) {
            m_hasSavedTimeScale = true;
            m_savedTimeScale = clock.GetTimeScale();
        }

        if (auto&& pClient = FindClient(client)) {
            pClient->hasChangedTimeScale = true;
        }

        clock.SetTimeScale(timeScale);
    }

    void Automation::ChangeGraphicsSettings(uint64_t client, Engine& engine, const SR_GRAPH_NS::ActiveGraphicsSettings& settings) {
        if (!m_savedGraphicsSettings.has_value()) {
            m_savedGraphicsSettings = engine.GetGraphicsSettings();
        }

        if (auto&& pClient = FindClient(client)) {
            pClient->hasChangedGraphicsSettings = true;
        }

        engine.SetGraphicsSettings(settings);
    }

    void Automation::ChangeShaderMacro(uint64_t client, Engine& engine, SR_UTILS_NS::StringAtom macro, bool isEnabled) {
        auto&& pRenderContext = engine.GetRenderContext();
        if (!pRenderContext) {
            return;
        }

        auto&& pSaved = m_savedShaderMacros.find_if([macro](auto&& saved) { return saved.first == macro; });
        if (pSaved == m_savedShaderMacros.end()) {
            m_savedShaderMacros.emplace_back(macro, pRenderContext->IsMacroDefined(macro));
        }

        if (auto&& pClient = FindClient(client)) {
            pClient->hasChangedShaderMacros = true;
        }

        if (pRenderContext->IsMacroDefined(macro) != isEnabled) {
            pRenderContext->SwitchMacro(macro, isEnabled);
            pRenderContext->ReloadShaders();
        }
    }

    void Automation::ProcessPending(Engine& engine) {
        for (uint64_t i = 0; i < m_pending.size(); ) {
            auto&& pCall = m_pending[i];

            if (pCall->IsExpired()) {
                pCall->Cancel("timeout", AutomationError::Timeout);
            }
            else {
                pCall->Poll(engine);
            }

            if (!pCall->IsFinished()) {
                ++i;
                continue;
            }

            Respond(*pCall);
            delete pCall;
            m_pending.erase(m_pending.begin() + static_cast<int64_t>(i));
        }
    }

    bool Automation::CancelCall(uint64_t client, const SR_UTILS_NS::JsonValueView& id) {
        for (auto&& pCall : m_pending) {
            if (pCall->GetClient() == client && pCall->GetState() == AutomationCallState::Pending && pCall->GetId().View().Equals(id)) {
                pCall->Cancel("cancelled by the client", AutomationError::Cancelled);
                return true;
            }
        }
        return false;
    }

    void Automation::HandleRequest(Engine& engine, const AutomationPacket& packet) {
        SR_TRACY_ZONE;

        const SR_UTILS_NS::JsonValue nullId;

        SR_UTILS_NS::JsonValue request;
        SR_UTILS_NS::String parseError;
        if (!request.TryParse(packet.body, parseError)) {
            RespondError(packet.client, nullId, AutomationError::ParseError, parseError);
            return;
        }

        auto&& view = request.View();
        auto&& idView = AutomationJson::Find(view, "id");
        const bool isNotification = !idView.IsValid();
        SR_UTILS_NS::JsonValue id = isNotification ? SR_UTILS_NS::JsonValue() : idView.Clone();

        auto&& methodView = AutomationJson::Find(view, "method");
        if (!methodView.IsValid() || methodView.GetKind() != SR_UTILS_NS::JsonValueKind::String) {
            if (!isNotification) {
                RespondError(packet.client, id, AutomationError::InvalidRequest, "missing method");
            }
            return;
        }

        const SR_UTILS_NS::String method(methodView.GetString());

        if (!GetOrCreateClient(packet.client).isAuthorized && method != "rpc.hello") {
            if (!isNotification) {
                RespondError(packet.client, id, AutomationError::Unauthorized, "call rpc.hello with the token from the discovery file first");
            }
            return;
        }

        auto&& pCommand = FindCommand(method);
        if (!pCommand) {
            if (!isNotification) {
                RespondError(packet.client, id, AutomationError::MethodNotFound, "unknown method '{}', see rpc.describe"_format(method));
            }
            return;
        }

        auto&& paramsView = AutomationJson::Find(view, "params");
        SR_UTILS_NS::JsonValue params = paramsView.IsValid() ? paramsView.Clone() : AutomationJson::MakeObject();

        auto&& pCall = new AutomationCall(packet.client, std::move(id), std::move(params));
        pCall->SetNotification(isNotification);
        pCommand->handler(*pCall, engine);

        if (pCall->GetState() == AutomationCallState::Running) {
            pCall->Fail("command did not complete the call", AutomationError::InternalError);
        }

        if (pCall->GetState() == AutomationCallState::Pending) {
            m_pending.emplace_back(pCall);
            return;
        }

        Respond(*pCall);
        delete pCall;
    }

    void Automation::Respond(const AutomationCall& call) {
        if (call.IsNotification()) {
            return;
        }

        auto&& response = AutomationJson::MakeObject();
        response.Set("jsonrpc", AutomationJson::MakeString("2.0"));
        response.Set("id", call.GetId());

        if (call.GetState() == AutomationCallState::Succeeded) {
            response.Set("result", call.GetResult());
        }
        else {
            auto&& error = AutomationJson::MakeObject();
            error.Set("code", AutomationJson::MakeInt(call.GetErrorCode()));
            error.Set("message", AutomationJson::MakeString(call.GetError()));
            response.Set("error", error);
        }

        SendJson(call.GetClient(), response, call.GetId());
    }

    void Automation::RespondError(uint64_t client, const SR_UTILS_NS::JsonValue& id, int64_t code, SR_UTILS_NS::StringView message) {
        auto&& error = AutomationJson::MakeObject();
        error.Set("code", AutomationJson::MakeInt(code));
        error.Set("message", AutomationJson::MakeString(message));

        auto&& response = AutomationJson::MakeObject();
        response.Set("jsonrpc", AutomationJson::MakeString("2.0"));
        response.Set("id", id);
        response.Set("error", error);

        SendJson(client, response, id);
    }

    void Automation::SendJson(uint64_t client, const SR_UTILS_NS::JsonValue& message, const SR_UTILS_NS::JsonValue& id) {
        auto body = message.View().ToCompactJson();
        if (body.empty()) {
            /// Клиент не должен остаться без ответа: id пришел от него и записывается всегда
            auto idText = id.View().ToCompactJson();
            body = R"({"jsonrpc":"2.0","id":)";
            body += idText.empty() ? SR_UTILS_NS::String("null") : idText;
            body += R"(,"error":{"code":-32603,"message":"the response cannot be written as JSON"}})";
        }
        m_server.Send(client, body);
    }

    void Automation::QueueScriptEvent(SR_UTILS_NS::JsonValue event) {
        std::lock_guard lock(m_stateMutex);
        m_scriptEvents.emplace_back(std::move(event));
    }

    AutomationClient& Automation::GetOrCreateClient(uint64_t id) {
        if (auto&& pClient = FindClient(id)) {
            return *pClient;
        }

        AutomationClient client;
        client.id = id;
        m_clients.emplace_back(client);
        return m_clients.back();
    }

    AutomationClient* Automation::FindClient(uint64_t id) {
        for (auto&& client : m_clients) {
            if (client.id == id) {
                return &client;
            }
        }
        return nullptr;
    }

    const AutomationCommand* Automation::FindCommand(SR_UTILS_NS::StringView name) const {
        for (auto&& command : m_commands) {
            if (command.name == name) {
                return &command;
            }
        }
        return nullptr;
    }

    bool Automation::Authorize(uint64_t client, SR_UTILS_NS::StringView token) {
        if (token.size() != m_token.size() || token != SR_UTILS_NS::StringView(m_token)) {
            return false;
        }

        GetOrCreateClient(client).isAuthorized = true;
        return true;
    }

    bool Automation::WriteDiscoveryFile(Engine& engine, const SR_UTILS_NS::Path& discoveryFile) {
        m_discoveryFile = discoveryFile;
        if (m_discoveryFile.empty()) {
            m_discoveryFile = SR_PLATFORM_NS::GetTempDirectory().Concat("SREngine-Automation").Concat("{}.json"_format(SR_PLATFORM_NS::GetCurrentProcessId()));
        }

        /// Path::CreateDirectories идет через VFS, а он не знает произвольных абсолютных путей
        const auto directory = m_discoveryFile.GetFolder();
        if (!SR_PLATFORM_NS::IsDirectoryExists(directory.ToStringView()) && !SR_PLATFORM_NS::CreateDirectories(directory.ToStringView())) {
            return false;
        }

        auto&& cli = SR_UTILS_NS::CLIManager::Instance();

        auto&& discovery = AutomationJson::MakeObject();
        discovery.Set("protocol", AutomationJson::MakeInt(PROTOCOL_VERSION));
        discovery.Set("pid", AutomationJson::MakeInt(SR_PLATFORM_NS::GetCurrentProcessId()));
        discovery.Set("port", AutomationJson::MakeInt(m_port));
        discovery.Set("token", AutomationJson::MakeString(m_token));
        discovery.Set("mode", AutomationJson::MakeString(engine.GetEditor() ? "editor" : "game"));
        discovery.Set("headless", AutomationJson::MakeBool(cli.IsHeadlessMode()));
        discovery.Set("project", AutomationJson::MakeString(cli.GetProjectPath() ? cli.GetProjectPath()->ToStringView() : SR_UTILS_NS::StringView()));

        const auto text = discovery.View().ToCompactJson();

        /// Клиент ждет появления файла: пишется во временный и переименовывается, чтобы он не прочитал половину
        const auto temporaryFile = m_discoveryFile.ToString() + ".tmp";
        {
            std::fstream stream;
            if (!SR_PLATFORM_NS::OpenFileStream(stream, temporaryFile, std::ios::out | std::ios::trunc | std::ios::binary)) {
                return false;
            }

            stream.write(text.data(), static_cast<std::streamsize>(text.size()));
            if (!stream.good()) {
                return false;
            }
        }

        return SR_PLATFORM_NS::ReplaceFileAtomic(temporaryFile, m_discoveryFile.ToStringView());
    }

    void Automation::RemoveDiscoveryFile() {
        if (m_discoveryFile.empty()) {
            return;
        }

        SR_MAYBE_UNUSED const bool isRemoved = SR_PLATFORM_NS::RemoveFile(m_discoveryFile.ToStringView());
        m_discoveryFile = SR_UTILS_NS::Path();
    }

    SR_UTILS_NS::Vector<SR_UTILS_NS::String> Automation::GetFlags() const {
        std::lock_guard lock(m_stateMutex);
        return m_flags;
    }

    void Automation::ClearFlags() {
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> flags;
        {
            std::lock_guard lock(m_stateMutex);
            flags.swap(m_flags);
        }

        for (auto&& flag : flags) {
            auto&& event = AutomationJson::MakeObject();
            event.Set("type", AutomationJson::MakeString("flag"));
            event.Set("name", AutomationJson::MakeString(flag));
            event.Set("value", AutomationJson::MakeBool(false));
            QueueScriptEvent(std::move(event));
        }
    }

    void Automation::SetFlag(SR_UTILS_NS::StringView name) {
        if (!m_isEnabled || name.empty()) {
            return;
        }

        {
            std::lock_guard lock(m_stateMutex);
            for (auto&& flag : m_flags) {
                if (flag == name) {
                    return;
                }
            }
            m_flags.emplace_back(name);
        }

        auto&& event = AutomationJson::MakeObject();
        event.Set("type", AutomationJson::MakeString("flag"));
        event.Set("name", AutomationJson::MakeString(name));
        event.Set("value", AutomationJson::MakeBool(true));
        QueueScriptEvent(std::move(event));
    }

    void Automation::ClearFlag(SR_UTILS_NS::StringView name) {
        if (!m_isEnabled) {
            return;
        }

        {
            std::lock_guard lock(m_stateMutex);
            bool isFound = false;
            for (uint64_t i = 0; i < m_flags.size(); ++i) {
                if (m_flags[i] == name) {
                    m_flags.erase(m_flags.begin() + static_cast<int64_t>(i));
                    isFound = true;
                    break;
                }
            }

            if (!isFound) {
                return;
            }
        }

        auto&& event = AutomationJson::MakeObject();
        event.Set("type", AutomationJson::MakeString("flag"));
        event.Set("name", AutomationJson::MakeString(name));
        event.Set("value", AutomationJson::MakeBool(false));
        QueueScriptEvent(std::move(event));
    }

    bool Automation::HasFlag(SR_UTILS_NS::StringView name) const {
        std::lock_guard lock(m_stateMutex);
        for (auto&& flag : m_flags) {
            if (flag == name) {
                return true;
            }
        }
        return false;
    }

    void Automation::SendEvent(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView data) {
        if (!m_isEnabled) {
            return;
        }

        auto&& event = AutomationJson::MakeObject();
        event.Set("type", AutomationJson::MakeString("script"));
        event.Set("name", AutomationJson::MakeString(name));
        event.Set("data", AutomationJson::MakeString(data));
        QueueScriptEvent(std::move(event));
    }

    uint64_t Automation::AddConsoleRequest(SR_UTILS_NS::StringView line) {
        std::lock_guard lock(m_stateMutex);

        ConsoleRequest request;
        request.id = m_nextConsoleRequest++;
        request.line = line;
        m_consoleRequests.emplace_back(std::move(request));

        return m_consoleRequests.back().id;
    }

    bool Automation::TakeConsoleResponse(uint64_t id, SR_UTILS_NS::String& output) {
        std::lock_guard lock(m_stateMutex);

        for (uint64_t i = 0; i < m_consoleRequests.size(); ++i) {
            if (m_consoleRequests[i].id != id) {
                continue;
            }

            if (!m_consoleRequests[i].isDone) {
                return false;
            }

            output = std::move(m_consoleRequests[i].output);
            m_consoleRequests.erase(m_consoleRequests.begin() + static_cast<int64_t>(i));
            return true;
        }

        return false;
    }

    void Automation::RemoveConsoleRequest(uint64_t id) {
        std::lock_guard lock(m_stateMutex);

        for (uint64_t i = 0; i < m_consoleRequests.size(); ++i) {
            if (m_consoleRequests[i].id == id) {
                m_consoleRequests.erase(m_consoleRequests.begin() + static_cast<int64_t>(i));
                return;
            }
        }
    }

    uint64_t Automation::TakeConsoleRequest() {
        std::lock_guard lock(m_stateMutex);

        for (auto&& request : m_consoleRequests) {
            if (!request.isTaken) {
                request.isTaken = true;
                return request.id;
            }
        }

        return 0;
    }

    SR_UTILS_NS::String Automation::GetConsoleRequest(uint64_t id) const {
        std::lock_guard lock(m_stateMutex);

        for (auto&& request : m_consoleRequests) {
            if (request.id == id) {
                return request.line;
            }
        }

        return {};
    }

    void Automation::RespondConsole(uint64_t id, SR_UTILS_NS::StringView output) {
        std::lock_guard lock(m_stateMutex);

        for (auto&& request : m_consoleRequests) {
            if (request.id == id) {
                request.output = output;
                request.isDone = true;
                return;
            }
        }
    }
}
