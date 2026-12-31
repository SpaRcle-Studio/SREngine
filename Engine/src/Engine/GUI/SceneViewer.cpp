//
// Created by Monika on 11.02.2022.
//

#include <Engine/Engine.h>
#include <Engine/GUI/SceneTools.h>
#include <Engine/GUI/SceneViewer.h>
#include <Engine/GUI/Hierarchy.h>
#include <Engine/GUI/EditorCamera.h>
#include <Engine/GUI/EditorGizmo.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/SelectionBox.h>

#include <Graphics/Material/UniqueMaterial.h>
#include <Graphics/Types/Camera.h>
#include <Graphics/Types/Framebuffer.h>
#include <Graphics/Types/SkyboxComponent.h>
#include <Graphics/Window/Window.h>
#include <Graphics/Render/RenderContext.h>
#include <Graphics/Types/Geometry/Mesh3D.h>
#include <Graphics/Render/RenderTechnique.h>
#include <Graphics/Pass/ColorBufferPass.h>
#include <Graphics/Lighting/DirectionalLight.h>
#include <Graphics/Render/RenderScene.h>
#include <Graphics/Overlay/Overlay.h>

#include <Physics/Utils/Utils.h>
#include <Physics/3D/Rigidbody3D.h>

#include <Audio/Types/AudioListener.h>

#include <Utils/TypeTraits/Factory.h>
#include <Utils/Game/CameraFlyMover.h>
#include <Utils/Input/InputSystem.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/Common/Features.h>
#include <Utils/Common/StringAtomLiterals.h>
#include <Utils/World/SceneLogic.h>
#include <Utils/Platform/Platform.h>
#include <Utils/Serialization/SerializationFlags.h>
#include <Utils/Resources/Xml.h>

#include <Codegen/SceneViewer.generated.hpp>

namespace SR_CORE_GUI_NS {
    SceneViewer::SceneViewer()
        : Widget("Scene")
    { }

    SceneViewer::~SceneViewer() {
        Enable(false);
    }

