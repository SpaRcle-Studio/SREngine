//
// Created by Monika on 07.12.2026.
//

#ifndef SR_ENGINE_AUTOMATION_AUTOMATION_STATE_H
#define SR_ENGINE_AUTOMATION_AUTOMATION_STATE_H

#include <Engine/stdInclude.h>

#include <Utils/TaskManager/ThreadWorker.h>

namespace SR_CORE_NS {
    /// Выполняет команды Automation в потоке движка после обновления сцены (Configs/Threads.sras)
    class AutomationState : public SR_UTILS_NS::ThreadWorkerStateBase {
        SR_CLASS()
        using Super = SR_UTILS_NS::ThreadWorkerStateBase;
    public:
        SR_UTILS_NS::ThreadWorkerResult ExecuteImpl() override;

    };
}

#endif //SR_ENGINE_AUTOMATION_AUTOMATION_STATE_H
