//
// Created by Monika on 02.12.2026.
//

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptNativeApiBindings.h>
#include <Scripting/AngelScript/AngelScriptBindingHelpers.h>
#include <Scripting/Base/ScriptSystem.h>

#include <Utils/Profile/TracyContext.h>

namespace SR_SCRIPTING_NS {
    AngelScriptNativeApiBindings::AngelScriptNativeApiBindings(asIScriptEngine* pEngine, AngelScriptBindings* pBindings)
        : SR_UTILS_NS::NonCopyable()
        , m_pEngine(pEngine)
        , m_pBindings(pBindings)
    { }

    AngelScriptNativeApiBindings::~AngelScriptNativeApiBindings() {
        for (auto&& pBinding : m_bindings) {
            delete pBinding;
        }
        m_bindings.clear();
    }

    bool AngelScriptNativeApiBindings::IsAvailable(const SR_UTILS_NS::Reflection::NativeFunction& function) {
        auto&& pCpp = ScriptSystem::Instance().GetCppSystem();
        return !pCpp || !pCpp->GetModuleManager()->IsRuntimeModule(function.moduleName);
    }

    bool AngelScriptNativeApiBindings::Register() {
        SR_TRACY_ZONE;

        bool success = true;
        SR_UTILS_NS::Reflection::ForEachNativeFunction([&](const SR_UTILS_NS::Reflection::NativeFunction& function) {
            if (success && IsAvailable(function)) {
                success = RegisterFunction(function);
            }
        });

        SR_LOG("AngelScriptNativeApiBindings::Register() : native functions registered: {}.", m_bindings.size());
        return success;
    }

    SR_UTILS_NS::String AngelScriptNativeApiBindings::GetDisplayName(const SR_UTILS_NS::Reflection::NativeFunction& function) {
        if (!function.pOwner) {
            return SR_UTILS_NS::String(function.pName);
        }
        return SR_UTILS_NS::String(function.pOwner->name.ToStringView()) + "::" + function.pName;
    }

    SR_UTILS_NS::String AngelScriptNativeApiBindings::GetScriptName(const SR_UTILS_NS::Reflection::NativeFunction& function) {
        /// для opEquals и opCmp VM сама пробует второй операнд, суффикс _r есть только у арифметики
        bool canReverse = false;
        const char* pName = function.pName;

        switch (function.nativeOperator) {
            case SR_UTILS_NS::Reflection::NativeOperator::None: break;
            case SR_UTILS_NS::Reflection::NativeOperator::Add: pName = "opAdd"; canReverse = true; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Subtract: pName = "opSub"; canReverse = true; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Multiply: pName = "opMul"; canReverse = true; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Divide: pName = "opDiv"; canReverse = true; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Modulo: pName = "opMod"; canReverse = true; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Negate: pName = "opNeg"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::AddAssign: pName = "opAddAssign"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::SubtractAssign: pName = "opSubAssign"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::MultiplyAssign: pName = "opMulAssign"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::DivideAssign: pName = "opDivAssign"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::ModuloAssign: pName = "opModAssign"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Equals: pName = "opEquals"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Compare: pName = "opCmp"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::Index: pName = "opIndex"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::ImplicitConversion: pName = "opImplConv"; break;
            case SR_UTILS_NS::Reflection::NativeOperator::ExplicitConversion: pName = "opConv"; break;
        }

        SR_UTILS_NS::String name(pName);
        if (function.isReversed && canReverse) {
            name += "_r";
        }

        return name;
    }

    bool AngelScriptNativeApiBindings::IsReservedWord(SR_UTILS_NS::StringView name) {
        static const SR_UTILS_NS::StringView reserved[] = {
            "and", "auto", "bool", "break", "case", "cast", "catch", "class", "const", "continue", "default", "do",
            "double", "else", "enum", "false", "float", "for", "funcdef", "if", "import", "in", "inout", "int",
            "int8", "int16", "int32", "int64", "interface", "is", "mixin", "namespace", "not", "null", "or", "out",
            "private", "protected", "return", "switch", "true", "try", "typedef", "uint", "uint8", "uint16", "uint32",
            "uint64", "void", "while", "xor"
        };

        for (auto&& word : reserved) {
            if (word == name) {
                return true;
            }
        }

        return false;
    }

