//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_TESTS_FLUX_TESTS_H
#define SR_ENGINE_TESTS_FLUX_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Flux/Graph/FluxGraph.h>
#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Нативный узел домена Animation для проверки схемы пинов, настроек и палитры редактора
    /// @category(Tests)
    class FluxTestNativeNode : public SR_FLUX_NS::FluxNativeNode {
        SR_CLASS()
        using Super = SR_FLUX_NS::FluxNativeNode;
    public:
        SR_NODISCARD SR_UTILS_NS::StringAtom GetTitle() const override { return "Test Native"; }
        SR_NODISCARD bool SupportsDomain(SR_FLUX_NS::FluxGraphDomain domain) const override { return domain == SR_FLUX_NS::FluxGraphDomain::Animation; }
        void GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const override;

        SR_NODISCARD float_t GetWeight() const noexcept { return m_weight; }
        void SetWeight(float_t weight) noexcept { m_weight = weight; }

    private:
        /// @property
        float_t m_weight = 1.f;

    };

    /// Компиляция .flux движка со сравнением IR с эталоном в ModuleTests/Flux/Expected, исполнение синтетических графов.
    class FluxTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
        static constexpr uint64_t LOOP_COUNT = 20000;
        static constexpr uint64_t LOOP_SUM = LOOP_COUNT * (LOOP_COUNT - 1) / 2;
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestCompileReference() const;
        SR_NODISCARD bool TestForLoop() const;
        SR_NODISCARD bool TestBranch() const;
        SR_NODISCARD bool TestFunctions() const;
        SR_NODISCARD bool TestDomains() const;
        SR_NODISCARD bool TestSerialization() const;

        SR_NODISCARD static uint32_t AddNode(SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type, SR_UTILS_NS::StringAtom name);
        SR_NODISCARD static uint32_t AddConstant(SR_FLUX_NS::FluxGraph& graph, const SR_UTILS_NS::Reflection::Value& value);
        SR_NODISCARD static uint32_t AddEvaluate(SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom object, SR_UTILS_NS::StringAtom function);
        SR_NODISCARD static uint32_t AddNative(SR_FLUX_NS::FluxGraph& graph, float_t weight);
        SR_NODISCARD static uint32_t FindNode(const SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type);
        static void AddParameter(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxFunctionParameter>& parameters, SR_UTILS_NS::StringAtom name, float_t value);
        static void Link(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin);
        SR_NODISCARD static SR_UTILS_NS::Reflection::Value RunStart(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable);

    };
}

#endif //SR_ENGINE_TESTS_FLUX_TESTS_H
