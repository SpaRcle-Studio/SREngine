//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_TESTS_FLUX_TESTS_H
#define SR_ENGINE_TESTS_FLUX_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Flux/Graph/FluxGraph.h>
#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Компиляция .flux движка со сравнением IR с эталоном в ModuleTests/Flux/Expected, исполнение синтетических графов.
    class FluxTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestCompileReference() const;
        SR_NODISCARD bool TestForLoop() const;
        SR_NODISCARD bool TestBranch() const;

        SR_NODISCARD static uint32_t AddNode(SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type, SR_UTILS_NS::StringAtom name);
        SR_NODISCARD static uint32_t AddConstant(SR_FLUX_NS::FluxGraph& graph, const SR_UTILS_NS::Reflection::Value& value);
        SR_NODISCARD static uint32_t AddEvaluate(SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom object, SR_UTILS_NS::StringAtom function);
        static void Link(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin);
        /// Компилирует граф, исполняет событие Start до завершения и возвращает значение переменной
        SR_NODISCARD static SR_UTILS_NS::Reflection::Value RunStart(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable);

    };
}

#endif //SR_ENGINE_TESTS_FLUX_TESTS_H
