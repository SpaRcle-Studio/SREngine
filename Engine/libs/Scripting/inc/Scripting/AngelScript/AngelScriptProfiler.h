//
// Created by Monika on 11.12.2026.
//

#ifndef SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_PROFILER_H
#define SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_PROFILER_H

#include <Scripting/stdInclude.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Types/Vector.h>

class asIScriptContext;
class asIScriptFunction;

namespace SR_SCRIPTING_NS {
    /// Зоны Tracy для функций скриптов, пока Tracy подключен (флаг AngelScriptProfiler в Features).
    /// Построчный callback контекста сверяет его стек вызовов с открытыми зонами, поэтому зона функции закрывается
    /// на следующей строке вызывающей: нативный вызов в той же строке после возврата попадает в зону вернувшейся.
    /// Вложенные вызовы того же контекста (PushState) своих зон не получают, их время - в зоне вызвавшей функции.
    /// Отладчик тоже ставит построчный callback — при активном отладчике профайлер не включать
    class AngelScriptProfiler : public SR_UTILS_NS::NonCopyable {
    public:
        AngelScriptProfiler() = default;
        ~AngelScriptProfiler() override;

    public:
        /// true - контекст профилируется, после его выполнения обязателен End
        bool Begin(asIScriptContext* pContext);
        void End(asIScriptContext* pContext);

    private:
        struct SourceLocation;
        struct Execution;
        struct ExecutionStack;

        static constexpr uint32_t MaxDepth = 64;
        static constexpr uint32_t MaxNesting = 16;

        SR_NODISCARD static ExecutionStack& GetExecutionStack();
        static void LineCallback(asIScriptContext* pContext, void* pUser);

        void OnLine(asIScriptContext* pContext, Execution& execution);
        SR_NODISCARD SourceLocation* GetSourceLocation(asIScriptFunction* pFunction);

    private:
        std::mutex m_mutex;
        /// Tracy читает место зоны по указателю до конца захвата: освобождаются только вместе с профайлером
        SR_UTILS_NS::Vector<SourceLocation*> m_locations;
        int8_t m_isEnabled = -1;

    };
}

#endif //SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_PROFILER_H
