//
// Created by Monika on 17.12.2026.
//

#ifndef SR_ENGINE_TESTS_MOD_TESTS_H
#define SR_ENGINE_TESTS_MOD_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Mods/ModInfo.h>
#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Моды: версии и условия, порядок загрузки (зависимости, приоритет, конфликты, циклы), сложение JSON по слоям,
    /// дополняющие точки монтирования VFS (чтение, запись, перечисление, скрытые папки).
    class ModTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestVersions() const;
        SR_NODISCARD bool TestOrder() const;
        SR_NODISCARD bool TestMerge() const;
        SR_NODISCARD bool TestLayers() const;

        SR_NODISCARD static SR_UTILS_NS::ModInfo MakeMod(SR_UTILS_NS::StringView id, SR_UTILS_NS::StringView fields);
        SR_NODISCARD static SR_UTILS_NS::String Describe(const SR_UTILS_NS::Vector<SR_UTILS_NS::ModInfo>& mods);
        SR_NODISCARD static bool Check(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView value, SR_UTILS_NS::StringView expected);

    };
}

#endif //SR_ENGINE_TESTS_MOD_TESTS_H
