//
// Created by Monika on 11.12.2026.
//

#ifndef SR_ENGINE_TESTS_LOCALIZATION_TESTS_H
#define SR_ENGINE_TESTS_LOCALIZATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Localization/MessageFormatter.h>
#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Тексты локализации: id из вложенных объектов, запасной язык, подстановки, формы ссылок, числа, множественное число
    /// и выбор по значению; разметка TextMesh: стили, метки и границы в графемах.
    class LocalizationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestMessages() const;
        SR_NODISCARD bool TestPlural() const;
        SR_NODISCARD bool TestRichText() const;

        SR_NODISCARD bool Check(const SR_UTILS_NS::Localization::LocalizationCatalog& catalog, SR_UTILS_NS::StringView pattern,
            std::span<const SR_UTILS_NS::Localization::MessageArgument> arguments, SR_UTILS_NS::StringView expected) const;

    };
}

#endif //SR_ENGINE_TESTS_LOCALIZATION_TESTS_H
