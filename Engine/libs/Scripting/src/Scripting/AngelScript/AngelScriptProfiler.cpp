//
// Created by Monika on 11.12.2026.
//

#include <Scripting/AngelScript/AngelScriptProfiler.h>

#include <Utils/Common/Features.h>
#include <Utils/Profile/TracyContext.h>

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT) && defined(SR_TRACY_ENABLE)
    #include <angelscript.h>
    #include <tracy/TracyC.h>
#endif

namespace SR_SCRIPTING_NS {
#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT) && defined(SR_TRACY_ENABLE)
    static constexpr asPWORD ProfilerUserData = 0x53525046;

    struct AngelScriptProfiler::SourceLocation {
        ___tracy_source_location_data data = { };
        SR_UTILS_NS::String function;
        SR_UTILS_NS::String file;
    };

    struct AngelScriptProfiler::Execution {
        std::array<asIScriptFunction*, MaxDepth> functions = { };
        std::array<TracyCZoneCtx, MaxDepth> zones = { };
        uint32_t depth = 0;
        asUINT nestCount = 0;
    };

    struct AngelScriptProfiler::ExecutionStack {
        std::array<Execution, MaxNesting> executions;
        uint32_t count = 0;
    };

    AngelScriptProfiler::~AngelScriptProfiler() {
        for (auto&& pLocation : m_locations) {
            delete pLocation;
        }
    }

    AngelScriptProfiler::ExecutionStack& AngelScriptProfiler::GetExecutionStack() {
        static SR_THREAD_LOCAL ExecutionStack stack;
        return stack;
    }

    bool AngelScriptProfiler::Begin(asIScriptContext* pContext) {
        if (!SR_TRACY_IS_PROFILER_CONNECTED) {
            return false;
        }

        if (m_isEnabled < 0) {
            m_isEnabled = SR_UTILS_NS::Features::Instance().Enabled("AngelScriptProfiler", true) ? 1 : 0;
        }

        auto&& stack = GetExecutionStack();
        if (m_isEnabled == 0 || stack.count >= MaxNesting) {
            return false;
        }

        auto&& execution = stack.executions[stack.count];
        execution.depth = 0;
        pContext->IsNested(&execution.nestCount);
        ++stack.count;

        pContext->SetLineCallback(asFUNCTION(AngelScriptProfiler::LineCallback), this, asCALL_CDECL);
        return true;
    }

    void AngelScriptProfiler::End(asIScriptContext* pContext) {
        auto&& stack = GetExecutionStack();
        if (stack.count == 0) {
            return;
        }

        auto&& execution = stack.executions[stack.count - 1];
        while (execution.depth > 0) {
            --execution.depth;
            ___tracy_emit_zone_end(execution.zones[execution.depth]);
        }
        --stack.count;

        pContext->ClearLineCallback();
    }

    void AngelScriptProfiler::LineCallback(asIScriptContext* pContext, void* pUser) {
        auto&& stack = GetExecutionStack();
        if (stack.count == 0) {
            return;
        }
        static_cast<AngelScriptProfiler*>(pUser)->OnLine(pContext, stack.executions[stack.count - 1]);
    }

    void AngelScriptProfiler::OnLine(asIScriptContext* pContext, Execution& execution) {
        /// Вложенный вызов (asIScriptContext::PushState: нативный код создаёт или копирует скриптовый объект) идёт внутри
        /// нативных зон, а о его конце контекст не сообщает: открытая здесь зона закрылась бы после них
        asUINT nestCount = 0;
        pContext->IsNested(&nestCount);
        if (nestCount > execution.nestCount) {
            return;
        }

        /// Уровни стека считаются от дна: у открытых зон тот же порядок, что у вызовов
        const uint32_t size = pContext->GetCallstackSize();

        uint32_t level = 0;
        while (level < execution.depth && level < size && execution.functions[level] == pContext->GetFunction(size - 1 - level)) {
            ++level;
        }

        while (execution.depth > level) {
            --execution.depth;
            ___tracy_emit_zone_end(execution.zones[execution.depth]);
        }

        for (; level < size && level < MaxDepth; ++level) {
            auto&& pFunction = pContext->GetFunction(size - 1 - level);
            if (!pFunction) {
                break;
            }

            execution.functions[level] = pFunction;
            execution.zones[level] = ___tracy_emit_zone_begin(&GetSourceLocation(pFunction)->data, 1);
            ++execution.depth;
        }
    }

    AngelScriptProfiler::SourceLocation* AngelScriptProfiler::GetSourceLocation(asIScriptFunction* pFunction) {
        if (auto&& pLocation = static_cast<SourceLocation*>(pFunction->GetUserData(ProfilerUserData))) {
            return pLocation;
        }

        std::lock_guard lock(m_mutex);

        if (auto&& pLocation = static_cast<SourceLocation*>(pFunction->GetUserData(ProfilerUserData))) {
            return pLocation;
        }

        auto&& pLocation = new SourceLocation();
        pLocation->function = pFunction->GetDeclaration(true, true, false);

        const char* pSection = nullptr;
        int32_t row = 0;
        pFunction->GetDeclaredAt(&pSection, &row, nullptr);
        pLocation->file = pSection ? pSection : "";

        pLocation->data.function = pLocation->function.c_str();
        pLocation->data.file = pLocation->file.c_str();
        pLocation->data.line = static_cast<uint32_t>(std::max(row, 0));

        pFunction->SetUserData(pLocation, ProfilerUserData);
        m_locations.emplace_back(pLocation);

        return pLocation;
    }
#else
    AngelScriptProfiler::~AngelScriptProfiler() = default;

    bool AngelScriptProfiler::Begin(asIScriptContext*) {
        return false;
    }

    void AngelScriptProfiler::End(asIScriptContext*) { }
#endif
}
