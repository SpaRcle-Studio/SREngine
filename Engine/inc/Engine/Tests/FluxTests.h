//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_TESTS_FLUX_TESTS_H
#define SR_ENGINE_TESTS_FLUX_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Flux/Graph/FluxGraph.h>
#include <Utils/Tests/TestManager.h>
#include <Utils/Common/Singleton.h>

namespace SR_CORE_NS::Tests {
    /// Вызывается графом и запускает событие "Second" того же рантайма во время его исполнения
    /// @noCopyable @noMovable @dontScript
    class FluxTestEmitter : public SR_UTILS_NS::Singleton<FluxTestEmitter>, public SR_UTILS_NS::SRClass {
        SR_REGISTER_SINGLETON(FluxTestEmitter)
        SR_CLASS()
    public:
        /// @method
        void EmitSecondEvent();

        /// Событие попало в отложенные исполнения, а не в исполняемый список
        SR_NODISCARD bool IsDeferred() const noexcept { return m_isDeferred; }

    private:
        bool m_isDeferred = false;

    };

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
        SR_NODISCARD bool TestFunctionOwner() const;
        SR_NODISCARD bool TestFunctionDebugInfo() const;
        SR_NODISCARD bool TestFunctionFrames() const;
        SR_NODISCARD bool TestReentrantEmit() const;
        SR_NODISCARD bool TestAddNodeNative() const;
        SR_NODISCARD bool TestFunctionInvalidation() const;
        SR_NODISCARD bool TestPlaceholderPins() const;
        SR_NODISCARD bool TestNodeIndex() const;
        SR_NODISCARD bool TestDivideFloat() const;

        SR_NODISCARD static uint32_t AddNode(SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type, SR_UTILS_NS::StringAtom name);
        SR_NODISCARD static uint32_t AddConstant(SR_FLUX_NS::FluxGraph& graph, const SR_UTILS_NS::Reflection::Value& value);
        SR_NODISCARD static uint32_t AddEvaluate(SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom object, SR_UTILS_NS::StringAtom function);
        SR_NODISCARD static uint32_t AddNative(SR_FLUX_NS::FluxGraph& graph, float_t weight);
        SR_NODISCARD static uint32_t FindNode(const SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type);
        static void AddParameter(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxFunctionParameter>& parameters, SR_UTILS_NS::StringAtom name, float_t value);
        static void Link(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin);
        SR_NODISCARD static SR_UTILS_NS::Reflection::Value RunStart(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable);
        SR_NODISCARD static SR_UTILS_NS::Reflection::Value RunProgram(const SR_FLUX_NS::FluxProgram& program, const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable);
        SR_NODISCARD static uint32_t FindStorageIndex(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable);
        /// Start вызывает функцию "Multiply" (3 * 4) и пишет результат в "product"; перед ней объявлена невызываемая функция "Seven"
        /// @return id узла CallFunction
        SR_NODISCARD static uint32_t BuildCallGraph(SR_FLUX_NS::FluxGraph& graph);
        SR_NODISCARD static bool SaveAndLoad(const SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraph& loaded);
        SR_NODISCARD static bool CheckNodeIndex(const SR_FLUX_NS::FluxGraph& graph, std::span<const uint32_t> nodes, uint32_t removed);
        SR_NODISCARD static uint64_t MakeDebugKey(uint32_t debugGraph, uint32_t debugId);

    };
}

#endif //SR_ENGINE_TESTS_FLUX_TESTS_H
