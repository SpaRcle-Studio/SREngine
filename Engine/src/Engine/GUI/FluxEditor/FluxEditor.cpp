//
// Created by Monika on 18.08.2026.
//

#include <Engine/Engine.h>
#include <Engine/GUI/FluxEditor/FluxEditor.h>
#include <Engine/GUI/EditorGUI.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>
#include <ImmediateGUI/GUI/NodeEditor.h>

#include <Utils/Common/EnumReflector.h>
#include <Utils/Common/StringUtils.h>
#include <Utils/Common/SubscriptionMessage.h>
#include <Utils/Events/Broadcaster.h>
#include <Utils/FileSystem/FileDialog.h>
#include <Utils/Flux/Graph/FluxGraphClipboard.h>
#include <Utils/Flux/Runtime/FluxComponent.h>
#include <Utils/Flux/Runtime/FluxRuntime.h>
#include <Utils/Reflection/Method.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Value.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/World/Scene.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Platform/Platform.h>

#include <Codegen/FluxEditor.generated.hpp>
#include <Engine/EngineCommands.h>

namespace SR_CORE_GUI_NS {
    namespace {
        const SR_MATH_NS::FColor SR_FLUX_HINT_COLOR = SR_MATH_NS::FColor(0.7f, 0.7f, 0.7f, 1.0f);
        const SR_MATH_NS::FColor SR_FLUX_ERROR_COLOR = SR_MATH_NS::FColor(1.0f, 0.25f, 0.25f, 1.0f);

        SR_NODISCARD bool HasName(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::Event ||
                type == SR_FLUX_NS::FluxGraphNodeType::ReadVariable ||
                type == SR_FLUX_NS::FluxGraphNodeType::WriteVariable;
        }

        SR_NODISCARD bool HasCallable(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::Invoke ||
                type == SR_FLUX_NS::FluxGraphNodeType::Evaluate;
        }

        SR_NODISCARD bool IsVariableNode(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::ReadVariable ||
                type == SR_FLUX_NS::FluxGraphNodeType::WriteVariable;
        }
    }

    FluxEditor::FluxEditor()
        : Super("Flux")
    { }

