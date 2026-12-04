//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/FluxTests.h>
#include <Engine/GUI/FluxEditor/FluxNodeLayout.h>

#include <Utils/Flux/Graph/FluxGraphAsset.h>
#include <Utils/Flux/IR/FluxProgram.h>
#include <Utils/Flux/Runtime/FluxRuntime.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Math/MathUtils.h>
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

        if (!TestFunctionOwner()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestFunctionDebugInfo()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestFunctionFrames()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestReentrantEmit()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAddNodeNative()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestFunctionInvalidation()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPlaceholderPins()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestNodeIndex()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDivideFloat()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    void FluxTestEmitter::EmitSecondEvent() {
        auto&& pRuntime = SR_FLUX_NS::FluxRuntime::GetCurrent();
        if (!pRuntime) {
            SR_ERROR("FluxTestEmitter::EmitSecondEvent() : called outside of a flux execution!");
            return;
        }

        const SR_UTILS_NS::SizeType executionCount = pRuntime->m_executions.size();
        const SR_UTILS_NS::SizeType pendingCount = pRuntime->m_pendingExecutions.size();

        pRuntime->Emit("Second", SR_UTILS_NS::Vector<SR_UTILS_NS::Reflection::Value>(), SR_FLUX_NS::UpdateMode::Any);

        m_isDeferred = pRuntime->m_executions.size() == executionCount && pRuntime->m_pendingExecutions.size() == pendingCount + 1;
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

    bool FluxTest::TestFunctionOwner() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& function = pGraph->AddFunction("Function");
        AddParameter(function.GetInputs(), "Input", 1.f);
        auto&& pBody = function.GetGraph();

        if (pGraph->GetOwner() || pBody->GetOwner() != pGraph.Get()) {
            SR_ERROR("FluxTest::TestFunctionOwner() : body of an added function does not know its owner!");
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pClone = new SR_FLUX_NS::FluxGraph();
        pGraph->CloneTo(*pClone);
        if (pClone->GetFunctions().size() != 1) {
            SR_ERROR("FluxTest::TestFunctionOwner() : function is not cloned!");
            return false;
        }

        auto&& pCloneBody = pClone->GetFunctions()[0].GetGraph();
        if (pCloneBody == pBody || pCloneBody->GetOwner() != pClone.Get() || pBody->GetOwner() != pGraph.Get()) {
            SR_ERROR("FluxTest::TestFunctionOwner() : cloned body is shared or bound to the wrong owner!");
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pLoaded = new SR_FLUX_NS::FluxGraph();
        if (!SaveAndLoad(*pGraph, *pLoaded)) {
            return false;
        }

        auto&& pLoadedFunction = pLoaded->FindFunction("Function");
        if (!pLoadedFunction || !pLoadedFunction->GetGraph() || pLoadedFunction->GetGraph()->GetOwner() != pLoaded.Get()) {
            SR_ERROR("FluxTest::TestFunctionOwner() : loaded body is not bound to the loaded graph!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestFunctionDebugInfo() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        const uint32_t call = BuildCallGraph(graph);
        const uint32_t multiply = FindNode(*graph.FindFunction("Multiply")->GetGraph(), SR_FLUX_NS::FluxGraphNodeType::Evaluate);

        auto&& program = graph.Compile();
        if (!program.has_value()) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : failed to compile graph!");
            return false;
        }

        uint32_t sevenLabel = SR_UINT32_MAX;
        uint32_t multiplyLabel = SR_UINT32_MAX;
        for (auto&& label : program.value().labels) {
            if (label.name == SR_UTILS_NS::StringView("function_Seven")) {
                sevenLabel = label.instructionPointer;
            }
            else if (label.name == SR_UTILS_NS::StringView("function_Multiply")) {
                multiplyLabel = label.instructionPointer;
            }
        }

        auto&& instructions = program.value().instructions;
        if (sevenLabel >= multiplyLabel || multiplyLabel >= instructions.size()) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : function bodies are not placed after the events in declaration order!");
            return false;
        }

        bool hasSevenInstruction = false;
        bool hasBodyCall = false;
        bool hasRootCall = false;

        for (uint32_t i = 0; i < instructions.size(); ++i) {
            auto&& instruction = instructions[i];
            const uint32_t expectedGraph = i >= multiplyLabel ? 2 : (i >= sevenLabel ? 1 : 0);
            if (instruction.debugGraph != expectedGraph) {
                SR_ERROR("FluxTest::TestFunctionDebugInfo() : instruction {} has debug graph {}, expected {}!", i, instruction.debugGraph, expectedGraph);
                return false;
            }

            hasSevenInstruction |= instruction.debugGraph == 1;
            hasBodyCall |= instruction.debugGraph == 2 && instruction.debugId == multiply;
            hasRootCall |= instruction.debugGraph == 0 && instruction.debugId == call;
        }

        if (!hasSevenInstruction || !hasBodyCall || !hasRootCall) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : instructions of the call or of the body node are missing!");
            return false;
        }

        SR_UTILS_NS::Vector<uint64_t> executed;
        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime = new SR_FLUX_NS::FluxRuntime(&program.value());
        pRuntime->SetOnInstructionExecutedCallback([&executed](const SR_FLUX_NS::FluxExecution&, const SR_FLUX_NS::FluxInstruction& instruction) {
            executed.emplace_back(MakeDebugKey(instruction.debugGraph, instruction.debugId));
        });

        if (!pRuntime->RunToCompletion("Start", {})) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : execution failed!");
            return false;
        }

        if (executed.find(MakeDebugKey(2, multiply)) == executed.end() || executed.find(MakeDebugKey(0, call)) == executed.end()) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : executed nodes are not reported with their graphs!");
            return false;
        }

        const uint32_t storageIndex = FindStorageIndex(graph, "product");
        auto&& pProduct = storageIndex < pRuntime->GetStorage().size() ? pRuntime->GetStorage()[storageIndex].Cast<float_t>() : nullptr;
        if (!pProduct || !SR_EQUALS(*pProduct, 12.f)) {
            SR_ERROR("FluxTest::TestFunctionDebugInfo() : 3 * 4 is {}, expected 12!", pProduct ? *pProduct : -1.f);
            return false;
        }

        return true;
    }

    bool FluxTest::TestFunctionFrames() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        SR_MAYBE_UNUSED const uint32_t call = BuildCallGraph(*pGraph);

        auto&& program = pGraph->Compile();
        if (!program.has_value()) {
            SR_ERROR("FluxTest::TestFunctionFrames() : failed to compile graph!");
            return false;
        }

        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime = new SR_FLUX_NS::FluxRuntime(&program.value());
        if (!pRuntime->RunToCompletion("Start", {}) || pRuntime->m_poolExecutions.empty()) {
            SR_ERROR("FluxTest::TestFunctionFrames() : execution failed!");
            return false;
        }

        bool hasFrames = false;
        for (auto&& execution : pRuntime->m_poolExecutions) {
            for (auto&& frame : execution.frames) {
                hasFrames = true;
                if (!frame.empty()) {
                    SR_ERROR("FluxTest::TestFunctionFrames() : pooled execution keeps {} registers of a returned function!", frame.size());
                    return false;
                }
            }
        }

        if (!hasFrames) {
            SR_ERROR("FluxTest::TestFunctionFrames() : function call did not use a register frame!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestReentrantEmit() const {
        auto&& emitter = FluxTestEmitter::Instance();

        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        graph.GetVariables()[SR_UTILS_NS::StringAtom("result")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);

        SR_FLUX_NS::FluxGraphNode invoke;
        invoke.SetType(SR_FLUX_NS::FluxGraphNodeType::Invoke);
        invoke.SetCallable(SR_FLUX_NS::FluxCallable { FluxTestEmitter::GetClassStaticName(), SR_UTILS_NS::StringAtom("EmitSecondEvent") });

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t emit = graph.AddNode(invoke);
        const uint32_t second = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Second");
        const uint32_t five = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(5.f));
        const uint32_t write = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "result");

        Link(graph, start, 0, emit, 0);
        Link(graph, second, 0, write, 0);
        Link(graph, five, 0, write, 1);

        auto&& value = RunStart(graph, "result");
        auto&& pResult = value.Cast<float_t>();
        if (!emitter.IsDeferred()) {
            SR_ERROR("FluxTest::TestReentrantEmit() : event emitted during the execution is added to the executed list!");
            return false;
        }

        if (!pResult || !SR_EQUALS(*pResult, 5.f)) {
            SR_ERROR("FluxTest::TestReentrantEmit() : emitted event is not completed in the same run, result is {}!", pResult ? *pResult : -1.f);
            return false;
        }

        return true;
    }

    bool FluxTest::TestAddNodeNative() const {
        SR_FLUX_NS::FluxGraph::Ptr pSource = new SR_FLUX_NS::FluxGraph();
        SR_FLUX_NS::FluxGraph::Ptr pTarget = new SR_FLUX_NS::FluxGraph();

        const uint32_t original = AddNative(*pSource, 0.25f);
        const uint32_t copy = pTarget->AddNode(*pSource->GetNode(original));

        auto&& pOriginal = pSource->GetNode(original)->GetNative().DynamicCast<FluxTestNativeNode>();
        auto&& pCopy = pTarget->GetNode(copy)->GetNative().DynamicCast<FluxTestNativeNode>();
        if (!pOriginal || !pCopy || pOriginal.Get() == pCopy.Get()) {
            SR_ERROR("FluxTest::TestAddNodeNative() : copied node shares the native part with the original!");
            return false;
        }

        if (pOriginal->GetGraph() != pSource.Get() || pCopy->GetGraph() != pTarget.Get()) {
            SR_ERROR("FluxTest::TestAddNodeNative() : native parts are bound to the wrong graphs!");
            return false;
        }

        if (!SR_EQUALS(pCopy->GetWeight(), 0.25f)) {
            SR_ERROR("FluxTest::TestAddNodeNative() : settings are not copied, weight is {}!", pCopy->GetWeight());
            return false;
        }

        pCopy->SetWeight(0.75f);
        if (!SR_EQUALS(pOriginal->GetWeight(), 0.25f)) {
            SR_ERROR("FluxTest::TestAddNodeNative() : change of the copy changed the original!");
            return false;
        }

        const uint64_t sourceRevision = pSource->GetRevision();
        const uint64_t targetRevision = pTarget->GetRevision();
        pCopy->MarkGraphDirty();
        if (pSource->GetRevision() != sourceRevision || pTarget->GetRevision() <= targetRevision) {
            SR_ERROR("FluxTest::TestAddNodeNative() : copy marks the wrong graph dirty!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestFunctionInvalidation() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;
        graph.GetVariables()[SR_UTILS_NS::StringAtom("result")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);

        auto&& function = graph.AddFunction("Value");
        AddParameter(function.GetOutputs(), "Result", 0.f);
        auto&& body = *function.GetGraph();
        const uint32_t constant = AddConstant(body, SR_UTILS_NS::Reflection::Value::Create<float_t>(2.f));
        Link(body, constant, 0, FindNode(body, SR_FLUX_NS::FluxGraphNodeType::FunctionReturn), 1);

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t call = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Value");
        const uint32_t write = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "result");
        Link(graph, start, 0, call, 0);
        Link(graph, call, 0, write, 0);
        Link(graph, call, 1, write, 1);

        auto&& pProgram = graph.GetProgram();
        auto&& value = RunProgram(*pProgram, graph, "result");
        auto&& pValue = value.Cast<float_t>();
        if (!pValue || !SR_EQUALS(*pValue, 2.f)) {
            SR_ERROR("FluxTest::TestFunctionInvalidation() : function returned {}, expected 2!", pValue ? *pValue : -1.f);
            return false;
        }

        const uint64_t revision = graph.GetRevision();
        const uint64_t programRevision = graph.GetProgramRevision();

        body.GetNode(constant)->SetConstant(SR_UTILS_NS::Reflection::Value::Create<float_t>(5.f));
        body.Invalidate();

        if (graph.GetRevision() <= revision) {
            SR_ERROR("FluxTest::TestFunctionInvalidation() : invalidation of the body does not reach the owner!");
            return false;
        }

        auto&& pRebuilt = graph.GetProgram();
        if (graph.IsProgramFailed() || graph.GetProgramRevision() <= programRevision) {
            SR_ERROR("FluxTest::TestFunctionInvalidation() : program is not rebuilt after the body change!");
            return false;
        }

        auto&& rebuiltValue = RunProgram(*pRebuilt, graph, "result");
        auto&& pRebuiltValue = rebuiltValue.Cast<float_t>();
        if (!pRebuiltValue || !SR_EQUALS(*pRebuiltValue, 5.f)) {
            SR_ERROR("FluxTest::TestFunctionInvalidation() : rebuilt function returned {}, expected 5!", pRebuiltValue ? *pRebuiltValue : -1.f);
            return false;
        }

        /// нативный узел не компилируется в домене Logic, поэтому граф после него не исполняется
        const uint32_t native = AddNative(body, 1.f);
        auto&& pNative = body.GetNode(native)->GetNative();
        const uint64_t nativeRevision = graph.GetRevision();
        pNative->MarkGraphDirty();

        if (pNative->GetGraph() != &body || graph.GetRevision() <= nativeRevision) {
            SR_ERROR("FluxTest::TestFunctionInvalidation() : native node of the body does not mark the owner dirty!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestPlaceholderPins() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        auto&& graph = *pGraph;

        const uint32_t constant = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(1.f));
        const uint32_t sequence = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Sequence, SR_UTILS_NS::StringAtom());
        const uint32_t native = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Native, SR_UTILS_NS::StringAtom());
        const uint32_t call = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Missing");
        const uint32_t unlinked = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Native, SR_UTILS_NS::StringAtom());

        Link(graph, constant, 0, native, 2);
        Link(graph, native, 1, sequence, 0);
        Link(graph, constant, 0, call, 2);

        SR_CORE_GUI_NS::FluxNodeLayout layout;

        SR_CORE_GUI_NS::BuildFluxNodeLayout(graph, graph, native, layout);
        if (layout.inputs.size() != 3 || layout.outputs.size() != 2) {
            SR_ERROR("FluxTest::TestPlaceholderPins() : native node without class has {} inputs and {} outputs, expected 3 and 2!",
                layout.inputs.size(), layout.outputs.size());
            return false;
        }

        SR_CORE_GUI_NS::BuildFluxNodeLayout(graph, graph, call, layout);
        if (layout.inputs.size() != 3) {
            SR_ERROR("FluxTest::TestPlaceholderPins() : call of a missing function has {} inputs, expected 3!", layout.inputs.size());
            return false;
        }

        SR_CORE_GUI_NS::BuildFluxNodeLayout(graph, graph, unlinked, layout);
        if (!layout.inputs.empty() || !layout.outputs.empty()) {
            SR_ERROR("FluxTest::TestPlaceholderPins() : native node without class and links has pins!");
            return false;
        }

        return true;
    }

    bool FluxTest::TestNodeIndex() const {
        SR_FLUX_NS::FluxGraph::Ptr pGraph = new SR_FLUX_NS::FluxGraph();
        std::array<uint32_t, 5> nodes = { };
        for (auto&& nodeId : nodes) {
            nodeId = AddNode(*pGraph, SR_FLUX_NS::FluxGraphNodeType::Sequence, SR_UTILS_NS::StringAtom());
        }
        pGraph->RemoveNode(nodes[1]);

        if (!CheckNodeIndex(*pGraph, nodes, nodes[1])) {
            SR_ERROR("FluxTest::TestNodeIndex() : nodes are not found after removal!");
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pClone = new SR_FLUX_NS::FluxGraph();
        pGraph->CloneTo(*pClone);
        if (!CheckNodeIndex(*pClone, nodes, nodes[1])) {
            SR_ERROR("FluxTest::TestNodeIndex() : nodes of the clone are not found in the clone!");
            return false;
        }

        SR_FLUX_NS::FluxGraph::Ptr pLoaded = new SR_FLUX_NS::FluxGraph();
        if (!SaveAndLoad(*pGraph, *pLoaded) || !CheckNodeIndex(*pLoaded, nodes, nodes[1])) {
            SR_ERROR("FluxTest::TestNodeIndex() : nodes of the loaded graph are not found!");
            return false;
        }

        static constexpr uint32_t lastSavedId = 5;
        SR_FLUX_NS::FluxGraph::Ptr pWithoutNextId = new SR_FLUX_NS::FluxGraph();
        for (uint32_t nodeId = 0; nodeId <= lastSavedId; ++nodeId) {
            auto&& node = pWithoutNextId->GetNodes().emplace_back();
            node.SetId(nodeId);
            node.SetType(SR_FLUX_NS::FluxGraphNodeType::Sequence);
        }

        SR_FLUX_NS::FluxGraph::Ptr pLoadedWithoutNextId = new SR_FLUX_NS::FluxGraph();
        if (!SaveAndLoad(*pWithoutNextId, *pLoadedWithoutNextId)) {
            return false;
        }

        if (!pLoadedWithoutNextId->GetNode(lastSavedId) ||
            AddNode(*pLoadedWithoutNextId, SR_FLUX_NS::FluxGraphNodeType::Sequence, SR_UTILS_NS::StringAtom()) != lastSavedId + 1
        ) {
            SR_ERROR("FluxTest::TestNodeIndex() : identifier of a node added after loading collides with the saved nodes!");
            return false;
        }

        static constexpr std::array<const char*, 10> functionNames = {
            "Function0", "Function1", "Function2", "Function3", "Function4",
            "Function5", "Function6", "Function7", "Function8", "Function9",
        };

        SR_FLUX_NS::FluxGraph::Ptr pFunctions = new SR_FLUX_NS::FluxGraph();
        auto&& pFirstBody = pFunctions->AddFunction(functionNames[0]).GetGraph();
        for (SR_UTILS_NS::SizeType i = 1; i < functionNames.size(); ++i) {
            pFunctions->AddFunction(functionNames[i]);
        }

        if (pFunctions->GetFunctions()[0].GetGraph() != pFirstBody) {
            SR_ERROR("FluxTest::TestNodeIndex() : function bodies are recreated when the function list grows!");
            return false;
        }

        for (auto&& function : pFunctions->GetFunctions()) {
            if (function.GetGraph()->GetOwner() != pFunctions.Get()) {
                SR_ERROR("FluxTest::TestNodeIndex() : body of function \"{}\" lost its owner!", function.GetName());
                return false;
            }
        }

        return true;
    }

    bool FluxTest::TestDivideFloat() const {
        auto&& mathUtils = SR_MATH_NS::MathUtils::Instance();

        const float_t quotient = mathUtils.DivideFloat(1.f, 1e-10f);
        if (!SR_EQUALS(quotient, 1e10f)) {
            SR_ERROR("FluxTest::TestDivideFloat() : 1 / 1e-10 is {}, expected 1e10!", quotient);
            return false;
        }

        if (!SR_EQUALS(mathUtils.DivideFloat(1.f, 0.f), 0.f) || !SR_EQUALS(mathUtils.DivideFloat(1.f, -0.f), 0.f)) {
            SR_ERROR("FluxTest::TestDivideFloat() : division by zero is not zero!");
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

        return RunProgram(program.value(), graph, variable);
    }

    SR_UTILS_NS::Reflection::Value FluxTest::RunProgram(const SR_FLUX_NS::FluxProgram& program, const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable) {
        const uint32_t storageIndex = FindStorageIndex(graph, variable);

        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime = new SR_FLUX_NS::FluxRuntime(&program);
        const bool isSuccess = pRuntime->RunToCompletion("Start", {});

        if (!isSuccess || !pRuntime->m_executions.empty() || !pRuntime->m_pendingExecutions.empty() || SR_FLUX_NS::FluxRuntime::GetCurrent() ||
            storageIndex >= pRuntime->GetStorage().size()
        ) {
            SR_ERROR("FluxTest::RunProgram() : execution is not finished!");
            return SR_UTILS_NS::Reflection::Value();
        }

        return pRuntime->GetStorage()[storageIndex].Copy();
    }

    uint32_t FluxTest::FindStorageIndex(const SR_FLUX_NS::FluxGraph& graph, SR_UTILS_NS::StringAtom variable) {
        /// ячейки хранилища идут в порядке обхода переменных графа
        uint32_t storageIndex = 0;
        for (auto&& [name, value] : graph.GetVariables()) {
            if (name == variable) {
                break;
            }
            ++storageIndex;
        }
        return storageIndex;
    }

    uint32_t FluxTest::BuildCallGraph(SR_FLUX_NS::FluxGraph& graph) {
        graph.GetVariables()[SR_UTILS_NS::StringAtom("product")] = SR_UTILS_NS::Reflection::Value::Create<float_t>(0.f);

        {
            auto&& function = graph.AddFunction("Seven");
            AddParameter(function.GetOutputs(), "Value", 7.f);
        }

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

        const uint32_t start = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::Event, "Start");
        const uint32_t three = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(3.f));
        const uint32_t four = AddConstant(graph, SR_UTILS_NS::Reflection::Value::Create<float_t>(4.f));
        const uint32_t call = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::CallFunction, "Multiply");
        const uint32_t write = AddNode(graph, SR_FLUX_NS::FluxGraphNodeType::WriteVariable, "product");

        Link(graph, start, 0, call, 0);
        Link(graph, three, 0, call, 1);
        Link(graph, four, 0, call, 2);
        Link(graph, call, 0, write, 0);
        Link(graph, call, 1, write, 1);

        return call;
    }

    bool FluxTest::SaveAndLoad(const SR_FLUX_NS::FluxGraph& graph, SR_FLUX_NS::FluxGraph& loaded) {
        static constexpr auto GRAPH_ID = SR_UTILS_NS::SerializationId::Create("graph");

        SR_UTILS_NS::SRASerializer serializer;
        SR_UTILS_NS::Serialization::Save(serializer, graph, GRAPH_ID);

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromString(serializer.ToString())) {
            SR_ERROR("FluxTest::SaveAndLoad() : failed to parse saved graph!");
            return false;
        }

        SR_UTILS_NS::Serialization::Load(deserializer, loaded, GRAPH_ID);
        return true;
    }

    bool FluxTest::CheckNodeIndex(const SR_FLUX_NS::FluxGraph& graph, std::span<const uint32_t> nodes, uint32_t removed) {
        if (graph.GetNode(removed)) {
            return false;
        }

        auto&& graphNodes = graph.GetNodes();
        for (auto&& nodeId : nodes) {
            if (nodeId == removed) {
                continue;
            }
            auto&& pNode = graph.GetNode(nodeId);
            if (!pNode || pNode->GetId() != nodeId || pNode < graphNodes.begin() || pNode >= graphNodes.end()) {
                return false;
            }
        }

        return true;
    }

    uint64_t FluxTest::MakeDebugKey(uint32_t debugGraph, uint32_t debugId) {
        return (static_cast<uint64_t>(debugGraph) << 32u) | static_cast<uint64_t>(debugId);
    }
}