    void SceneViewer::Draw() {
        if (!m_scene) {
            return;
        }

        /// что-то пошло не так, потеряли камеру
        if (m_enabled && !m_camera) {
            SetCameraEnabled(true);
            SetGizmoEnabled(m_isGizmoEnabled);
        }

        if (m_enabled && (!m_platform || !m_skybox || !m_directionalLight) && m_isPrefab) {
            m_directionalLight = m_scene->Find("PREFAB_DIRECTIONAL_LIGHT"_atom).DynamicCast<SR_UTILS_NS::GameObject>();
            if (!m_directionalLight) {
                m_directionalLight = m_scene->InstanceGameObject("PREFAB_DIRECTIONAL_LIGHT"_atom);
                m_directionalLight->AddComponent<SR_GRAPH_NS::DirectionalLight>();
                m_directionalLight->GetTransform()->SetRotation(60, -45, 0);
                m_directionalLight->AddSerializationFlags(SR_UTILS_NS::SerializationFlags::DontSave);
                m_directionalLight->AddEditorFlags(SR_UTILS_NS::EditorFlags::Hidden);
            }

            m_platform = m_scene->Find("PREFAB_PLATFORM"_atom).DynamicCast<SR_UTILS_NS::GameObject>();
            if (!m_platform) {
                m_platform = m_scene->InstanceFromFile("Engine/Models/plane_extended.obj").DynamicCast<SR_UTILS_NS::GameObject>();
            }

            m_skybox = m_scene->Find("PREFAB_SKYBOX").DynamicCast<SR_UTILS_NS::GameObject>();
            if (!m_skybox) {
                m_skybox = m_scene->InstanceGameObject("PREFAB_SKYBOX");

                if (auto&& pSkyboxComponent = m_skybox->AddComponent<SR_GTYPES_NS::SkyboxComponent>()) {
                    pSkyboxComponent->SetParams("Engine/Skyboxes/Gray.png", "Engine/Shaders/skybox.srsl", false);
                }

                m_skybox->AddSerializationFlags(SR_UTILS_NS::SerializationFlags::DontSave);
                m_skybox->AddEditorFlags(SR_UTILS_NS::EditorFlags::Hidden);
            }

            if (m_platform) {
                m_platform->SetName("PREFAB_PLATFORM");

                if (auto&& pRigidbody = m_platform->AddComponent<SR_PTYPES_NS::Rigidbody3D>()) {
                    auto&& pCollider = pRigidbody->AddCollider(SR_PHYSICS_NS::ShapeType::Box3D);
                    pCollider->SetSize(SR_MATH_NS::FVector3(1.f, 0.01f, 1.f));
                    pRigidbody->SetIsStatic(true);
                }

                m_platform->AddSerializationFlags(SR_UTILS_NS::SerializationFlags::DontSave);
                if (!m_platform->GetChildren().empty()) {
                    if (auto&& pMesh = m_platform->GetChildren()[0]->GetComponent<SR_GTYPES_NS::Mesh3D>()) {
                        pMesh->SetMaterial(GetContext()->GetDefaultMaterial());
                    }
                }
                m_platform->GetTransform()->SetScale(6.f, 1.f, 6.f);
                m_platform->AddEditorFlags(SR_UTILS_NS::EditorFlags::Hidden);
            }
        }

        if (!m_camera) {
            m_camera = m_scene->Find("Editor camera"_atom).DynamicCast<SR_UTILS_NS::GameObject>();
        }

        if (!m_camera) {
            return;
        }

        auto&& pCamera = m_camera->GetComponent<EditorCamera>();
        if (!pCamera) {
            SR_WARN("SceneViewer::Draw() : editor camera component not found!");
            return;
        }

        SR_IMMEDIATE_GUI_NS::BeginGroup();

        for (auto&& pSubWidget : m_subWidgets) {
            pSubWidget->DrawAsSubWindow();
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        if (auto&& pFrameBuffer = GetContext()->FindFramebuffer("SceneView"_atom, pCamera.Get())) {
            m_id = pFrameBuffer->GetColorTexture(0, pFrameBuffer->GetPipeline()->GetCurrentImageIndex());
        }
        else {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f), "Framebuffer not found!");
            m_id = SR_ID_INVALID;
        }