    void FluxEditor::Init() {
        Super::Init();

        m_valueDrawers.emplace_back(new ValuePropertyDrawer());

        m_onCommandRedoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_REDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
            m_previewCompiled = false;
        });
        m_onCommandUndoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_UNDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
            m_previewCompiled = false;
        });
        m_doInspectEntitySubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_DO_INSPECT_ENTITY_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            if (msg.GetStringAtom("ClassName") != SR_FLUX_NS::FluxComponent::GetClassStaticName()) {
                return;
            }
            const auto entityId = msg.GetInt("EntityId");
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& pEntity = pEngine->GetScene()->GetEntityController()->FindById(entityId);
            if (!pEntity) {
                SR_ERROR("FluxEditor::Init() : failed to find entity with id: {}", entityId);
                return;
            }
            if (auto&& pFlux = pEntity.DynamicCast<SR_FLUX_NS::FluxComponent>()) {
                if (pFlux->GetGraphSlot().GetMode() == SR_UTILS_NS::AssetSlotMode::Embedded) {
                    InspectEmbedded(pFlux->GetGraph());
                }
                else {
                    Inspect(pFlux->GetGraphPath());
                }
                m_runtime = pFlux->GetRuntime();
                if (m_runtime) {
                    m_runtime.Lock()->SetOnInstructionExecutedCallback([this](auto&&, auto&& instruction) {
                        m_executedNodes.insert(instruction.debugId);
                    });
                }
            }
        });
    }

    void FluxEditor::Inspect(const SR_UTILS_NS::Path& path) {
        m_runtime = {};
        m_executedNodes.clear();
        m_graphAsset.Reset();
        m_pGraph.Reset();
        m_currentFile = path;
        m_previewCompiled = false;

        if (path.IsEmpty()) {
            return;
        }

        Open();
        Focus();

        auto&& loadPath = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath());
        m_graphAsset = SR_UTILS_NS::Asset::Load<SR_FLUX_NS::FluxGraphAsset>(loadPath);

        if (!m_graphAsset || !m_graphAsset->GetGraph()) {
            SR_ERROR("FluxEditor::Inspect() : failed to load flux graph asset: {}", loadPath);
            m_graphAsset.Reset();
            return;
        }

        m_pGraph = m_graphAsset->GetGraph();

        m_nodeGraphEditor->ClearSelection();
        m_nodeGraphEditor->ResetEditor();
    }

    void FluxEditor::InspectEmbedded(SR_FLUX_NS::FluxGraph* pGraph) {
        m_runtime = {};
        m_executedNodes.clear();
        m_graphAsset.Reset();
        m_pGraph = pGraph;
        m_currentFile = SR_UTILS_NS::Path();
        m_previewCompiled = false;

        if (!m_pGraph) {
            return;
        }

        Open();
        Focus();

        m_nodeGraphEditor->ClearSelection();
        m_nodeGraphEditor->ResetEditor();
    }

    SR_FLUX_NS::FluxGraph* FluxEditor::GetGraph() const {
        auto&& pGraph = const_cast<SR_FLUX_NS::FluxGraph*>(m_pGraph.Get());
        /// редактор меняет узлы по ссылкам в обход методов графа
        if (pGraph) {
            pGraph->Invalidate();
        }
        return pGraph;
    }

    void* FluxEditor::ToUserData(const uint32_t value) {
        /// нулевой указатель означает отсутствие данных, поэтому значения смещены на единицу
        return reinterpret_cast<void*>(static_cast<uintptr_t>(value) + 1);
    }

    uint32_t FluxEditor::FromUserData(const void* pUserData) {
        return pUserData ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pUserData) - 1) : SR_UINT32_MAX;
    }

    bool FluxEditor::IsHoveredImpl() const {
        return Super::IsHoveredImpl() || (m_nodeGraphEditor && m_nodeGraphEditor->IsHovered());
    }

    bool FluxEditor::IsFocusedImpl() const {
        return Super::IsFocusedImpl() || (m_nodeGraphEditor && m_nodeGraphEditor->IsFocused());
    }

    void FluxEditor::DrawNodeEditor() {
        SR_TRACY_ZONE;

        if (!m_nodeGraphEditor) {
            return;
        }

        const auto size = SR_IMMEDIATE_GUI_NS::GetContentRegionAvail();

        if (SR_IMMEDIATE_GUI_NS::BeginChild("Node Editor")) {
            m_backgroundText = "Flux";
            if (m_graphAsset) {
                m_backgroundText += ": ";
                m_backgroundText += m_graphAsset->GetResourcePath().View();
            }
            else if (m_pGraph) {
                m_backgroundText += ": embedded";
            }

            SyncLogicToVisual();
            m_nodeGraphEditor->SetStyleType(SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::Graph);
            m_nodeGraphEditor->SetBackgroundText(m_backgroundText);
            m_nodeGraphEditor->SetSize(size);
            m_nodeGraphEditor->Draw();
            SyncVisualToLogic();
            ApplyPendingRemoves();

            SR_IMMEDIATE_GUI_NS::EndChild();
        }

        if (m_serializer && !SR_UTILS_NS::Input::Instance().GetKey(SR_UTILS_NS::KeyCode::MouseLeft)) {
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& cmd = new SR_CORE_NS::Commands::SerializableChange(pEngine, m_pGraph.DynamicCast<SR_UTILS_NS::SRClass>(), std::move(m_serializer));
            pEngine->GetCmdManager()->Store(cmd);
        }
    }

    void FluxEditor::SyncLogicToVisual() {
        SR_TRACY_ZONE;

        m_nodeGraphEditor->ResetEditor();

        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        m_nodeGraphEditor->SetSomethingChangedCallback([this]() {
            if (!m_serializer && m_pGraph) {
                m_previewCompiled = false;
                m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            }
        });

        m_nodeGraphEditor->SetBackgroundPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            DrawCreateNodeMenu(pos);
        });

        m_nodeGraphEditor->SetLinkDroppedCallback([this](SR_IMMEDIATE_GUI_NS::PinInstance& pin) {
            OnLinkDropped(pin);
        });

        m_nodeGraphEditor->SetLinkDroppedPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            DrawLinkDroppedMenu(pos);
        });

        m_nodeGraphEditor->SetNodeDeletedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            OnNodeDeleted(node);
        });

        m_nodeGraphEditor->SetLinkDeletedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            OnLinkDeleted(link);
        });

        m_nodeGraphEditor->SetLinkCreatedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            OnLinkCreated(link);
        });

        m_nodes.resize(pGraph->GetNodeCount());
        m_layouts.resize(pGraph->GetNodeCount());

        for (uint32_t nodeIndex = 0; nodeIndex < pGraph->GetNodeCount(); ++nodeIndex) {
            auto&& pNodeInstance = m_nodeGraphEditor->CreateNode();
            m_nodes[nodeIndex] = pNodeInstance;

            auto&& node = pGraph->GetNodes()[nodeIndex];
            node.SetUserData(pNodeInstance);

            if (!pNodeInstance) {
                continue;
            }

            auto&& layout = m_layouts[nodeIndex];
            BuildFluxNodeLayout(*pGraph, node.GetId(), layout);

            pNodeInstance->SetUserData(ToUserData(node.GetId()));
            pNodeInstance->SetPosition(node.GetPosition());
            pNodeInstance->SetTitle(layout.title);
            pNodeInstance->SetActive(m_executedNodes.exists(node.GetId()));

            for (auto&& pin : layout.inputs) {
                pNodeInstance->AddInputPin(pin.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(pin.pTypeInfo, pin.isFlow));
            }
            for (auto&& pin : layout.outputs) {
                pNodeInstance->AddOutputPin(pin.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(pin.pTypeInfo, pin.isFlow));
            }
        }

        m_brokenLinks.clear();
        for (uint32_t linkIndex = 0; linkIndex < pGraph->GetLinks().size(); ++linkIndex) {
            auto&& link = pGraph->GetLinks()[linkIndex];

            auto&& pSourceGraphNode = pGraph->GetNode(link.GetSourceNode());
            auto&& pTargetGraphNode = pGraph->GetNode(link.GetTargetNode());
            if (!pSourceGraphNode || !pTargetGraphNode) {
                SR_WARN("FluxEditor::SyncLogicToVisual() : link {} references an unknown node!", linkIndex);
                continue;
            }

            auto&& pSourceNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(pSourceGraphNode->GetUserData());
            auto&& pTargetNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(pTargetGraphNode->GetUserData());

            if (!pSourceNode || !pTargetNode) {
                continue;
            }

            if (link.GetSourcePin() >= pSourceNode->GetOutputs().size() || link.GetTargetPin() >= pTargetNode->GetInputs().size()) {
                SR_WARN("FluxEditor::SyncLogicToVisual() : link {} references an unknown pin! Link will be broken.", linkIndex);
                m_brokenLinks.emplace_back(link);
                continue;
            }

            if (auto&& pLinkInstance = pSourceNode->LinkTo(pTargetNode, link.GetSourcePin(), link.GetTargetPin())) {
                pLinkInstance->SetUserData(ToUserData(linkIndex));
            }
        }
    }

    void FluxEditor::SyncVisualToLogic() {
        SR_TRACY_ZONE;

        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        for (auto&& node : pGraph->GetNodes()) {
            if (auto&& pNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(node.GetUserData())) {
                node.SetPosition(pNode->GetPosition());
            }
        }

        for (auto&& link : m_brokenLinks) {
            pGraph->RemoveLink(link.GetSourceNode(), link.GetSourcePin(), link.GetTargetNode(), link.GetTargetPin());
        }
    }

    void FluxEditor::OnNodeTypeSelected(const SR_UTILS_NS::StringAtom type, const SR_MATH_NS::FVector2 pos) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        if (!m_serializer && m_pGraph) {
            m_serializer = SR_CORE_NS::Commands::CreateSerializer();
            SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            m_previewCompiled = false;
        }

        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_UTILS_NS::EnumReflector::FromString<SR_FLUX_NS::FluxGraphNodeType>(type));
        node.SetPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
        pGraph->AddNode(node);
    }

    void FluxEditor::DrawCreateNodeMenu(const SR_MATH_NS::FVector2& popupPos) {
        if (!GetGraph()) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
        SR_IMMEDIATE_GUI_NS::Separator();

        for (auto&& name : SR_UTILS_NS::EnumReflector::GetNames<SR_FLUX_NS::FluxGraphNodeType>()) {
            if (name == SR_UTILS_NS::EnumReflector::ToStringAtom(SR_FLUX_NS::FluxGraphNodeType::Unknown)) {
                continue;
            }

            if (!m_createNodeSearch.empty() && !SR_UTILS_NS::StringUtils::CheckSearchMatch(m_createNodeSearch, name.ToStringView())) {
                continue;
            }

            if (SR_IMMEDIATE_GUI_NS::MenuItem(name.c_str())) {
                OnNodeTypeSelected(name, popupPos);
            }
        }
    }

    void FluxEditor::OnLinkDropped(SR_IMMEDIATE_GUI_NS::PinInstance& pin) {
        m_droppedLinkPin = DroppedLinkPin();

        auto&& pNodeInstance = pin.GetNode();
        if (!pNodeInstance) {
            return;
        }

        m_droppedLinkPin.nodeId = FromUserData(pNodeInstance->GetUserData());
        m_droppedLinkPin.pinIndex = pNodeInstance->GetPinIndex(&pin);
        m_droppedLinkPin.isInput = pin.IsInput();
        m_droppedLinkPin.isFlow = pin.GetType().isFlow;

        /// класс объекта известен по типу выходного пина: сам объект либо Ref на него
        if (auto&& pType = pin.GetType().pType; pType && !pin.IsInput()) {
            if (pType->kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
                m_droppedLinkPin.className = pType->name;
            }
            else if (pType->kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && pType->pNext[0]) {
                m_droppedLinkPin.className = pType->pNext[0]->name;
            }
        }
    }

    void FluxEditor::DrawLinkDroppedMenu(const SR_MATH_NS::FVector2& popupPos) {
        auto&& pGraph = GetGraph();
        if (!pGraph || !pGraph->GetNode(m_droppedLinkPin.nodeId)) {
            SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
            return;
        }

        SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
        SR_IMMEDIATE_GUI_NS::Separator();

        auto&& isMatch = [this](SR_UTILS_NS::StringView name) {
            return m_createNodeSearch.empty() || SR_UTILS_NS::StringUtils::CheckSearchMatch(m_createNodeSearch, name);
        };

        auto&& pMeta = m_droppedLinkPin.isFlow ? nullptr : SR_UTILS_NS::Factory::Instance().GetType(m_droppedLinkPin.className);
        if (pMeta) {
            pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                if (!isMatch(property.GetName().ToStringView())) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("Get {}", property.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(SR_FLUX_NS::FluxGraphNodeType::ReadProperty);
                    node.SetCallable({ m_droppedLinkPin.className, property.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
                if (property.IsReadOnly()) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("Set {}", property.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(SR_FLUX_NS::FluxGraphNodeType::WriteProperty);
                    node.SetCallable({ m_droppedLinkPin.className, property.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
            });

            pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                if (!isMatch(method.GetName().ToStringView())) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("{}()", method.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(method.IsEvaluate() ? SR_FLUX_NS::FluxGraphNodeType::Evaluate : SR_FLUX_NS::FluxGraphNodeType::Invoke);
                    node.SetCallable({ m_droppedLinkPin.className, method.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
            });

            SR_IMMEDIATE_GUI_NS::Separator();
        }

        for (auto&& name : SR_UTILS_NS::EnumReflector::GetNames<SR_FLUX_NS::FluxGraphNodeType>()) {
            const auto type = SR_UTILS_NS::EnumReflector::FromString<SR_FLUX_NS::FluxGraphNodeType>(name);
            if (type == SR_FLUX_NS::FluxGraphNodeType::Unknown) {
                continue;
            }
            if (!isMatch(name.ToStringView())) {
                continue;
            }
            if (SR_IMMEDIATE_GUI_NS::MenuItem(name.c_str())) {
                SR_FLUX_NS::FluxGraphNode node;
                node.SetType(type);
                CreateNodeFromDroppedLink(node, popupPos);
            }
        }
    }

    void FluxEditor::CreateNodeFromDroppedLink(const SR_FLUX_NS::FluxGraphNode& node, const SR_MATH_NS::FVector2 pos) {
        auto&& pGraph = GetGraph();
        if (!pGraph || !pGraph->GetNode(m_droppedLinkPin.nodeId)) {
            return;
        }

        if (!m_serializer && m_pGraph) {
            m_serializer = SR_CORE_NS::Commands::CreateSerializer();
            SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            m_previewCompiled = false;
        }

        const uint32_t nodeId = pGraph->AddNode(node);
        pGraph->GetNode(nodeId)->SetPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));

        /// у нового узла ищется первый пин противоположного направления того же вида (flow/данные)
        FluxNodeLayout layout;
        BuildFluxNodeLayout(*pGraph, nodeId, layout);

        auto&& pins = m_droppedLinkPin.isInput ? layout.outputs : layout.inputs;
        uint32_t newPin = SR_UINT32_MAX;
        for (uint32_t i = 0; i < pins.size(); ++i) {
            if (pins[i].isFlow == m_droppedLinkPin.isFlow) {
                newPin = i;
                break;
            }
        }

        if (newPin != SR_UINT32_MAX) {
            SR_FLUX_NS::FluxGraphLink link;
            if (m_droppedLinkPin.isInput) {
                link.SetSourceNode(nodeId);
                link.SetSourcePin(newPin);
                link.SetTargetNode(m_droppedLinkPin.nodeId);
                link.SetTargetPin(m_droppedLinkPin.pinIndex);
                /// входной пин данных принимает только одно значение
                if (!m_droppedLinkPin.isFlow) {
                    pGraph->RemoveInputLink(m_droppedLinkPin.nodeId, m_droppedLinkPin.pinIndex);
                }
            }
            else {
                link.SetSourceNode(m_droppedLinkPin.nodeId);
                link.SetSourcePin(m_droppedLinkPin.pinIndex);
                link.SetTargetNode(nodeId);
                link.SetTargetPin(newPin);
                /// поток исполнения может уходить из выходного пина только в один узел
                if (m_droppedLinkPin.isFlow) {
                    pGraph->RemoveOutputLink(m_droppedLinkPin.nodeId, m_droppedLinkPin.pinIndex);
                }
            }
            pGraph->AddLink(link);
        }

        m_droppedLinkPin = DroppedLinkPin();
        SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
    }

    void FluxEditor::OnNodeDeleted(SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        const uint32_t nodeId = FromUserData(node.GetUserData());
        if (pGraph->GetNode(nodeId)) {
            m_pendingNodeRemoves.emplace_back(nodeId);
        }
    }

    void FluxEditor::OnLinkDeleted(SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        const uint32_t linkIndex = FromUserData(link.GetUserData());
        if (linkIndex < pGraph->GetLinks().size()) {
            m_pendingLinkRemoves.emplace_back(pGraph->GetLinks()[linkIndex]);
        }
    }

    void FluxEditor::ApplyPendingRemoves() {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            m_pendingNodeRemoves.clear();
            m_pendingLinkRemoves.clear();
            return;
        }

        for (auto&& link : m_pendingLinkRemoves) {
            pGraph->RemoveLink(link.GetSourceNode(), link.GetSourcePin(), link.GetTargetNode(), link.GetTargetPin());
        }
        m_pendingLinkRemoves.clear();

        for (auto&& nodeId : m_pendingNodeRemoves) {
            if (pGraph->GetNode(nodeId)) {
                pGraph->RemoveNode(nodeId);
            }
        }
        m_pendingNodeRemoves.clear();
    }

    void FluxEditor::OnLinkCreated(SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        auto&& pInputPin = link.GetInputPin();
        auto&& pOutputPin = link.GetOutputPin();

        if (!pInputPin || !pOutputPin) {
            return;
        }

        auto&& pTargetNodeInstance = pInputPin->GetNode();
        auto&& pSourceNodeInstance = pOutputPin->GetNode();

        const uint32_t targetNode = FromUserData(pTargetNodeInstance->GetUserData());
        const uint32_t sourceNode = FromUserData(pSourceNodeInstance->GetUserData());

        if (!pGraph->GetNode(targetNode) || !pGraph->GetNode(sourceNode)) {
            return;
        }

        const uint32_t targetPin = pTargetNodeInstance->GetPinIndex(pInputPin);
        const uint32_t sourcePin = pSourceNodeInstance->GetPinIndex(pOutputPin);

        /// входной пин данных принимает только одно значение, а вот входной flow-пин принимает
        /// сколько угодно связей - это и есть точка слияния ветвей исполнения
        if (!pInputPin->GetType().isFlow) {
            pGraph->RemoveInputLink(targetNode, targetPin);
        }

        /// поток исполнения может уходить из выходного пина только в один узел
        if (pOutputPin->GetType().isFlow) {
            pGraph->RemoveOutputLink(sourceNode, sourcePin);
        }

        SR_FLUX_NS::FluxGraphLink graphLink;
        graphLink.SetSourceNode(sourceNode);
        graphLink.SetSourcePin(sourcePin);
        graphLink.SetTargetNode(targetNode);
        graphLink.SetTargetPin(targetPin);

        pGraph->AddLink(graphLink);
    }

    /// ================================================ Панель свойств =================================================

    SR_FLUX_NS::FluxGraphNode* FluxEditor::GetSelectedNode() const {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return nullptr;
        }

        auto&& selectedNodes = m_nodeGraphEditor->GetSelectedNodes();
        if (selectedNodes.size() != 1) {
            return nullptr;
        }

        return pGraph->GetNode(FromUserData(selectedNodes.front()->GetUserData()));
    }

    void FluxEditor::DrawGraphPreviewCode() {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        if (!m_previewCompiled) {
            m_previewCompiled = true;
            if (auto&& program = pGraph->Compile()) {
                program->SaveToString(m_previewCode);
                SR_UTILS_NS::StringUtils::Instance().SplitView(m_previewCode, "\n", m_previewCodeLines);
            }
            else {
                m_previewCodeLines.clear();
                m_previewCodeLines.emplace_back("Compilation failed!");
            }
        }

        if (SR_IMMEDIATE_GUI_NS::Button("Copy to clipboard")) {
            SR_PLATFORM_NS::TextToClipboard(m_previewCode);
        }

        for (auto&& line : m_previewCodeLines) {
            m_previewLine = line;
            SR_IMMEDIATE_GUI_NS::Text("%s", m_previewLine.c_str());
        }
    }

    void FluxEditor::DrawInspectPanel() {
        if (!m_pGraph) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Open a flux graph to start editing.");
            return;
        }

        if (m_skipInspect) {
            m_skipInspect = false;
            return;
        }

        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::FrameRounding, 0.0f);
        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::ItemSpacing, SR_MATH_NS::FVector2());

        if (SR_IMMEDIATE_GUI_NS::BeginTabBar("InspectorTabs")) {
            if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Inspector")) {
                if (auto&& pNode = GetSelectedNode()) {
                    DrawNodeInspector(*pNode);
                }
                else {
                    DrawGraphInspector();
                }
                SR_IMMEDIATE_GUI_NS::EndTabItem();
            }
            if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Preview code")) {
                DrawGraphPreviewCode();
                SR_IMMEDIATE_GUI_NS::EndTabItem();
            }
            SR_IMMEDIATE_GUI_NS::EndTabBar();
        }

        SR_IMMEDIATE_GUI_NS::PopStyleVar(2);
    }

    void FluxEditor::DrawNodeInspector(SR_FLUX_NS::FluxGraphNode& node) {
        SR_IMMEDIATE_GUI_NS::Text("Node properties");
        SR_IMMEDIATE_GUI_NS::Separator();

        const auto type = node.GetType();

        SR_IMMEDIATE_GUI_NS::Text("Type: %s", SR_UTILS_NS::EnumReflector::ToStringAtom(type).c_str());

        if (HasName(type) && !IsVariableNode(type)) {
            m_nameBuffer = node.GetName();
            if (SR_IMMEDIATE_GUI_NS::InputText("Name", &m_nameBuffer)) {
                node.SetName(SR_UTILS_NS::StringAtom(m_nameBuffer));
            }
        }

        if (IsVariableNode(type)) {
            DrawVariableSelector(node);
        }

        if (HasCallable(type)) {
            DrawCallableInspector(node);
        }

        if (type == SR_FLUX_NS::FluxGraphNodeType::Constant) {
            DrawConstantInspector(node);
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::Cast) {
            DrawCastInspector(node);
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::ReadProperty || type == SR_FLUX_NS::FluxGraphNodeType::WriteProperty) {
            DrawPropertyInspector(node);
        }
    }

    void FluxEditor::DrawPropertyInspector(SR_FLUX_NS::FluxGraphNode& node) {
        /// класс объекта хранится в callable.object, имя свойства - в callable.function
        const auto callable = node.GetCallable();

        m_objectBuffer = callable.object;
        if (SR_IMMEDIATE_GUI_NS::InputText("Class", &m_objectBuffer)) {
            node.SetCallable({ SR_UTILS_NS::StringAtom(m_objectBuffer), callable.function });
        }

        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(node.GetCallable().object);
        if (!pMeta) {
            m_functionBuffer = callable.function;
            if (SR_IMMEDIATE_GUI_NS::InputText("Property", &m_functionBuffer)) {
                node.SetCallable({ node.GetCallable().object, SR_UTILS_NS::StringAtom(m_functionBuffer) });
            }
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetCallable().object.c_str());
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Property", callable.function.c_str())) {
            pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(property.GetName().c_str(), property.GetName() == callable.function)) {
                    node.SetCallable({ node.GetCallable().object, property.GetName() });
                }
            });
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (!node.GetCallable().function.empty() && !pMeta->FindProperty(node.GetCallable().function)) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Property is not found!");
        }
    }

    void FluxEditor::DrawCastInspector(SR_FLUX_NS::FluxGraphNode& node) {
        /// целевой тип каста хранится в имени узла
        m_castTypeBuffer = node.GetName();
        if (SR_IMMEDIATE_GUI_NS::InputText("Target type", &m_castTypeBuffer)) {
            node.SetName(SR_UTILS_NS::StringAtom(m_castTypeBuffer));
        }

        if (node.GetName().empty()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Target type is not specified!");
            return;
        }

        if (!SR_UTILS_NS::Factory::Instance().GetType(node.GetName())) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetName().c_str());
            return;
        }

        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "On success the flow goes to \"Exec\", otherwise to \"Cast Failed\".");
    }

    void FluxEditor::DrawCallableInspector(SR_FLUX_NS::FluxGraphNode& node) {
        const auto callable = node.GetCallable();

        m_objectBuffer = callable.object;
        if (SR_IMMEDIATE_GUI_NS::InputText("Object", &m_objectBuffer)) {
            node.SetCallable({ SR_UTILS_NS::StringAtom(m_objectBuffer), callable.function });
        }

        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(node.GetCallable().object);
        if (!pMeta) {
            m_functionBuffer = callable.function;
            if (SR_IMMEDIATE_GUI_NS::InputText("Function", &m_functionBuffer)) {
                node.SetCallable({ node.GetCallable().object, SR_UTILS_NS::StringAtom(m_functionBuffer) });
            }
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetCallable().object.c_str());
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Function", callable.function.c_str())) {
            pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(method.GetName().c_str(), method.GetName() == callable.function)) {
                    node.SetCallable({ node.GetCallable().object, method.GetName() });
                }
            });
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (auto&& pMethod = node.GetCallable().FindMethodMeta()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Arguments: %u, returns: %s",
                pMethod->GetParamsCount(), pMethod->HasReturn() ? "yes" : "no"
            );
        }
        else if (!node.GetCallable().function.empty()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Method is not found!");
        }
    }

    void FluxEditor::DrawVariableSelector(SR_FLUX_NS::FluxGraphNode& node) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Variable", node.GetName().c_str())) {
            for (auto&& [name, value] : pGraph->GetVariables()) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(name.c_str(), name == node.GetName())) {
                    node.SetName(name);
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (pGraph->GetVariables().count(node.GetName()) == 0) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Variable is not declared in the graph!");
        }
    }

    void FluxEditor::DrawConstantInspector(SR_FLUX_NS::FluxGraphNode& node) {
        auto&& constant = node.GetConstantMutable();

        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
        const float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;

        PropertyDrawerContext context(&constant);
        context.openedByDefault = true;
        context.lineHeight = lineHeight;
        context.axisButtonWidth = context.lineHeight;
        context.spaceWidth = windowWidth;
        context.fieldHeight = lineHeight;
        context.fieldTitleWidth = windowWidth * 0.3f;
        context.fieldWidth = windowWidth * 0.7f;
        context.noHeader = true;

        context.onBeforeChangeCallback = [this](bool) {
            if (!m_serializer && m_pGraph) {
                m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
                m_previewCompiled = false;
            }
        };
        m_valueDrawers.back()->Draw(context);
    }

    void FluxEditor::OnKeyDown(const SR_UTILS_NS::KeyboardInputData* data) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        switch (data->GetKeyCode()) {
            case SR_UTILS_NS::KeyCode::C: {
                if (IsKeyPressed(SR_UTILS_NS::KeyCode::LCtrl)) {
                    CopySelectedNodes();
                }
                break;
            }
            case SR_UTILS_NS::KeyCode::V: {
                if (IsKeyPressed(SR_UTILS_NS::KeyCode::LCtrl)) {
                    PasteNodes();
                }
                break;
            }
            default:
                break;
        }

        Super::OnKeyDown(data);
    }

    void FluxEditor::CopySelectedNodes() {
        auto&& pGraph = GetGraph();
        if (!pGraph || !m_nodeGraphEditor) {
            return;
        }

        SR_UTILS_NS::Vector<const SR_FLUX_NS::FluxGraphNode*> selectedNodes;

        for (auto&& pNodeInstance : m_nodeGraphEditor->GetSelectedNodes()) {
            if (auto&& pNode = pGraph->GetNode(FromUserData(pNodeInstance->GetUserData()))) {
                selectedNodes.emplace_back(pNode);
            }
        }

        SR_FLUX_NS::FluxGraphClipboard::Copy(*pGraph, selectedNodes);
    }

    void FluxEditor::PasteNodes() {
        auto&& pGraph = GetGraph();
        if (!pGraph || !m_nodeGraphEditor || !SR_FLUX_NS::FluxGraphClipboard::HasData()) {
            return;
        }

        const bool hadSerializer = m_serializer != nullptr;
        if (!m_serializer && m_pGraph) {
            m_serializer = SR_CORE_NS::Commands::CreateSerializer();
            SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
        }

        /// центр вставляемой группы попадает под курсор
        const auto pastePosition = m_nodeGraphEditor->ScreenToCanvas(SR_IMMEDIATE_GUI_NS::GetMousePos());

        if (SR_FLUX_NS::FluxGraphClipboard::Paste(*pGraph, pastePosition).empty()) {
            if (!hadSerializer) {
                m_serializer.reset();
            }
            return;
        }

        /// выделение указывает на узлы, существовавшие до вставки, поэтому сбрасывается
        m_nodeGraphEditor->ClearSelection();
        m_previewCompiled = false;
    }

    void FluxEditor::DrawGraphInspector() {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::Text("Graph variables");
        SR_IMMEDIATE_GUI_NS::Separator();

        SR_UTILS_NS::StringAtom variableToRemove;

        uint32_t index = 0;
        for (auto&& [name, value] : pGraph->GetVariables()) {
            SR_IMMEDIATE_GUI_NS::PushID(name.c_str());

            if (SR_IMMEDIATE_GUI_NS::Button("X")) {
                variableToRemove = name;
            }
            SR_IMMEDIATE_GUI_NS::SameLine();

            const float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;

            if (SR_IMMEDIATE_GUI_NS::CollapsingHeader(name.c_str(), SR_IMMEDIATE_GUI_NS::TreeNodeFlags::None)) {
                const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
                SR_IMMEDIATE_GUI_NS::Dummy(SR_MATH_NS::FVector2(windowWidth * 0.1f, 0.0f));
                SR_IMMEDIATE_GUI_NS::SameLine();
                SR_IMMEDIATE_GUI_NS::BeginGroup();
                const float_t groupWidth = windowWidth * 0.9f;

                PropertyDrawerContext context(&value);
                context.openedByDefault = true;
                context.lineHeight = lineHeight;
                context.customDisplayName = name;
                context.axisButtonWidth = context.lineHeight;
                context.spaceWidth = groupWidth;
                context.fieldHeight = lineHeight;
                context.fieldTitleWidth = groupWidth * 0.3f;
                context.fieldWidth = groupWidth * 0.7f;
                context.noHeader = true;

                context.onBeforeChangeCallback = [this](bool) {
                    if (!m_serializer && m_pGraph) {
                        m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                        SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
                        m_previewCompiled = false;
                    }
                };
                if (m_valueDrawers.size() <= index) {
                    m_valueDrawers.resize(index + 1);
                }
                if (!m_valueDrawers[index]) {
                    m_valueDrawers[index] = new ValuePropertyDrawer();
                    continue;
                }
                m_valueDrawers[index]->Draw(context);
                SR_IMMEDIATE_GUI_NS::EndGroup();
            }
            SR_IMMEDIATE_GUI_NS::PopID();
            index++;
        }

        if (!variableToRemove.empty()) {
            pGraph->GetVariables().erase(variableToRemove);
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        SR_IMMEDIATE_GUI_NS::InputText("##NewVariable", &m_newVariableName);
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("Add Variable")) {
            if (!m_newVariableName.empty()) {
                pGraph->GetVariables().emplace(SR_UTILS_NS::StringAtom(m_newVariableName), SR_UTILS_NS::Reflection::Value());
                m_newVariableName.clear();
            }
        }

        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Select a node to edit its properties.");
    }

    /// ================================================= Верхняя панель ================================================

    void FluxEditor::TopPanelSave() {
        if (!m_graphAsset) {
            return;
        }

        if (!m_graphAsset->SaveAsset()) {
            SR_ERROR("FluxEditor::TopPanelSave() : failed to save asset \"{}\"!", m_graphAsset->GetResourcePath());
        }
    }

    void FluxEditor::TopPanelOpen() {
        auto&& path = SR_UTILS_NS::FileDialog::Instance().OpenDialog(
            SR_UTILS_NS::ResourceManager::Instance().GetResPath(),
            { { "Flux", "flux" } }
        );

        if (path.empty()) {
            return;
        }

        Inspect(path);
    }

    void FluxEditor::Execute() {
        if (!m_pGraph) {
            return;
        }

        auto&& program = m_pGraph->Compile();
        if (!program) {
            SR_ERROR("FluxEditor::Execute() : failed to compile graph!");
            return;
        }
        const SR_FLUX_NS::FluxProgram* pProgram = &program.value();

        SR_UTILS_NS::String programStr;
        pProgram->SaveToString(programStr);
        SR_LOG("FluxEditor::Execute() : compiled program:\n{}", programStr);

        if (pProgram->labels.empty()) {
            SR_WARN("FluxEditor::Execute() : graph has no events to execute!");
            return;
        }

        SR_FLUX_NS::FluxRuntime runtime(pProgram);
        if (!runtime.Initialize()) {
            SR_ERROR("FluxEditor::Execute() : failed to initialize runtime!");
            return;
        }

        const SR_UTILS_NS::String& labelName = pProgram->labels.front().name;
        SR_LOG("FluxEditor::Execute() : emitting event \"{}\"...", labelName);

        runtime.Emit(labelName, {}, Utils::Flux::UpdateMode::Any);

        /// программа исполняется по тикам, поэтому крутим её до завершения всех точек входа
        for (uint32_t tick = 0; tick < 16 && !runtime.m_executions.empty(); ++tick) {
            runtime.Update(runtime.m_tickDuration, Utils::Flux::UpdateMode::Update);
            runtime.Update(runtime.m_tickDuration, Utils::Flux::UpdateMode::FixedUpdate);
        }
    }
}
