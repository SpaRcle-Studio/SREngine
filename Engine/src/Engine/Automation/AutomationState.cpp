//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationState.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Utils/Common/StoreUtils.h>

#include <Codegen/AutomationState.generated.hpp>

namespace SR_CORE_NS {
    SR_UTILS_NS::ThreadWorkerResult AutomationState::ExecuteImpl() {
        SR_TRACY_ZONE;

        auto&& automation = Automation::Instance();
        if (!automation.IsEnabled()) {
            return SR_UTILS_NS::ThreadWorkerResult::Success;
        }

        auto&& pEngine = static_cast<Engine*>(SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine", nullptr));
        if (!pEngine) {
            return SR_UTILS_NS::ThreadWorkerResult::Success;
        }

        automation.Update(*pEngine);

        return SR_UTILS_NS::ThreadWorkerResult::Success;
    }
}
