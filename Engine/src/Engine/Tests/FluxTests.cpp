//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/FluxTests.h>

#include <Utils/Flux/Graph/FluxGraphAsset.h>
#include <Utils/Flux/IR/FluxProgram.h>
#include <Utils/Flux/Runtime/FluxRuntime.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Resources/ResourceManager.h>

#include <Codegen/FluxTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult FluxTest::Run() {
        SR_TRACY_ZONE;

        if (!TestCompileReference()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestForLoop()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBranch()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool FluxTest::TestCompileReference() const {
        static constexpr std::array<SR_UTILS_NS::StringView, 4> files = {
            "Engine/Flux/DayCycle.flux",
            "Engine/Flux/PlayerController.flux",
            "Engine/Flux/TerrainMining.flux",
            "Engine/Scenes/CubeRotate.flux",
        };

        auto&& resourceManager = SR_UTILS_NS::ResourceManager::Instance();
        const SR_UTILS_NS::Path expectedFolder = resourceManager.GetResPath().Concat("Engine/ModuleTests/Flux/Expected");
        const SR_UTILS_NS::Path resultFolder = resourceManager.GetCachePath().Concat("Tests/Flux/Result");

        bool isSuccess = true;

        for (auto&& file : files) {
            auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_FLUX_NS::FluxGraphAsset>(resourceManager.GetResPath().Concat(file));
            if (!pAsset) {
                SR_ERROR("FluxTest::TestCompileReference() : failed to load \"{}\"!", file);
                return false;
            }

            auto&& pProgram = pAsset->GetGraph() ? pAsset->GetGraph()->GetProgram() : nullptr;
            if (!pProgram || pProgram->instructions.empty()) {
                SR_ERROR("FluxTest::TestCompileReference() : failed to compile \"{}\"!", file);
                return false;
            }

            SR_UTILS_NS::String result;
            pProgram->SaveToString(result);

            const SR_UTILS_NS::Path name = SR_UTILS_NS::Path(file).GetBaseNameView();
            const SR_UTILS_NS::Path resultFile = resultFolder.Concat(name).ConcatExt("fluxir");
            if (!SR_UTILS_NS::FileSystem::WriteToFile(resultFile.View(), result)) {
                SR_ERROR("FluxTest::TestCompileReference() : failed to write \"{}\"!", resultFile);
                return false;
            }

            const SR_UTILS_NS::Path expectedFile = expectedFolder.Concat(name).ConcatExt("fluxir");
            SR_UTILS_NS::String expected;
            if (!SR_UTILS_NS::FileSystem::ReadFile(expectedFile, expected)) {
                SR_ERROR("FluxTest::TestCompileReference() : reference \"{}\" is missing, result is in \"{}\"!", expectedFile, resultFile);
                isSuccess = false;
                continue;
            }

            SR_UTILS_NS::String expectedBuffer;
            SR_UTILS_NS::String resultBuffer;
            auto&& expectedLines = SR_UTILS_NS::FileSystem::ReadAllLines(expectedFile, expectedBuffer);
            auto&& resultLines = SR_UTILS_NS::FileSystem::ReadAllLines(resultFile, resultBuffer);

            const SR_UTILS_NS::SizeType lineCount = SR_MAX(expectedLines.size(), resultLines.size());
            for (SR_UTILS_NS::SizeType i = 0; i < lineCount; ++i) {
                const SR_UTILS_NS::StringView expectedLine = i < expectedLines.size() ? expectedLines[i] : SR_UTILS_NS::StringView();
                const SR_UTILS_NS::StringView resultLine = i < resultLines.size() ? resultLines[i] : SR_UTILS_NS::StringView();
                if (expectedLine != resultLine) {
                    SR_ERROR("FluxTest::TestCompileReference() : \"{}\" differs from the reference at line {}:\n\tExpected: {}\n\tResult: {}",
                        file, i + 1, expectedLine, resultLine);
                    isSuccess = false;
                    break;
                }
            }
        }

        return isSuccess;
    }

    bool FluxTest::TestForLoop() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        graph.GetVariables()[SR_UTILS_NS::StringAtom("sum")] = SR_UTILS_NS::Reflection::Value::Create<uint64_t>(0);

        /// удаление узла из начала списка не должно задевать связи остальных
        const uint32_t removed = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<uint64_t>(7));

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t loop = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::For, SR_UTILS_NS::StringAtom());
        const uint32_t from = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<uint64_t>(0));
        const uint32_t to = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<uint64_t>(5));
        const uint32_t step = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<uint64_t>(1));
        const uint32_t read = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::ReadVariable, "sum");
        const uint32_t sum = AddEvaluate(graph, "MathUtils", "SumInt");
        const uint32_t write = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "sum");

        Link(graph, start, 0, loop, 0);
        Link(graph, from, 0, loop, 1);
        Link(graph, to, 0, loop, 2);
        Link(graph, step, 0, loop, 3);
        Link(graph, loop, 0, write, 0);
        Link(graph, read, 0, sum, 0);
        Link(graph, loop, 2, sum, 1);
        Link(graph, sum, 0, write, 1);
        Link(graph, removed, 0, sum, 2);

        graph.RemoveNode(removed);

        const uint32_t last = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Sequence, SR_UTILS_NS::StringAtom());
        graph.RemoveNode(last);

        if (graph.FindInputLink(sum, 2) || AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Sequence, SR_UTILS_NS::StringAtom()) == last) {
            SR_ERROR("FluxTest::TestForLoop() : links or identifier of the removed node are reused!");
            return false;
        }

        auto&& value = RunStart(graph, "sum");
        auto&& pSum = value.Cast<uint64_t>();
        if (!pSum || *pSum != 10) {
            SR_ERROR("FluxTest::TestForLoop() : sum of 0..4 is {}, expected 10!", pSum ? *pSum : SR_UINT64_MAX);
            return false;
        }

        /// встроенный граф копируется в экземпляры через CloneTo, клон не должен зависеть от исходного графа
        SR_FLUX_NS::FluxGraph::Ptr pClone = new SR_FLUX_NS::FluxGraph();
        graph.CloneTo(*pClone);
        pGraph.Reset();

        auto&& cloneValue = RunStart(*pClone, "sum");
        auto&& pCloneSum = cloneValue.Cast<uint64_t>();
        if (!pCloneSum || *pCloneSum != 10) {
            SR_ERROR("FluxTest::TestForLoop() : cloned graph gives {}, expected 10!", pCloneSum ? *pCloneSum : SR_UINT64_MAX);
            return false;
        }

        return true;
    }

    bool FluxTest::TestBranch() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        graph.GetVariables()[SR_UTILS_NS::StringAtom("result")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t branch = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Branch, SR_UTILS_NS::StringAtom());
        const uint32_t condition = AddEvaluate(graph, "MathUtils", "IsEqual");
        const uint32_t one = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(1.f));
        const uint32_t two = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(2.f));
        const uint32_t epsilon = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(0.001f));
        const uint32_t writeTrue = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "result");
        const uint32_t writeFalse = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "result");

        Link(graph, start, 0, branch, 0);
        Link(graph, one, 0, condition, 0);
        Link(graph, two, 0, condition, 1);
        Link(graph, epsilon, 0, condition, 2);
        Link(graph, condition, 0, branch, 1);
        Link(graph, branch, 0, writeTrue, 0);
        Link(graph, one, 0, writeTrue, 1);
        Link(graph, branch, 1, writeFalse, 0);
        Link(graph, two, 0, writeFalse, 1);

        auto&& value = RunStart(graph, "result");
        auto&& pResult = value.Cast<float_t>();
        if (!pResult || !SR_EQUALS(*pResult, 2.f)) {
            SR_ERROR("FluxTest::TestBranch() : false branch is not taken, result is {}!", pResult ? *pResult : -1.f);
            return false;
        }

        return true;
    }

    uint32_t FluxTest::AddNode(SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type, SR_UTILS_NS::StringAtom name) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(type);
        node.SetName(name);
        return graph.AddNode(node);
    }

    uint32_t FluxTest::AddConstant(SR_FLUX_NS::FluxGraph& graph, const SR_UTILS_NS::Reflection::Value& value) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Constant);
        node.SetConstant(value);
        return graph.AddNode(node);
    }

    uint32_t FluxTest::AddEvaluate(SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom object, SR_UTILS_NS::StringAtom function) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Evaluate);
        node.SetCallable(SR_FLUX_NS::FluxCallable { object, function });
        return graph.AddNode(node);
    }

    void FluxTest::Link(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin) {
        SR_FLUX_NS::FluxGraphLink link;
        link.SetSourceNode(sourceNode);
        link.SetSourcePin(sourcePin);
        link.SetTargetNode(targetNode);
        link.SetTargetPin(targetPin);
        graph.AddLink(link);
    }

    SR_UTILS_NS::Reflection::Value FluxTest::RunStart(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable) {
        auto&& program = graph.Compile();
        if (!program.has_value()) {
            SR_ERROR("FluxTest::RunStart() : failed to compile graph!");
            return SR_UTILS_NS::Reflection::Value();
        }

        /// ячейки хранилища идут в порядке обхода переменных графа
        uint32_t storageIndex = 0;
        for (auto&& [name, value] : graph.GetVariables()) {
            if (name == variable) {
                break;
            }
            ++storageIndex;
        }

        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime = new SR_FLUX_NS::FluxRuntime(&program.value());
        pRuntime->Emit("Start", {}, SR_FLUX_NS::UpdateMode::Any, false);
        pRuntime->Update(1.f, SR_FLUX_NS::UpdateMode::Update);

        if (pRuntime->m_hasErrors || !pRuntime->m_executions.empty() || storageIndex >= pRuntime->GetStorage().size()) {
            SR_ERROR("FluxTest::RunStart() : execution is not finished!");
            return SR_UTILS_NS::Reflection::Value();
        }

        return pRuntime->GetStorage()[storageIndex].Copy();
    }
}
