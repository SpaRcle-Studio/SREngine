//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCall.h>

namespace SR_CORE_NS {
    namespace AutomationJson {
        SR_UTILS_NS::JsonValue MakeObject() {
            SR_UTILS_NS::JsonValue value;
            value.MakeObject();
            return value;
        }

        SR_UTILS_NS::JsonValue MakeArray() {
            SR_UTILS_NS::JsonValue value;
            value.MakeArray();
            return value;
        }

        SR_UTILS_NS::JsonValue MakeString(SR_UTILS_NS::StringView value) {
            SR_UTILS_NS::JsonValue json;
            json.SetString(value);
            return json;
        }

        SR_UTILS_NS::JsonValue MakeInt(int64_t value) {
            SR_UTILS_NS::JsonValue json;
            json.SetInt(value);
            return json;
        }

        SR_UTILS_NS::JsonValue MakeNumber(double_t value) {
            SR_UTILS_NS::JsonValue json;
            json.SetNumber(value);
            return json;
        }

        SR_UTILS_NS::JsonValue MakeBool(bool value) {
            SR_UTILS_NS::JsonValue json;
            json.SetBool(value);
            return json;
        }

        SR_UTILS_NS::JsonValueView Find(const SR_UTILS_NS::JsonValueView& view, SR_UTILS_NS::StringView key) {
            if (!view.IsValid() || view.GetKind() != SR_UTILS_NS::JsonValueKind::Object || !view.Has(key)) {
                return {};
            }
            return view.Get(key);
        }
    }

    AutomationCall::AutomationCall(uint64_t client, SR_UTILS_NS::JsonValue id, SR_UTILS_NS::JsonValue params)
        : m_client(client)
        , m_id(std::move(id))
        , m_params(std::move(params))
    { }

    AutomationCall::~AutomationCall() {
        if (m_state == AutomationCallState::Pending && m_cancel) {
            m_cancel();
        }
    }

    SR_UTILS_NS::JsonValueView AutomationCall::GetParam(SR_UTILS_NS::StringView name) const {
        return AutomationJson::Find(m_params.View(), name);
    }

    bool AutomationCall::HasParam(SR_UTILS_NS::StringView name) const {
        auto&& value = GetParam(name);
        return value.IsValid() && !value.IsNull();
    }

    SR_UTILS_NS::String AutomationCall::GetString(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView fallback) const {
        auto&& value = GetParam(name);
        if (!value.IsValid() || value.GetKind() != SR_UTILS_NS::JsonValueKind::String) {
            return SR_UTILS_NS::String(fallback);
        }
        return SR_UTILS_NS::String(value.GetString());
    }

    int64_t AutomationCall::GetInt(SR_UTILS_NS::StringView name, int64_t fallback) const {
        auto&& value = GetParam(name);
        if (!value.IsValid()) {
            return fallback;
        }

        switch (value.GetKind()) {
            case SR_UTILS_NS::JsonValueKind::Integer:
                return value.GetInt();
            case SR_UTILS_NS::JsonValueKind::Number:
                return static_cast<int64_t>(value.GetNumber());
            default:
                return fallback;
        }
    }

    double_t AutomationCall::GetNumber(SR_UTILS_NS::StringView name, double_t fallback) const {
        auto&& value = GetParam(name);
        if (!value.IsValid()) {
            return fallback;
        }

        switch (value.GetKind()) {
            case SR_UTILS_NS::JsonValueKind::Integer:
                return static_cast<double_t>(value.GetInt());
            case SR_UTILS_NS::JsonValueKind::Number:
                return value.GetNumber();
            default:
                return fallback;
        }
    }

    bool AutomationCall::GetBool(SR_UTILS_NS::StringView name, bool fallback) const {
        auto&& value = GetParam(name);
        if (!value.IsValid() || value.GetKind() != SR_UTILS_NS::JsonValueKind::Boolean) {
            return fallback;
        }
        return value.GetBool();
    }

    void AutomationCall::Succeed() {
        Succeed(AutomationJson::MakeObject());
    }

    void AutomationCall::Succeed(SR_UTILS_NS::JsonValue result) {
        m_result = std::move(result);
        m_state = AutomationCallState::Succeeded;
    }

    void AutomationCall::Fail(SR_UTILS_NS::StringView message, int64_t code) {
        m_error = message;
        m_errorCode = code;
        m_state = AutomationCallState::Failed;
    }

    void AutomationCall::Wait(SR_HTYPES_NS::Function<void(AutomationCall& call, Engine& engine)> poll, double_t defaultTimeout,
        SR_HTYPES_NS::Function<void()> cancel)
    {
        m_poll = std::move(poll);
        m_cancel = std::move(cancel);
        m_state = AutomationCallState::Pending;

        const double_t timeout = GetNumber("timeout", defaultTimeout);
        m_hasDeadline = timeout > 0.0;
        if (m_hasDeadline) {
            m_deadline = std::chrono::steady_clock::now()
                + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double_t>(timeout));
        }
    }

    void AutomationCall::Poll(Engine& engine) {
        if (m_state == AutomationCallState::Pending && m_poll) {
            m_poll(*this, engine);
        }
    }

    void AutomationCall::Cancel(SR_UTILS_NS::StringView message, int64_t code) {
        if (m_state != AutomationCallState::Pending) {
            return;
        }

        Fail(message, code);

        if (m_cancel) {
            m_cancel();
        }
    }

    bool AutomationCall::IsExpired() const {
        return m_state == AutomationCallState::Pending && m_hasDeadline && std::chrono::steady_clock::now() >= m_deadline;
    }
}
