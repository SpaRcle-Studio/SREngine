//
// Created by Monika on 02.12.2026.
//

#ifndef SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_NATIVE_API_BINDINGS_H
#define SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_NATIVE_API_BINDINGS_H

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBindings.h>

#include <Utils/Reflection/NativeApi.h>

namespace SR_SCRIPTING_NS {
    /// Регистрирует функции реестра NativeApi. Все они вызываются одним generic-обработчиком,
    /// аргументы передаются в thunk по адресам в памяти VM, без упаковки в Reflection::Value.
    class SR_SCRIPTING_DLL_API AngelScriptNativeApiBindings : public SR_UTILS_NS::NonCopyable {
    public:
        static constexpr uint32_t MaxParams = 16;
        static constexpr uint32_t TemporarySize = 16;

        enum class ArgumentAdapter : uint8_t {
            /// примитив по значению: адрес слота аргумента
            Value,
            /// объект или выходной примитив: адрес, переданный VM
            Reference,
            /// enum в скрипте int32/int64, нативное хранилище может быть уже
            Enum,
            /// StringAtom в скрипте представлен String
            StringAtom
        };

        enum class ResultAdapter : uint8_t {
            None,
            /// thunk пишет результат прямо в место возврата VM
            Direct,
            /// нативная константная ссылка возвращается в скрипт копией
            ReferenceCopy,
            /// изменяемая ссылка: адрес пишется в место возврата
            Reference,
            Enum,
            StringAtom
        };

        struct Binding {
            SR_UTILS_NS::Reflection::NativeFunction function;
            std::array<ArgumentAdapter, MaxParams> arguments = {};
            ResultAdapter result = ResultAdapter::None;
        };

    public:
        AngelScriptNativeApiBindings(asIScriptEngine* pEngine, AngelScriptBindings* pBindings);
        ~AngelScriptNativeApiBindings() override;

    public:
        /// функции выгружаемых C++ модулей игры не регистрируются: VM не может забыть их адреса
        static bool IsAvailable(const SR_UTILS_NS::Reflection::NativeFunction& function);
        static void Call(asIScriptGeneric* pCall);

        bool Register();

    private:
        struct Signature {
            SR_UTILS_NS::String declaration;
            SR_UTILS_NS::String scriptNamespace;
            SR_UTILS_NS::String name;
            std::array<int32_t, MaxParams> typeIds = {};
            asITypeInfo* pOwner = nullptr;
        };

        bool RegisterFunction(const SR_UTILS_NS::Reflection::NativeFunction& function);
        bool BuildArgument(const SR_UTILS_NS::Reflection::NativeParameter& param, Binding& binding, uint32_t index, Signature& signature) const;
        bool BuildResult(const SR_UTILS_NS::Reflection::NativeFunction& function, Binding& binding, SR_UTILS_NS::String& declaration) const;
        bool IsRegistered(const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature) const;
        bool HasNameConflict(const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature, const SR_UTILS_NS::String& ownerName) const;
        static bool IsSameSignature(asIScriptFunction* pFunction, const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature);
        static SR_UTILS_NS::String GetScriptName(const SR_UTILS_NS::Reflection::NativeFunction& function);
        static bool IsReservedWord(SR_UTILS_NS::StringView name);
        static SR_UTILS_NS::String GetDisplayName(const SR_UTILS_NS::Reflection::NativeFunction& function);

    private:
        asIScriptEngine* m_pEngine = nullptr;
        AngelScriptBindings* m_pBindings = nullptr;
        SR_UTILS_NS::Vector<Binding*> m_bindings;

    };
}

#endif // SR_ENGINE_ANGELSCRIPT_SUPPORT

#endif // SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_NATIVE_API_BINDINGS_H
