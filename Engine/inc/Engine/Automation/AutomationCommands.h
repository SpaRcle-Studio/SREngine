//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H

#include <Engine/stdInclude.h>

#include <Utils/Serialization/JsonValue.h>

namespace SR_CORE_NS {
    class Automation;
}

namespace SR_UTILS_NS::Reflection {
    class Value;
}

namespace SR_CORE_NS::AutomationCommands {
    /// value - простой вид (как отдает property.get), raw - формат сериализации движка
    void SetValueJson(SR_UTILS_NS::JsonValue& target, const SR_UTILS_NS::Reflection::Value& value);
    /// plain (простой вид, у структуры можно передать часть полей) или raw записывается в value; пустая строка - успех
    SR_NODISCARD SR_UTILS_NS::String ApplyJson(const SR_UTILS_NS::JsonValueView& plain, const SR_UTILS_NS::JsonValueView& raw,
        SR_UTILS_NS::Reflection::Value& value);

    void RegisterAll(Automation& automation);

    /// rpc.*, engine.*, events.subscribe
    void RegisterCore(Automation& automation);
    void RegisterLog(Automation& automation);
    /// wait.*, flags.*
    void RegisterWait(Automation& automation);
    void RegisterTime(Automation& automation);
    void RegisterConsole(Automation& automation);
    void RegisterCapture(Automation& automation);
    /// scene.*, object.*, property.*, method.*
    void RegisterScene(Automation& automation);
    void RegisterInput(Automation& automation);
    void RegisterAudio(Automation& automation);
    void RegisterEditor(Automation& automation);
    /// render.* - настройки графики и макросы шейдеров
    void RegisterRender(Automation& automation);
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H