    bool AngelScriptNativeApiBindings::BuildArgument(const SR_UTILS_NS::Reflection::NativeParameter& param, Binding& binding, uint32_t index, Signature& signature) const {
        auto&& info = *param.pTypeInfo;
        SR_UTILS_NS::String typeName;
        SR_UTILS_NS::String declaration;

        if (info.IsArithmetic() || info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            typeName = m_pBindings->Declaration(info);
            declaration = param.IsOutput() ? typeName + " &inout" : typeName;

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                binding.arguments[index] = ArgumentAdapter::Enum;
            }
            else {
                binding.arguments[index] = param.IsOutput() ? ArgumentAdapter::Reference : ArgumentAdapter::Value;
            }
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
            if (param.IsOutput()) {
                return false;
            }
            typeName = "String";
            declaration = "const String &in";
            binding.arguments[index] = ArgumentAdapter::StringAtom;
        }
        else {
            /// без преобразования передаются только типы, чье скриптовое хранилище совпадает с нативным
            auto&& pType = m_pBindings->FindType(info);
            if (!pType || !pType->IsValue() || pType->pTypeInfo != &info || pType->scriptTypeId == 0) {
                return false;
            }
            if (param.IsOutput() && AngelScriptBindingHelpers::HasBorrowedView(info)) {
                return false;
            }
            typeName = pType->name;
            declaration = param.IsOutput() ? typeName + " &inout" : "const " + typeName + " &in";
            binding.arguments[index] = ArgumentAdapter::Reference;
        }

        if (typeName.empty()) {
            return false;
        }

        signature.typeIds[index] = m_pEngine->GetTypeIdByDecl(typeName.c_str());
        if (signature.typeIds[index] < 0) {
            return false;
        }

        if (index > 0) {
            signature.declaration += ", ";
        }

        signature.declaration += declaration;

        /// имя параметра в декларации необязательно, а совпадение с ключевым словом скрипта ломает регистрацию
        if (param.pName && !IsReservedWord(param.pName)) {
            signature.declaration += " ";
            signature.declaration += param.pName;
        }

        if (param.pDefault) {
            signature.declaration += " = ";
            signature.declaration += param.pDefault;
        }

