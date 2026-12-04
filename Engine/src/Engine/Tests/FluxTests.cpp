//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/FluxTests.h>

#include <Utils/Flux/Graph/FluxGraphAsset.h>
#include <Utils/Flux/IR/FluxProgram.h>
#include <Utils/Flux/Runtime/FluxRuntime.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/Serialization/SRASerialization.h>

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

        if (!TestFunctions()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDomains()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSerialization()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    void FluxTestNativeNode::GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const {
        inputs.emplace_back(SR_FLUX_NS::FluxNativePin { "Base", SR_FLUX_NS::FluxNativeNode::GetPoseType(), false });
        inputs.emplace_back(SR_FLUX_NS::FluxNativePin { "Alpha", SR_UTILS_NS::Reflection::TypeOf<float_t>(), false });
        outputs.emplace_back(SR_FLUX_NS::FluxNativePin { "Pose", SR_FLUX_NS::FluxNativeNode::GetPoseType(), false });
    }

    bool FluxTest::TestFunctions() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        graph.GetVariables()[SR_UTILS_NS::StringAtom("product")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);
        graph.GetVariables()[SR_UTILS_NS::StringAtom("fallback")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);

        {
            auto&& function = graph.AddFunction("Multiply");
            AddParameter(function.GetInputs(), "A", 0.f);
            AddParameter(function.GetInputs(), "B", 0.f);
            AddParameter(function.GetOutputs(), "Result", 0.f);

            auto&& body = *function.GetGraph();
            const uint32_t entry = FindNode(body, SR_FLUX_NS::FluxGraphNodeType::FunctionEntry);
            const uint32_t exit = FindNode(body, SR_FLUX_NS::FluxGraphNodeType::FunctionReturn);
            const uint32_t multiply = AddEvaluate(body, "MathUtils", "MultiplyFloat");
            Link(body, entry, 1, multiply, 0);
            Link(body, entry, 2, multiply, 1);
            Link(body, multiply, 0, exit, 1);
        }

        {
            /// поток тела не доходит до FunctionReturn - вызывающий получает значение выхода по умолчанию
            auto&& function = graph.AddFunction("Fallback");
            AddParameter(function.GetOutputs(), "Value", 7.f);
            auto&& body = *function.GetGraph();
            body.RemoveOutputLink(FindNode(body, SR_FLUX_NS::FluxGraphNodeType::FunctionEntry), 0);
        }

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t three = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(3.f));
        const uint32_t four = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(4.f));
        const uint32_t two = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(2.f));
        const uint32_t first = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Multiply");
        const uint32_t second = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Multiply");
        const uint32_t writeProduct = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "product");
        const uint32_t fallback = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Fallback");
        const uint32_t writeFallback = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "fallback");

        Link(graph, start, 0, first, 0);
        Link(graph, three, 0, first, 1);
        Link(graph, four, 0, first, 2);
        Link(graph, first, 0, second, 0);
        Link(graph, first, 1, second, 1);
        Link(graph, two, 0, second, 2);
        Link(graph, second, 0, fallback, 0);
        Link(graph, fallback, 0, writeProduct, 0);
        Link(graph, second, 1, writeProduct, 1);
        Link(graph, writeProduct, 0, writeFallback, 0);
        Link(graph, fallback, 1, writeFallback, 1);

        auto&& product = RunStart(graph, "product");
        auto&& pProduct = product.Cast<float_t>();
        if (!pProduct || !SR_EQUALS(*pProduct, 24.f)) {
            SR_ERROR("FluxTest::TestFunctions() : (3 * 4) * 2 is {}, expected 24!", pProduct ? *pProduct : -1.f);
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pClone = new SR_FLUX_NS::FluxGraph();
        graph.CloneTo(*pClone);
        if (pClone->GetFunctions().size() != 2 || pClone->GetFunctions()[0].GetGraph() == graph.GetFunctions()[0].GetGraph()) {
            SR_ERROR("FluxTest::TestFunctions() : function bodies are not cloned!");
            return false;
        }
        pGraph.Reset();

        auto&& value = RunStart(*pClone, "fallback");
        auto&& pValue = value.Cast<float_t>();
        if (!pValue || !SR_EQUALS(*pValue, 7.f)) {
            SR_ERROR("FluxTest::TestFunctions() : default output is {}, expected 7!", pValue ? *pValue : -1.f);
            return false;
        }

        return true;
    }

    bool FluxTest::TestDomains() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;

        const uint32_t native = AddNative(graph, 0.5f);
        SR_MAYBE_UNUSED const uint32_t constant = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(1.f));
        SR_MAYBE_UNUSED const uint32_t math = AddEvaluate(graph, "MathUtils", "MultiplyFloat");

        if (graph.ValidateDomain(nullptr)) {
            SR_ERROR("FluxTest::TestDomains() : native animation node is accepted by the logic domain!");
            return false;
        }

        graph.SetDomain(SR_FLUX_NS::FluxGraphDomain::Animation);
        if (!graph.ValidateDomain(nullptr)) {
            SR_ERROR("FluxTest::TestDomains() : constant, math and native nodes are rejected by the animation domain!");
            return false;
        }

        SR_MAYBE_UNUSED const uint32_t invoke = AddEvaluate(graph, "GameObject", "GetTransform");
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> errors;
        if (graph.ValidateDomain(&errors) || errors.size() != 1) {
            SR_ERROR("FluxTest::TestDomains() : scene object call is accepted by the animation domain!");
            return false;
        }

        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin> inputs;
        SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin> outputs;
        graph.GetNode(native)->GetNative()->GetPins(inputs, outputs);
        auto&& pPoseType = SR_FLUX_NS::FluxNativeNode::GetPoseType();
        if (!pPoseType || !pPoseType->IsResolved() || inputs.size() != 2 || outputs.size() != 1 || inputs[0].pTypeInfo != pPoseType || outputs[0].pTypeInfo != pPoseType) {
            SR_ERROR("FluxTest::TestDomains() : pins of the native node are not described by its class!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestSerialization() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        pGraph->SetDomain(SR_FLUX_NS::FluxGraphDomain::Animation);
        const uint32_t native = AddNative(*pGraph, 0.25f);
        auto&& function = pGraph->AddFunction("Function");
        AddParameter(function.GetInputs(), "Input", 3.f);

        static constexpr auto GRAPH_ID = SR_UTILS_NS::SerializationId::Create("graph");

        SR_UTILS_NS::SRASerializer serializer;
        SR_UTILS_NS::Serialization::Save(serializer, *pGraph, GRAPH_ID);

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromString(serializer.ToString())) {
            SR_ERROR("FluxTest::TestSerialization() : failed to parse saved graph!");
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pLoaded = new SR_FLUX_NS::FluxGraph();
        SR_UTILS_NS::Serialization::Load(deserializer, *pLoaded, GRAPH_ID);

        auto&& pNode = pLoaded->GetNode(native);
        auto&& pNative = pNode ? pNode->GetNative().DynamicCast<FluxTestNativeNode>() : SR_HTYPES_NS::Ref<FluxTestNativeNode>();
        if (pLoaded->GetDomain() != SR_FLUX_NS::FluxGraphDomain::Animation || !pNative || !SR_EQUALS(pNative->GetWeight(), 0.25f)) {
            SR_ERROR("FluxTest::TestSerialization() : domain or native node settings are lost!");
            return false;
        }

        auto&& pFunction = pLoaded->FindFunction("Function");
        if (!pFunction || pFunction->GetInputs().size() != 1 || pFunction->GetGraph()->GetNodeCount() != 2) {
            SR_ERROR("FluxTest::TestSerialization() : function is lost!");
            return false;
        }

        return true;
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
        /// итераций больше, чем исполняет тиковый Update за секунду: цикл обязан завершиться за один RunToCompletion
        const uint32_t to = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<uint64_t>(uint64_t(LOOP_COUNT)));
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
        if (!pSum || *pSum != LOOP_SUM) {
            SR_ERROR("FluxTest::TestForLoop() : sum is {}, expected {}!", pSum ? *pSum : SR_UINT64_MAX, LOOP_SUM);
            return false;
        }

        /// встроенный граф копируется в экземпляры через CloneTo, клон не должен зависеть от исходного графа
        SR_FLUX_NS::FluxGraph::Ptr pClone = new SR_FLUX_NS::FluxGraph();
        graph.CloneTo(*pClone);
        pGraph.Reset();

        auto&& cloneValue = RunStart(*pClone, "sum");
        auto&& pCloneSum = cloneValue.Cast<uint64_t>();
        if (!pCloneSum || *pCloneSum != LOOP_SUM) {
            SR_ERROR("FluxTest::TestForLoop() : cloned graph gives {}, expected {}!", pCloneSum ? *pCloneSum : SR_UINT64_MAX, LOOP_SUM);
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

    uint32_t FluxTest::AddNative(SR_FLUX_NS::FluxGraph& graph, float_t weight) {
        SR_HTYPES_NS::Ref<FluxTestNativeNode> pNative = new FluxTestNativeNode();
        pNative->SetWeight(weight);

        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Native);
        node.SetNative(pNative.DynamicCast<SR_FLUX_NS::FluxNativeNode>());
        return graph.AddNode(node);
    }

    uint32_t FluxTest::FindNode(const SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraphNodeType type) {
        for (auto&& node : graph.GetNodes()) {
            if (node.GetType() == type) {
                return node.GetId();
            }
        }
        return SR_FLUX_NS::FluxInvalidNode;
    }

    void FluxTest::AddParameter(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxFunctionParameter>& parameters, SR_UTILS_NS::StringAtom name, float_t value) {
        auto&& parameter = parameters.emplace_back();
        parameter.SetName(name);
        parameter.SetValue(SR_UTILS_NS::Reflection::Value::Create<float_t>(float_t(value)));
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
        const bool isSuccess = pRuntime->RunToCompletion("Start", {});

        if (!isSuccess || !pRuntime->m_executions.empty() || SR_FLUX_NS::FluxRuntime::GetCurrent() || storageIndex >= pRuntime->GetStorage().size()) {
            SR_ERROR("FluxTest::RunStart() : execution is not finished!");
            return SR_UTILS_NS::Reflection::Value();
        }

        return pRuntime->GetStorage()[storageIndex].Copy();
    }
}
