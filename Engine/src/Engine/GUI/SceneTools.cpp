//
// Created by Monika on 21.03.2024.
//

#include <Engine/GUI/SceneTools.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/World/EngineScene.h>
#include <Engine/Engine.h>

#include <Graphics/GUI/WidgetManager.h>
#include <Graphics/Render/RenderContext.h>
#include <Graphics/Render/RenderScene.h>
#include <Graphics/Render/ShaderGlobals.h>

#include <Physics/PhysicsLib.h>
#include <Physics/LibraryImpl.h>

#include <Scripting/Base/ScriptSystem.h>

#include <Utils/Common/StoreUtils.h>

#include <Enum/GizmoOperation.hpp>

#include <Codegen/SceneTools.generated.hpp>

namespace SR_CORE_GUI_NS {
    void SceneTools::Init() {
        m_gizmoOperationFlag = SR_GRAPH_UI_NS::GizmoOperation::TranslateAll;

        UpdateGridDistance();

        AddElement("L")
            .SetIsActive([this]() { return m_gizmoMode == SR_GRAPH_UI_NS::GizmoMode::Local; })
            .SetOnClick([this](bool isActive) {
                if (isActive) { SetGizmoMode(SR_GRAPH_UI_NS::GizmoMode::Global); }
                else { SetGizmoMode(SR_GRAPH_UI_NS::GizmoMode::Local); }
            });

        AddElement("T")
            .SetIsActive([this]() { return m_gizmoOperationFlag & SR_GRAPH_UI_NS::GizmoOperation::Translate; })
            .SetOnClick([this](bool isActive) {
                if (isActive) { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::None); }
                else { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Translate); }
            });

        AddElement("R")
            .SetIsActive([this]() { return m_gizmoOperationFlag & SR_GRAPH_UI_NS::GizmoOperation::Rotate; })
            .SetOnClick([this](bool isActive) {
                if (isActive) { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::None); }
                else { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Rotate); }
            });

        AddElement("S")
            .SetIsActive([this]() { return m_gizmoOperationFlag & SR_GRAPH_UI_NS::GizmoOperation::Scale; })
            .SetOnClick([this](bool isActive) {
                if (isActive) { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::None); }
                else { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Scale); }
            });

        AddElement("B")
            .SetIsActive([this]() { return m_gizmoOperationFlag & SR_GRAPH_UI_NS::GizmoOperation::Bounds; })
            .SetOnClick([this](bool isActive) {
                if (isActive) { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::None); }
                else { SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Bounds); }
            });

        AddElement("Grid")
            .SetIsActive([this]() { return m_isGridEnabled; })
            .SetOnClick([this](bool isActive) {
                m_isGridEnabled = !isActive;
                UpdateGridDistance();
            })
            .SetWidth(50.f)
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        AddElement("Connect PVD")
            .SetIsActive([]() { return false; })
            .SetOnClick([](bool isActive) {
                auto&& pLibrary = SR_PHYSICS_NS::PhysicsLibrary::Instance().GetActiveLibrary(SR_UTILS_NS::Measurement::Space3D);
                if (pLibrary) {
                    pLibrary->ConnectPVD();
                }
            })
            .SetWidth(120.f)
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        AddElement()
            .SetCustomDraw([this](auto&& pElement) {
                SR_IMMEDIATE_GUI_NS::PushItemWidth(150.f * SR_IMMEDIATE_GUI_NS::GetDpiScale());

                if (SR_IMMEDIATE_GUI_NS::BeginCombo("View Mode", SR_UTILS_NS::EnumReflector::ToStringAtom(m_viewMode).c_str())) {
                    auto&& names = SR_UTILS_NS::EnumReflector::GetNames<EditorSceneViewMode>();
                    for (auto&& name : names) {
                        if (SR_IMMEDIATE_GUI_NS::Selectable(name.c_str())) {
                            SR_IMMEDIATE_GUI_NS::SetItemDefaultFocus();
                            m_viewMode = SR_UTILS_NS::EnumReflector::FromString<EditorSceneViewMode>(name);
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::EndCombo();
                }
            })
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        AddElement("Re-Draw")
            .SetIsActive([]() { return false; })
            .SetOnClick([&](bool isActive) {
                GetRenderScene()->GetPipeline()->SetDirty(true);
            })
            .SetWidth(80.f)
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        AddElement()
            .SetCustomDraw([this](auto&& pElement) {
                SR_IMMEDIATE_GUI_NS::PushItemWidth(150.f * SR_IMMEDIATE_GUI_NS::GetDpiScale());

                auto optionFn = [this](SR_UTILS_NS::StringAtom macro, const char* label) {
                    auto&& pContext = GetRenderScene()->GetContext();
                    bool value = pContext->IsMacroDefined(macro);
                    if (value) {
                        SR_IMMEDIATE_GUI_NS::PushStyleColor(SR_IMMEDIATE_GUI_NS::StyleColor::Text, SR_MATH_NS::FColor::Green());
                    }
                    if (SR_IMMEDIATE_GUI_NS::Selectable(label)) {
                        pContext->SwitchMacro(macro, !value);
                        pContext->ReloadShaders();
                    }
                    if (value) {
                        SR_IMMEDIATE_GUI_NS::PopStyleColor();
                    }
                };

                if (SR_IMMEDIATE_GUI_NS::BeginCombo("##Options", "Options")) {
                    {
                        if (SR_IMMEDIATE_GUI_NS::Button("Camera Speed", SR_MATH_NS::FVector2(6.f * SR_IMMEDIATE_GUI_NS::GetFontSize(), 0))) {
                            m_cameraVelocityFactor = 1.f;
                        }

                        SR_IMMEDIATE_GUI_NS::SameLine();

                        if (SR_IMMEDIATE_GUI_NS::SliderFloat("##Camera Speed", &m_cameraVelocityFactor, 0.01f, 10.f)) {
                            SR_IMMEDIATE_GUI_NS::SetItemDefaultFocus();
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::Separator();

                    {
                        float_t gameSpeed = static_cast<EditorGUI*>(GetManager())->GetEngine()->GetEngineScene()->GetSpeed();

                        if (SR_IMMEDIATE_GUI_NS::Button("Game Speed", SR_MATH_NS::FVector2(6.f * SR_IMMEDIATE_GUI_NS::GetFontSize(), 0))) {
                            gameSpeed = 1.f;
                            static_cast<EditorGUI*>(GetManager())->GetEngine()->GetEngineScene()->SetSpeed(1.f);
                        }

                        SR_IMMEDIATE_GUI_NS::SameLine();

                        if (SR_IMMEDIATE_GUI_NS::SliderFloat("##Game Speed", &gameSpeed, 0.0f, 5.f)) {
                            SR_IMMEDIATE_GUI_NS::SetItemDefaultFocus();
                            static_cast<EditorGUI*>(GetManager())->GetEngine()->GetEngineScene()->SetSpeed(gameSpeed);
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::Separator();

                    {
                        if (SR_IMMEDIATE_GUI_NS::Button("Grid Distance", SR_MATH_NS::FVector2(6.f * SR_IMMEDIATE_GUI_NS::GetFontSize(), 0))) {
                            m_gridDistance = 100.f;
                            UpdateGridDistance();
                        }

                        SR_IMMEDIATE_GUI_NS::SameLine();

                        if (SR_IMMEDIATE_GUI_NS::SliderFloat("##Grid Distance", &m_gridDistance, 0.f, 1000.f)) {
                            SR_IMMEDIATE_GUI_NS::SetItemDefaultFocus();
                            UpdateGridDistance();
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::Separator();

                    SR_IMMEDIATE_GUI_NS::Checkbox("Attach to camera", &m_attachToCamera);
                    if (m_attachToCamera) {
                        auto&& pRenderScene = GetRenderScene();
                        int32_t maxCameraIndex = SR_MAX(pRenderScene ? static_cast<int32_t>(pRenderScene->GetCameras().size()) - 1 : 0, 0);
                        if (SR_IMMEDIATE_GUI_NS::SliderInt("Attach camera index", &m_attachCameraIndex, 0, maxCameraIndex)) {
                            SR_IMMEDIATE_GUI_NS::SetItemDefaultFocus();
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::Separator();

                    {
                        const bool debugDrawEnabled = SR_UTILS_NS::StoreUtils::User::GetBool("DebugDraw", true);
                        if (debugDrawEnabled) {
                            SR_IMMEDIATE_GUI_NS::PushStyleColor(SR_IMMEDIATE_GUI_NS::StyleColor::Text, SR_MATH_NS::FColor::Green());
                        }
                        if (SR_IMMEDIATE_GUI_NS::Selectable("Debug draw")) {
                            SR_UTILS_NS::StoreUtils::User::SetBool("DebugDraw", !debugDrawEnabled);
                            SR_UTILS_NS::StoreUtils::Storage::Instance().Save();
                            GetRenderScene()->SetDirty();
                        }
                        if (debugDrawEnabled) {
                            SR_IMMEDIATE_GUI_NS::PopStyleColor();
                        }
                    }

                    SR_IMMEDIATE_GUI_NS::Separator();

                    optionFn("SR_DEFINE_DEBUG_CASCADED_SHADOW_MAP_PASS", "Debug shadow cascades");

                    SR_IMMEDIATE_GUI_NS::Separator();

                    optionFn("SR_DEFINE_DEBUG_NORMALS", "Normals");

                    SR_IMMEDIATE_GUI_NS::Separator();

                    optionFn("SR_DEFINE_WIREFRAME", "Wireframe");

                    SR_IMMEDIATE_GUI_NS::Separator();

                    optionFn("SR_LINEARIZE_DEPTH_CASCADES", "Linearize depth cascades");

                    SR_IMMEDIATE_GUI_NS::Separator();

                    optionFn("SR_DEBUG_MOTION_VECTORS", "Motion vectors");

                    SR_IMMEDIATE_GUI_NS::Separator();

                    const SR_UTILS_NS::StringAtom gizmoId = "SCENE_GIZMO_ENABLED";
                    const bool isGizmoEnabled = SR_UTILS_NS::StoreUtils::Temp::GetBool(gizmoId, true);
                    if (isGizmoEnabled) {
                        SR_IMMEDIATE_GUI_NS::PushStyleColor(SR_IMMEDIATE_GUI_NS::StyleColor::Text, SR_MATH_NS::FColor::Green());
                    }
                    if (SR_IMMEDIATE_GUI_NS::Selectable("Gizmo")) {
                        SR_UTILS_NS::StoreUtils::Temp::SetBool(gizmoId, !isGizmoEnabled);
                    }
                    if (isGizmoEnabled) {
                        SR_IMMEDIATE_GUI_NS::PopStyleColor();
                    }


                    SR_IMMEDIATE_GUI_NS::EndCombo();
                }
            })
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        AddElement()
            .SetCustomDraw([](auto&& pElement) {
                const auto scriptsState = SR_SCRIPTING_NS::ScriptSystem::Instance().GetState();
                const bool hasErrors = SR_SCRIPTING_NS::ScriptSystem::Instance().HasErrors();

                switch (scriptsState) {
                    case Scripting::ScriptSystemState::InitialAnalyse:
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Yellow(), "Scripts: Initial analysis...");
                        break;
                    case Scripting::ScriptSystemState::CheckModules:
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Yellow(), "Scripts: Checking modules...");
                        break;
                    case Scripting::ScriptSystemState::Codegen:
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Yellow(), "Scripts: Generating code...");
                        break;
                    case Scripting::ScriptSystemState::Compiling:
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Yellow(), "Scripts: Compiling...");
                        break;
                    case Scripting::ScriptSystemState::Reloading:
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Yellow(), "Scripts: Reloading...");
                        break;
                    default: {
                        if (hasErrors) {
                            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Red(), "Scripts: Errors");
                        } else {
                            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor::Green(), "Scripts: OK");
                        }
                        break;
                    }
                }
            })
            .SetItemSpacing(SR_MATH_NS::FVector2(10.f, 0.f));

        Super::Init();
    }

    void SceneTools::SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation operation) {
        m_gizmoOperationFlag &= ~SR_GRAPH_UI_NS::GizmoOperation::Translate;
        m_gizmoOperationFlag &= ~SR_GRAPH_UI_NS::GizmoOperation::Rotate;
        m_gizmoOperationFlag &= ~SR_GRAPH_UI_NS::GizmoOperation::Scale;
        m_gizmoOperationFlag &= ~SR_GRAPH_UI_NS::GizmoOperation::Bounds;

        if (operation != SR_GRAPH_UI_NS::GizmoOperation::None) {
            m_gizmoOperationFlag |= operation;
        }

        if (auto&& pGizmo = FindGizmo()) {
            pGizmo->StopBoundsEdit();
            pGizmo->SetOperation(m_gizmoOperationFlag);
        }
    }

    void SceneTools::SetGizmoMode(SR_GRAPH_UI_NS::GizmoMode mode) {
        m_gizmoMode = mode;

        if (auto&& pGizmo = FindGizmo()) {
            pGizmo->SetMode(m_gizmoMode);
        }
    }

    void SceneTools::UpdateGridDistance() const {
        SR_GRAPH_NS::ShaderGlobals::Instance().SetFloat("gridDistance", m_isGridEnabled ? m_gridDistance : 0.f);
    }

    SR_HTYPES_NS::Ref<SR_CORE_GUI_NS::EditorGizmo> SceneTools::FindGizmo() const {
        auto&& pEditor = dynamic_cast<SR_CORE_GUI_NS::EditorGUI*>(GetManager());
        if (!pEditor) {
            return nullptr;
        }

        auto&& pScene = pEditor->GetEngine()->GetScene();
        if (!pScene) {
            return nullptr;
        }

        auto&& pGizmoGameObject = pScene->Find("Editor gizmo");
        if (!pGizmoGameObject) {
            return nullptr;
        }

        return pGizmoGameObject->GetComponent<SR_CORE_GUI_NS::EditorGizmo>();
    }

    void SceneTools::OnKeyDown(const SR_UTILS_NS::KeyboardInputData* pData) {
        switch (pData->GetKeyCode()) {
            case SR_UTILS_NS::KeyCode::_1: SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::None); break;
            case SR_UTILS_NS::KeyCode::_2: SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Translate); break;
            case SR_UTILS_NS::KeyCode::_3: SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Rotate); break;
            case SR_UTILS_NS::KeyCode::_4: SetGizmoOperation(SR_GRAPH_UI_NS::GizmoOperation::Scale); break;
            default:
                break;
        }
        Super::OnKeyDown(pData);
    }
}