        return true;
    }

    bool AngelScriptNativeApiBindings::BuildResult(const SR_UTILS_NS::Reflection::NativeFunction& function, Binding& binding, SR_UTILS_NS::String& declaration) const {
        if (!function.pReturnType || function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Constructor) {
            declaration = "void";
            binding.result = ResultAdapter::None;
            return true;
        }

        auto&& info = *function.pReturnType;
        const bool mutableReference = function.returnsReference && !function.returnIsConst;

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            if (mutableReference) {
                return false;
            }
            declaration = m_pBindings->Declaration(info);
            binding.result = ResultAdapter::Enum;
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
            if (mutableReference) {
                return false;
            }
            declaration = "String";
            binding.result = ResultAdapter::StringAtom;
        }
        else if (info.IsArithmetic()) {
            declaration = m_pBindings->Declaration(info);
        }
        else {
            auto&& pType = m_pBindings->FindType(info);
            if (!pType || !pType->IsValue() || pType->pTypeInfo != &info || pType->scriptTypeId == 0) {
                return false;
            }
            declaration = pType->name;
        }

        if (info.IsArithmetic() || (info.kind != SR_UTILS_NS::Reflection::TypeKind::Enum && info.kind != SR_UTILS_NS::Reflection::TypeKind::StringAtom)) {
            if (mutableReference) {
                declaration += "&";
                binding.result = ResultAdapter::Reference;
            }
            else {
                binding.result = function.returnsReference ? ResultAdapter::ReferenceCopy : ResultAdapter::Direct;
            }
        }

        return !declaration.empty();
    }

    bool AngelScriptNativeApiBindings::IsSameSignature(asIScriptFunction* pFunction, const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature) {
        if (!pFunction || pFunction->GetParamCount() != function.paramsCount) {
            return false;
        }

        if (function.kind != SR_UTILS_NS::Reflection::NativeFunctionKind::Constructor && SR_UTILS_NS::StringView(pFunction->GetName()) != signature.name.ToStringView()) {
            return false;
        }

        if (function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Method && pFunction->IsReadOnly() != function.isConst) {
            return false;
        }

        for (uint32_t i = 0; i < function.paramsCount; ++i) {
            int32_t typeId = 0;
            pFunction->GetParam(i, &typeId);
            if (typeId != signature.typeIds[i]) {
                return false;
            }
        }

        return true;
    }

    bool AngelScriptNativeApiBindings::IsRegistered(const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature) const {
        switch (function.kind) {
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Constructor: {
                for (uint32_t i = 0; i < signature.pOwner->GetBehaviourCount(); ++i) {
                    asEBehaviours behaviour = asBEHAVE_CONSTRUCT;
                    auto&& pFunction = signature.pOwner->GetBehaviourByIndex(i, &behaviour);
                    if (behaviour == asBEHAVE_CONSTRUCT && IsSameSignature(pFunction, function, signature)) {
                        return true;
                    }
                }
                return false;
            }
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Method: {
                for (uint32_t i = 0; i < signature.pOwner->GetMethodCount(); ++i) {
                    if (IsSameSignature(signature.pOwner->GetMethodByIndex(i), function, signature)) {
                        return true;
                    }
                }
                return false;
            }
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Function: {
                for (uint32_t i = 0; i < m_pEngine->GetGlobalFunctionCount(); ++i) {
                    auto&& pFunction = m_pEngine->GetGlobalFunctionByIndex(i);
                    const SR_UTILS_NS::StringView scriptNamespace = pFunction->GetNamespace() ? pFunction->GetNamespace() : "";
                    if (scriptNamespace == signature.scriptNamespace.ToStringView() && IsSameSignature(pFunction, function, signature)) {
                        return true;
                    }
                }
                return false;
            }
        }

        return false;
    }

    bool AngelScriptNativeApiBindings::HasNameConflict(const SR_UTILS_NS::Reflection::NativeFunction& function, const Signature& signature, const SR_UTILS_NS::String& ownerName) const {
        /// VM запрещает методу типа совпадать по имени с функцией пространства имен, названного как тип,
        /// независимо от сигнатуры; проверяется в обе стороны, чтобы результат не зависел от порядка регистрации
        if (function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Method) {
            for (uint32_t i = 0; i < m_pEngine->GetGlobalFunctionCount(); ++i) {
                auto&& pFunction = m_pEngine->GetGlobalFunctionByIndex(i);
                const SR_UTILS_NS::StringView scriptNamespace = pFunction->GetNamespace() ? pFunction->GetNamespace() : "";
                if (scriptNamespace == ownerName.ToStringView() && SR_UTILS_NS::StringView(pFunction->GetName()) == signature.name.ToStringView()) {
                    return true;
                }
            }
            return false;
        }

        if (function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Function && !signature.scriptNamespace.empty()) {
            auto&& pType = m_pEngine->GetTypeInfoByName(signature.scriptNamespace.c_str());
            if (!pType) {
                return false;
            }
            for (uint32_t i = 0; i < pType->GetMethodCount(); ++i) {
                if (SR_UTILS_NS::StringView(pType->GetMethodByIndex(i)->GetName()) == signature.name.ToStringView()) {
                    return true;
                }
            }
        }

        return false;
    }

    bool AngelScriptNativeApiBindings::RegisterFunction(const SR_UTILS_NS::Reflection::NativeFunction& function) {
        if (function.paramsCount > MaxParams) {
            SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : too many parameters: {}", GetDisplayName(function));
            return true;
        }

        Binding binding;
        binding.function = function;

        Signature signature;
        signature.name = GetScriptName(function);

        SR_UTILS_NS::String ownerName;

        if (function.kind != SR_UTILS_NS::Reflection::NativeFunctionKind::Function) {
            auto&& pOwner = function.pOwner ? m_pBindings->FindType(*function.pOwner) : nullptr;
            if (!pOwner || !pOwner->IsValue() || pOwner->pTypeInfo != function.pOwner || pOwner->scriptTypeId == 0) {
                SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : owner is not a script value type: {}", GetDisplayName(function));
                return true;
            }
            ownerName = pOwner->name;
            signature.pOwner = m_pEngine->GetTypeInfoById(pOwner->scriptTypeId);
        }
        else if (function.pNamespace) {
            signature.scriptNamespace = function.pNamespace;
        }
        else if (function.pOwner) {
            auto&& pOwner = m_pBindings->FindType(*function.pOwner);
            if (!pOwner) {
                SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : owner is not a script type: {}", GetDisplayName(function));
                return true;
            }
            signature.scriptNamespace = pOwner->name;
        }

        SR_UTILS_NS::String result;
        if (!BuildResult(function, binding, result)) {
            SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : unsupported return type: {}", GetDisplayName(function));
            return true;
        }

        for (uint32_t i = 0; i < function.paramsCount; ++i) {
            if (!BuildArgument(function.pParams[i], binding, i, signature)) {
                SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : unsupported parameter {}: {}", i, GetDisplayName(function));
                return true;
            }
        }

        SR_UTILS_NS::String declaration;
        if (function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Constructor) {
            declaration = "void f(" + signature.declaration + ")";
        }
        else {
            declaration = result + " " + signature.name + "(" + signature.declaration + ")";
            if (function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Method && function.isConst) {
                declaration += " const";
            }
        }

        if (IsRegistered(function, signature)) {
            SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : signature is already registered: {}", declaration);
            return true;
        }

        if (HasNameConflict(function, signature, ownerName.empty() ? signature.scriptNamespace : ownerName)) {
            SR_WARN("AngelScriptNativeApiBindings::RegisterFunction() : the name conflicts with a method or a function of the type namespace: {} ({})", declaration, GetDisplayName(function));
            return true;
        }

        auto&& pBinding = m_bindings.emplace_back(new Binding(binding));
        int32_t code = 0;

        switch (function.kind) {
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Constructor:
                code = m_pEngine->RegisterObjectBehaviour(ownerName.c_str(), asBEHAVE_CONSTRUCT, declaration.c_str(), asFUNCTION(Call), asCALL_GENERIC, pBinding);
                break;
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Method:
                code = m_pEngine->RegisterObjectMethod(ownerName.c_str(), declaration.c_str(), asFUNCTION(Call), asCALL_GENERIC, pBinding);
                break;
            case SR_UTILS_NS::Reflection::NativeFunctionKind::Function:
                code = m_pEngine->SetDefaultNamespace(signature.scriptNamespace.c_str());
                if (code >= 0) {
                    code = m_pEngine->RegisterGlobalFunction(declaration.c_str(), asFUNCTION(Call), asCALL_GENERIC, pBinding);
                }
                m_pEngine->SetDefaultNamespace("");
                break;
        }

        if (code < 0) {
            SR_ERROR("AngelScriptNativeApiBindings::RegisterFunction() : AngelScript registration failed ({}): {} ({})", code, declaration, GetDisplayName(function));
            return false;
        }

        return true;
    }

    void AngelScriptNativeApiBindings::Call(asIScriptGeneric* pCall) {
        auto&& pBinding = static_cast<const Binding*>(pCall->GetAuxiliary());
        auto&& function = pBinding->function;

        static_assert(sizeof(SR_UTILS_NS::StringAtom) <= TemporarySize);

        void* pArguments[MaxParams];
        alignas(std::max_align_t) std::byte temporary[MaxParams][TemporarySize];

        for (uint32_t i = 0; i < function.paramsCount; ++i) {
            auto&& param = function.pParams[i];

            switch (pBinding->arguments[i]) {
                case ArgumentAdapter::Value:
                    pArguments[i] = pCall->GetAddressOfArg(i);
                    break;
                case ArgumentAdapter::Reference:
                    pArguments[i] = pCall->GetArgAddress(i);
                    break;
                case ArgumentAdapter::Enum: {
                    auto&& pSource = param.IsOutput() ? pCall->GetArgAddress(i) : pCall->GetAddressOfArg(i);
                    if (!AngelScriptBindingHelpers::ReadEnum(*param.pTypeInfo, pSource, temporary[i])) {
                        AngelScriptBindingHelpers::Exception("Unregistered engine enum");
                        return;
                    }
                    pArguments[i] = temporary[i];
                    break;
                }
                case ArgumentAdapter::StringAtom:
                    pArguments[i] = new (temporary[i]) SR_UTILS_NS::StringAtom(*static_cast<const SR_UTILS_NS::String*>(pCall->GetArgAddress(i)));
                    break;
            }
        }

        auto&& pSelf = function.kind == SR_UTILS_NS::Reflection::NativeFunctionKind::Function ? nullptr : pCall->GetObject();
        auto&& pReturn = pCall->GetAddressOfReturnLocation();

        switch (pBinding->result) {
            case ResultAdapter::None:
                function.pThunk(pSelf, pArguments, nullptr);
                break;
            case ResultAdapter::Direct:
            case ResultAdapter::Reference:
                function.pThunk(pSelf, pArguments, pReturn);
                break;
            case ResultAdapter::ReferenceCopy: {
                const void* pSource = nullptr;
                function.pThunk(pSelf, pArguments, &pSource);
                if (function.pReturnType->IsArithmetic()) {
                    memcpy(pReturn, pSource, function.pReturnType->GetScalarSize());
                }
                else {
                    function.pReturnType->CopyConstructAt(pReturn, pSource);
                }
                break;
            }
            case ResultAdapter::Enum: {
                alignas(std::max_align_t) std::byte native[TemporarySize];
                const void* pSource = native;
                function.pThunk(pSelf, pArguments, function.returnsReference ? static_cast<void*>(&pSource) : static_cast<void*>(native));
                if (!AngelScriptBindingHelpers::WriteEnum(*function.pReturnType, pSource, pReturn)) {
                    AngelScriptBindingHelpers::Exception("Unregistered engine enum");
                }
                break;
            }
            case ResultAdapter::StringAtom: {
                alignas(std::max_align_t) std::byte native[TemporarySize];
                if (function.returnsReference) {
                    const void* pSource = nullptr;
                    function.pThunk(pSelf, pArguments, &pSource);
                    new (pReturn) SR_UTILS_NS::String(*static_cast<const SR_UTILS_NS::StringAtom*>(pSource));
                }
                else {
                    function.pThunk(pSelf, pArguments, native);
                    auto&& pAtom = reinterpret_cast<SR_UTILS_NS::StringAtom*>(native);
                    new (pReturn) SR_UTILS_NS::String(*pAtom);
                    pAtom->~StringAtom();
                }
                break;
            }
        }

        if (auto&& pError = SR_UTILS_NS::Reflection::ConsumeNativeError()) {
            AngelScriptBindingHelpers::Exception(pError);
        }

        for (uint32_t i = 0; i < function.paramsCount; ++i) {
            auto&& param = function.pParams[i];

            if (pBinding->arguments[i] == ArgumentAdapter::Enum && param.IsOutput()) {
                AngelScriptBindingHelpers::WriteEnum(*param.pTypeInfo, temporary[i], pCall->GetArgAddress(i));
            }
            else if (pBinding->arguments[i] == ArgumentAdapter::StringAtom) {
                static_cast<SR_UTILS_NS::StringAtom*>(pArguments[i])->~StringAtom();
            }
        }
    }
}

#endif // SR_ENGINE_ANGELSCRIPT_SUPPORT
