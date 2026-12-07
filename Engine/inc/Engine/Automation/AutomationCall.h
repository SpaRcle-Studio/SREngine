//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_CALL_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_CALL_H

#include <Engine/stdInclude.h>

#include <Utils/Serialization/JsonValue.h>

namespace SR_CORE_NS {
    class Engine;
    class AutomationCall;

    enum class AutomationCallState : uint8_t {
        Running, Pending, Succeeded, Failed
    };

    /// Коды ошибок JSON-RPC 2.0 и свои (-32000 и ниже)
    namespace AutomationError {
        static constexpr int64_t ParseError = -32700;
        static constexpr int64_t InvalidRequest = -32600;
        static constexpr int64_t MethodNotFound = -32601;
        static constexpr int64_t Failed = -32000;
        static constexpr int64_t Timeout = -32001;
        static constexpr int64_t Unauthorized = -32002;
        static constexpr int64_t Cancelled = -32800;
        static constexpr int64_t InternalError = -32603;
    }

    namespace AutomationJson {
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeObject();
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeArray();
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeString(SR_UTILS_NS::StringView value);
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeInt(int64_t value);
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeNumber(double_t value);
        SR_NODISCARD SR_UTILS_NS::JsonValue MakeBool(bool value);

        /// Поле объекта или невалидный вид, если view не объект или поля нет (без ошибок в логе)
        SR_NODISCARD SR_UTILS_NS::JsonValueView Find(const SR_UTILS_NS::JsonValueView& view, SR_UTILS_NS::StringView key);
    }

    struct AutomationCommand {
        SR_UTILS_NS::String name;
        SR_UTILS_NS::String description;
        /// Параметры для rpc.describe: "имя: тип - описание", через "; "
        SR_UTILS_NS::String params;
        SR_HTYPES_NS::Function<void(AutomationCall& call, Engine& engine)> handler;
    };

    /// Один запрос клиента. Обработчик команды завершает его сразу (Succeed/Fail) или откладывает (Wait):
    /// тогда poll вызывается каждый кадр в потоке движка, пока не завершит запрос или не истечет таймаут
    class AutomationCall : public SR_UTILS_NS::NonCopyable {
    public:
        AutomationCall(uint64_t client, SR_UTILS_NS::JsonValue id, SR_UTILS_NS::JsonValue params);
        ~AutomationCall() override;

        SR_NODISCARD bool HasParam(SR_UTILS_NS::StringView name) const;
        /// Невалидный вид, если параметра нет
        SR_NODISCARD SR_UTILS_NS::JsonValueView GetParam(SR_UTILS_NS::StringView name) const;
        SR_NODISCARD SR_UTILS_NS::String GetString(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView fallback = {}) const;
        SR_NODISCARD int64_t GetInt(SR_UTILS_NS::StringView name, int64_t fallback) const;
        SR_NODISCARD double_t GetNumber(SR_UTILS_NS::StringView name, double_t fallback) const;
        SR_NODISCARD bool GetBool(SR_UTILS_NS::StringView name, bool fallback) const;

        void Succeed();
        void Succeed(SR_UTILS_NS::JsonValue result);
        void Fail(SR_UTILS_NS::StringView message, int64_t code = AutomationError::Failed);
        /// Таймаут - параметр "timeout" в секундах, иначе defaultTimeout; 0 - без таймаута
        void Wait(SR_HTYPES_NS::Function<void(AutomationCall& call, Engine& engine)> poll, double_t defaultTimeout,
            SR_HTYPES_NS::Function<void()> cancel = {});

        /// Для ресурса, который отложенный вызов занимает не сразу
        void SetCancel(SR_HTYPES_NS::Function<void()> cancel) { m_cancel = std::move(cancel); }

        void Poll(Engine& engine);
        /// Завершает отложенный запрос ошибкой и вызывает cancel
        void Cancel(SR_UTILS_NS::StringView message, int64_t code);

        SR_NODISCARD bool IsExpired() const;
        SR_NODISCARD bool IsFinished() const { return m_state == AutomationCallState::Succeeded || m_state == AutomationCallState::Failed; }
        SR_NODISCARD AutomationCallState GetState() const { return m_state; }
        SR_NODISCARD uint64_t GetClient() const { return m_client; }
        SR_NODISCARD const SR_UTILS_NS::JsonValue& GetId() const { return m_id; }
        SR_NODISCARD const SR_UTILS_NS::JsonValue& GetResult() const { return m_result; }
        SR_NODISCARD const SR_UTILS_NS::String& GetError() const { return m_error; }
        SR_NODISCARD int64_t GetErrorCode() const { return m_errorCode; }
        /// Уведомление JSON-RPC (запрос без id): выполняется без ответа
        SR_NODISCARD bool IsNotification() const { return m_isNotification; }
        void SetNotification(bool isNotification) { m_isNotification = isNotification; }

    private:
        uint64_t m_client = 0;
        SR_UTILS_NS::JsonValue m_id;
        SR_UTILS_NS::JsonValue m_params;
        SR_UTILS_NS::JsonValue m_result;
        SR_UTILS_NS::String m_error;
        int64_t m_errorCode = 0;
        AutomationCallState m_state = AutomationCallState::Running;
        bool m_isNotification = false;

        SR_HTYPES_NS::Function<void(AutomationCall& call, Engine& engine)> m_poll;
        SR_HTYPES_NS::Function<void()> m_cancel;
        bool m_hasDeadline = false;
        std::chrono::steady_clock::time_point m_deadline;

    };
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_CALL_H
