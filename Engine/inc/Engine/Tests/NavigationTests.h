//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_TESTS_NAVIGATION_TESTS_H
#define SR_ENGINE_TESTS_NAVIGATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Модуль Navigation: настройки проекта через фабрику кодогена, сетка тайлов создаётся и освобождается из Engine
    class NavigationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestSettings() const;
        SR_NODISCARD bool TestNavMesh() const;

    };
}

#endif //SR_ENGINE_TESTS_NAVIGATION_TESTS_H
