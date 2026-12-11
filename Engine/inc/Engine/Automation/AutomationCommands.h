//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H

#include <Engine/stdInclude.h>

namespace SR_CORE_NS {
    class Automation;
}

namespace SR_CORE_NS::AutomationCommands {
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
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_COMMANDS_H
