//
// Created by Monika on 21.12.2026.
//

#ifndef SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_PREDEFINED_H
#define SR_ENGINE_SCRIPTING_ANGEL_SCRIPT_PREDEFINED_H

#include <Scripting/stdInclude.h>

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

class asIScriptEngine;

namespace SR_SCRIPTING_NS {
    class AngelScriptBindings;
}

namespace SR_SCRIPTING_NS::AngelScriptPredefined {
    /// Объявление базового класса поведений, которое добавляется в каждый модуль скриптов
    SR_NODISCARD SR_UTILS_NS::String BuildBehaviourDeclaration();
    /// Текст as.predefined: всё API, зарегистрированное в движке, и объявление базового класса поведений
    SR_NODISCARD SR_UTILS_NS::String Build(asIScriptEngine* pEngine, const AngelScriptBindings& bindings, const SR_UTILS_NS::String& behaviourDeclaration);
    /// Регистрирует API во временном движке, без рантайма скриптов и ресурсов; пустая строка - регистрация не удалась
    SR_NODISCARD SR_SCRIPTING_DLL_API SR_UTILS_NS::String BuildStandalone();
}

#endif

#endif