        const static SR_UTILS_NS::StringAtom firstFrameKey = "IsFirstFrame";
        if (!SR_UTILS_NS::StoreUtils::Temp::GetBool(firstFrameKey)) {
            if (SR_IMMEDIATE_GUI_NS::BeginChild("ViewerTexture")) {
                m_windowSize = SR_MATH_NS::Vector2(static_cast<int32_t>(SR_IMMEDIATE_GUI_NS::GetWindowSize().x), static_cast<int32_t>(SR_IMMEDIATE_GUI_NS::GetWindowSize().y));

                if (!UpdateViewSize() && pCamera && m_id != SR_ID_INVALID && pCamera->IsActive())
                {
                    if (GetSubWidget<SceneTools>()->GetViewMode() == EditorSceneViewMode::WindowSize) {
                        DrawTexture(m_windowSize, m_window->GetSize().Cast<int32_t>(), m_id, true);
                    }
                    else if (GetSubWidget<SceneTools>()->GetViewMode() == EditorSceneViewMode::FreeAspect) {
                        DrawTexture(m_windowSize, m_windowSize, m_id, true);
                    }
                    else {
                        DrawTexture(m_windowSize, pCamera->GetViewportSize().Cast<int32_t>(), m_id, true);
                    }

                    CheckFocused();
                    CheckHovered();

                    auto&& pGizmo = m_gizmo ? m_gizmo->GetComponent<EditorGizmo>() : nullptr;
                    const bool isGizmoUsed = pGizmo && (pGizmo->IsGizmoActive() || pGizmo->IsGizmoHovered());
                    const bool isNeedLock = SR_UTILS_NS::Input::Instance().GetMouse(SR_UTILS_NS::MouseCode::MouseRight) ||
                        SR_UTILS_NS::Input::Instance().GetMouse(SR_UTILS_NS::MouseCode::MouseMiddle);
                    const bool isLeftPressed = SR_UTILS_NS::Input::Instance().GetMouse(SR_UTILS_NS::MouseCode::MouseLeft);

                    if (isNeedLock || (pGizmo && pGizmo->IsGizmoActive())) {
                        if (isLeftPressed) {
                            m_selectBox.CancelSelection();
                        }
                        else {
                            m_selectBox.ResetSelection();
                        }
                    }
                    else if (IsHovered() && !isGizmoUsed && SR_UTILS_NS::Input::Instance().GetMouseDown(SR_UTILS_NS::MouseCode::MouseLeft)) {
                        m_selectBox.BeginSelection(pCamera->GetMousePos());
                    }
                    else if (isLeftPressed) {
                        m_selectBox.UpdateSelection(pCamera->GetMousePos());
                    }
                    else {
                        auto&& pRenderTechnique = pCamera->GetRenderTechnique();
                        if (m_selectBox.IsDragged() && pRenderTechnique) {
                            m_selectBox.UpdateSelection(pCamera->GetMousePos());
                            auto&& pColorBufferPass = pRenderTechnique->FindPassAs<SR_GRAPH_NS::ColorBufferPass>();
                            m_selectBoxRequest = pColorBufferPass ? pColorBufferPass->CreateColorRangeRequest(m_selectBox.GetMin(), m_selectBox.GetMax()) : nullptr;
                        }

                        m_selectBox.ResetSelection();
                    }

                    m_selectBox.Draw(m_imagePosition, m_textureSize);
                }
                else {
                    SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f), "Invalid framebuffer or camera is not active!");
                }
            }
            SR_IMMEDIATE_GUI_NS::EndChild();
        }

        SR_IMMEDIATE_GUI_NS::EndGroup();
    }

    void SceneViewer::SetScene(const SR_WORLD_NS::Scene::Ptr& scene) {
        m_scene = scene;
        Enable(m_enabled);
    }

    void SceneViewer::Enable(bool value) {
        m_enabled = value;

        auto&& pLogic = m_scene ? m_scene->GetLogicBase() : SR_WORLD_NS::SceneLogic::Ptr();

        /// если сцена сломана, или это "пустышка", то не создаем камеру, т.к. рендерить нет смыла 
        if (!pLogic || !m_enabled) {
            SetCameraEnabled(false);
            SetGizmoEnabled(false);
            return;
        }

        if (!m_camera.Valid()) {
            SetCameraEnabled(true);
            SetGizmoEnabled(m_isGizmoEnabled);
        }
    }

    void SceneViewer::FixedUpdate() {
        SR_TRACY_ZONE;

        const SR_UTILS_NS::StringAtom gizmoId = "SCENE_GIZMO_ENABLED";
        m_isGizmoEnabled = SR_UTILS_NS::StoreUtils::Temp::GetBool(gizmoId, true);

        if (m_colorRequest && m_colorRequest->IsReady()) {
            if (auto&& pMesh = m_colorRequest->GetMesh(true)) {
                if (auto&& pRenderComponent = dynamic_cast<SR_GTYPES_NS::IRenderComponent*>(pMesh)) {
                    SelectMesh(pRenderComponent);
                }
                else {
                    m_hierarchy->ClearSelected();
                }
            }
            else {
                m_hierarchy->ClearSelected();
            }

            m_colorRequest = nullptr;
        }

        if (m_selectBoxRequest && m_selectBoxRequest->IsReady()) {
            auto&& meshes = m_selectBoxRequest->GetMeshes(true);

            SR_UTILS_NS::Set<SR_UTILS_NS::SceneObject::Ptr> objects;

            for (auto&& pMesh : meshes) {
                auto&& pRoot = pMesh->GetRoot();
                if (!pRoot || pRoot->HasEditorFlags(SR_UTILS_NS::EditorFlags::Hidden)) {
                    continue;
                }

                objects.insert(pRoot);
            }

            m_hierarchy->SelectGameObjects(objects);
            m_selectBoxRequest = nullptr;
        }

        const bool attachToCamera = GetSubWidget<SceneTools>()->IsNeedAttachToCamera();

        const float_t velocityFactor = GetSubWidget<SceneTools>()->GetCameraVelocityFactor();
        const bool isDisabled = !IsOpen() || (!IsHovered() && !m_updateNonHoveredSceneViewer);

        auto&& pFocusedWindow = m_engine->GetFocusedWindow();
        const SR_MATH_NS::FVector2 windowPos = pFocusedWindow ? pFocusedWindow->GetPosition().CastToFloat() : SR_MATH_NS::FVector2();
        const auto viewportRect = SR_MATH_NS::FRect(GetImagePosition(), m_textureSize);

        if (auto&& pCamera = m_camera ? m_camera->GetComponent<EditorCamera>() : nullptr) {
            pCamera->SetViewportRect(viewportRect - SR_MATH_NS::FRect(windowPos, SR_MATH_NS::FVector2::Zero()));
            auto&& pRenderScene = pCamera->GetRenderScene();
            if (attachToCamera && pRenderScene) {
                if (auto&& pGameCamera = pRenderScene->GetCameraByIndex(GetSubWidget<SceneTools>()->GetAttachCameraIndex())) {
                    m_camera->GetTransform()->SetGlobalTranslation(pGameCamera->GetTransform()->GetGlobalTranslation());
                    m_camera->GetTransform()->SetGlobalRotation(pGameCamera->GetTransform()->GetGlobalRotation());
                }
            }
        }

        const bool isNeedLock = SR_UTILS_NS::Input::Instance().GetMouse(SR_UTILS_NS::MouseCode::MouseRight) ||
            SR_UTILS_NS::Input::Instance().GetMouse(SR_UTILS_NS::MouseCode::MouseMiddle);

        if (isNeedLock && !isDisabled && !attachToCamera) {
            m_cursorLock = SR_UTILS_NS::CursorLock(SR_UTILS_NS::CursorLockMode::Editor, viewportRect);
        }
        else {
            m_cursorLock.reset();
        }

        if (m_camera) {
            if (auto&& pMover = m_camera->GetComponent<SR_UTILS_NS::CameraFlyMover>()) {
                pMover->SetVelocityFactor(velocityFactor);
                pMover->SetActive(!isDisabled && !attachToCamera);
            }

            m_cameraTranslation = m_camera->GetTransform()->GetTranslation();
            m_cameraRotation = m_camera->GetTransform()->GetRotation();
            m_cameraRotation = SR_MATH_NS::FVector3(m_cameraRotation.x, m_cameraRotation.y, 0.f);
        }

        if (isDisabled) {
            return;
        }

        if (!m_isGizmoEnabled) {
            SetGizmoEnabled(false);
        }
        else if (m_camera && !m_gizmo) {
            SetGizmoEnabled(true); /// если пропал, вернем
        }
    }

    void SceneViewer::DrawTexture(SR_MATH_NS::IVector2 winSize, SR_MATH_NS::IVector2 texSize, uint32_t id, bool centralize) {
        if (texSize.HasNegative() || winSize.HasNegative()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f), "Invalid texture or window size!");
            return;
        }

        const float_t dx = static_cast<float_t>(winSize.x) / static_cast<float_t>(texSize.x);
        const float_t dy = static_cast<float_t>(winSize.y) / static_cast<float_t>(texSize.y);

        texSize *= dy > dx ? dx : dy;

        m_textureSize = texSize.Cast<float_t>();

        if (centralize) {
            auto windowPosition = SR_IMMEDIATE_GUI_NS::GetCursorPos();
            auto res = (winSize - m_textureSize) * 0.5f;
            SR_MATH_NS::FVector2 centralizedCursorPos = { (float)res.x, (float)res.y };
            centralizedCursorPos = centralizedCursorPos.Clamp(windowPosition, centralizedCursorPos);
            SR_IMMEDIATE_GUI_NS::SetCursorPos(centralizedCursorPos);
        }

        auto&& pPipeline = GetContext()->GetPipeline();
        auto&& pDescriptor = pPipeline->GetOverlay(SR_GRAPH_NS::OverlayType::ImGui)->GetTextureDescriptorSet(id);
        m_imagePosition = SR_IMMEDIATE_GUI_NS::DrawTexture(pDescriptor, m_textureSize, false);
    }

    void SceneViewer::SetCameraEnabled(bool enabled) {
        SR_UTILS_NS::GameObject::Ptr pCamera;

        if (enabled) {
            if (SR_UTILS_NS::Features::Instance().Enabled("EditorCamera", true) && m_scene) {
                pCamera = m_scene->InstanceFromFile("Editor/Prefabs/EditorCamera.prefab").DynamicCast<SR_UTILS_NS::GameObject>();
                if (!pCamera) {
                    SR_ERROR("SceneViewer::SetCameraEnabled() : failed to instantiate editor camera!");
                    return;
                }
                pCamera->AddSerializationFlags(SR_UTILS_NS::SerializationFlags::DontSave);
                pCamera->AddEditorFlags(SR_UTILS_NS::EditorFlags::Hidden);

                if (auto&& pMover = pCamera->GetComponent<SR_UTILS_NS::CameraFlyMover>()) {
                    pMover->SetExecuteInEditMode(true);
                    pMover->SetRightMouseButtonToRotate(true);
                }

                m_isPrefab = m_scene->IsPrefab();
            }
            else {
                return;
            }

            if (auto&& pCameraComponent = pCamera->GetComponent<EditorCamera>()) {
                pCameraComponent->SetSceneViewer(this);
                pCameraComponent->SetCameraType(m_isPrefab ? SR_GTYPES_NS::CameraType::EditorPrefab : SR_GTYPES_NS::CameraType::Editor);
                /// Камера редактора имеет наивысшый закадровый приоритет
                pCameraComponent->SetPriority(SR_INT32_MIN);
                pCameraComponent->SetFixedSize(SR_MATH_NS::UVector2());
            }

            pCamera->GetTransform()->GlobalTranslate(m_cameraTranslation);
            pCamera->GetTransform()->GlobalRotate(m_cameraRotation);
        }

        if (m_camera) {
            m_camera->Destroy();
        }

        m_camera = pCamera;

        BackupCameraSettings();
    }

    void SceneViewer::OnClose() {
        Enable(false);
    }

    void SceneViewer::OnOpen() {
        Enable(true);
    }

    void SceneViewer::OnKeyDown(const SR_UTILS_NS::KeyboardInputData* data) {
        ////////////////// m_guizmo->OnKeyDown(data);
        Super::OnKeyDown(data);
    }

    void SceneViewer::OnKeyPress(const SR_UTILS_NS::KeyboardInputData* data) {
        ////////////////////// m_guizmo->OnKeyPress(data);
        Super::OnKeyPress(data);
    }

    void SceneViewer::OnMouseDown(const SR_UTILS_NS::MouseInputData* data) {
    }

    void SceneViewer::OnMouseUp(const SR_UTILS_NS::MouseInputData *data) {
        if (!SR_UTILS_NS::Features::Instance().Enabled("ColorBufferPick", false)) {
            Super::OnMouseUp(data);
            return;
        }

        auto&& pGizmo = m_gizmo ? m_gizmo->GetComponent<EditorGizmo>() : nullptr;
        if (!pGizmo || !pGizmo->IsGizmoEnabled()) {
            Super::OnMouseUp(data);
            return;
        }

        if (data->m_code != SR_UTILS_NS::MouseCode::MouseLeft) {
            Super::OnMouseUp(data);
            return;
        }

        auto&& pCamera = m_camera ? m_camera->GetComponent<EditorCamera>() : nullptr;
        if (!pCamera) {
            SR_WARN("SceneViewer::OnMouseUp() : editor camera component not found!");
            return Super::OnMouseUp(data);
        }

        auto&& pRenderTechnique = pCamera->GetRenderTechnique();

        if (!m_colorRequest && !m_selectBox.IsDragged() && !m_selectBox.IsCancelled() && pRenderTechnique && IsHovered() && (!pGizmo || (!pGizmo->IsGizmoActive() && !pGizmo->IsGizmoHovered()))) {
            auto&& pColorBufferPass = pRenderTechnique->FindPassAs<SR_GRAPH_NS::ColorBufferPass>();
            m_colorRequest = pColorBufferPass ? pColorBufferPass->CreateColorRequest(pCamera->GetMousePos()) : nullptr;

            if (m_colorRequest) {
                m_selectBoxRequest = nullptr;
            }
        }

        Super::OnMouseUp(data);
    }

    void SceneViewer::LoadCameraSettings() {
        m_updateNonHoveredSceneViewer = SR_UTILS_NS::Features::Instance().Enabled("UpdateNonHoveredSceneViewer", true);

        SR_UTILS_NS::Path path = SR_PLATFORM_NS::GetApplicationUserDataDirectory()
                .Concat("User")
                .Concat(SR_PLATFORM_NS::GetApplicationInfo().project)
                .Concat("Editor")
                .Concat("Camera.xml");

        if (!path.IsFile()) {
            return;
        }

        auto&& xmlDocument = SR_XML_NS::Document::Load(path);
        if (!xmlDocument.Valid()) {
            return;
        }

        auto&& settings = xmlDocument.Root().GetNode("Settings");
        if (!settings) {
            return;
        }

        m_cameraTranslation = settings.GetNode("Translation").GetAttribute<SR_MATH_NS::FVector3>();
        m_cameraRotation = settings.GetNode("Rotation").GetAttribute<SR_MATH_NS::FVector3>();
    }

    void SceneViewer::BackupCameraSettings() {
        auto&& xmlDocument = SR_XML_NS::Document::New();
        auto&& settings = xmlDocument.Root().AppendNode("Settings");

        settings.AppendNode("Translation").AppendAttribute<SR_MATH_NS::FVector3>(m_cameraTranslation);
        settings.AppendNode("Rotation").AppendAttribute<SR_MATH_NS::FVector3>(m_cameraRotation);

        SR_UTILS_NS::Path path = SR_PLATFORM_NS::GetApplicationUserDataDirectory()
            .Concat("User")
            .Concat(SR_PLATFORM_NS::GetApplicationInfo().project)
            .Concat("Editor")
            .Concat("Camera.xml");

        if (!xmlDocument.Save(path)) {
            SR_ERROR("SceneViewer::BackupCameraSettings() : failed to save camera settings!");
        }
    }

    bool SceneViewer::UpdateViewSize() {
        auto&& pCamera = m_camera->GetComponent<EditorCamera>();
        if (!pCamera) {
            SR_WARN("SceneViewer::UpdateViewSize() : editor camera component not found!");
            return false;
        }

        EditorSceneViewMode viewMode = GetSubWidget<SceneTools>()->GetViewMode();

        if (viewMode == EditorSceneViewMode::WindowSize) {
            if (pCamera->GetViewportSize() == GetContext()->GetWindowSize()) {
                return false;
            }

            m_id = SR_ID_INVALID;
            pCamera->SetFixedSize(GetContext()->GetWindowSize());
            return true;
        }
        if (viewMode == EditorSceneViewMode::FreeAspect) {
            if (pCamera->GetViewportSize() == m_windowSize) {
                return false;
            }

            m_id = SR_ID_INVALID;
            pCamera->SetFixedSize(SR_MATH_NS::UVector2(m_windowSize.x, m_windowSize.y));
            return true;
        }

        SR_MATH_NS::UVector2 previewSize;
        switch (viewMode) {
            case EditorSceneViewMode::View1920x1080: previewSize = { 1920, 1080 }; break;
            case EditorSceneViewMode::View1280x720: previewSize = { 1280, 720 }; break;
            case EditorSceneViewMode::View1366x768: previewSize = { 1366, 768 }; break;
            case EditorSceneViewMode::View2560x1440: previewSize = { 2560, 1440 }; break;
            case EditorSceneViewMode::View1024x768: previewSize = { 1024, 768 }; break;
            case EditorSceneViewMode::View2560x1080: previewSize = { 2560, 1080 }; break;
            default: return false;
        }
        if (pCamera->GetViewportSize() != previewSize) {
            m_id = SR_ID_INVALID;
            pCamera->SetFixedSize(previewSize);
            return true;
        }

        return false;
    }

    void SceneViewer::SelectMesh(SR_GTYPES_NS::IRenderComponent* pMesh) {
        if (m_hierarchy->GetSelected().size() != 1) {
            m_hierarchy->SelectGameObject(pMesh->GetRoot());
            return;
        }

        SR_UTILS_NS::SceneObject::Ptr pGameObject = *m_hierarchy->GetSelected().begin();

        if (pGameObject == pMesh->GetRoot()) {
            m_hierarchy->SelectGameObject(pMesh->GetSceneObject());
            return;
        }

        if (pGameObject == pMesh->GetGameObject()) {
            m_hierarchy->SelectGameObject(pMesh->GetRoot());
            return;
        }

        m_hierarchy->SelectGameObject(pMesh->GetRoot());
    }

    SR_MATH_NS::FPoint SceneViewer::GetImagePosition() const {
        return SR_MATH_NS::FPoint(m_imagePosition.x, m_imagePosition.y);
    }

    void SceneViewer::SetGizmoEnabled(bool enabled) {
        if (!SR_UTILS_NS::Features::Instance().Enabled("Gizmo", true)) {
            return;
        }

        SR_UTILS_NS::GameObject::Ptr pGizmo;

        if (enabled) {
            if (m_scene) {
                pGizmo = m_scene->InstanceGameObject("Editor gizmo"_atom);
                pGizmo->AddSerializationFlags(SR_UTILS_NS::SerializationFlags::DontSave);
                pGizmo->AddEditorFlags(SR_UTILS_NS::EditorFlags::Hidden);
            }
            else {
                return;
            }

            auto&& pComponent = SR_UTILS_NS::Factory::Instance().Create<EditorGizmo>();
            pComponent->SetOperation(GetSubWidget<SceneTools>()->GetGizmoOperation());
            pComponent->SetMode(GetSubWidget<SceneTools>()->GetGizmoMode());
            pComponent->SetHierarchy(m_hierarchy);
            pGizmo->AddComponent(pComponent.StaticCast<SR_UTILS_NS::Component>());
        }

        if (m_gizmo) {
            m_gizmo->Destroy();
        }

        m_gizmo = pGizmo;
    }

    void SceneViewer::Init() {
        m_engine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
        m_window = m_engine->GetMainWindow();
        m_hierarchy = dynamic_cast<EditorGUI*>(GetManager())->GetWidget<Hierarchy>().Get();

        LoadCameraSettings();
        AddSubWidget(SRNew<SceneTools>());

        Super::Init();
    }
}
