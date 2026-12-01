//
// Created by Monika on 22.05.2023.
//

#include <Engine/Engine.h>
#include <Engine/World/EngineScene.h>
#include <Engine/GUI/EditorGUI.h>

#include <Physics/3D/Raycast3D.h>

#include <Scripting/Base/ScriptSystem.h>

#include <Graphics/Types/Camera.h>

#include <Utils/DebugDraw.h>
#include <Utils/Common/Features.h>
#include <Utils/Common/ToString.h>
#include <Utils/World/SceneCubeChunkLogic.h>
#include <Utils/World/FloatingOrigin.h>
#include <Utils/World/CelestialSystem.h>
#include <Utils/Events/Broadcaster.h>
#include <Utils/Types/GameClock.h>

namespace SR_CORE_NS {
    EngineScene::EngineScene(const EngineScene::ScenePtr& pScene, Engine* pEngine)
        : Super()
        , pEngine(pEngine)
        , pScene(pScene)
    { }

    EngineScene::~EngineScene() {
        if (pRenderScene) {
            pRenderScene->Remove(pEngine->GetEditor());
            pRenderScene->Remove(&SR_GRAPH_NS::GUI::GlobalWidgetManager::Instance());
        }

        if (pScene) {
            pScene->Destroy();
        }
        pPhysicsScene.AutoFree();
        pScene.AutoFree();
    }

    bool EngineScene::Init() {
        SetSpeed(1.f);

        SRAssert(pScene);

        pScene->Init();

        m_accumulateDt = SR_UTILS_NS::Features::Instance().Enabled("AccumulateDt", true);

        if (SR_UTILS_NS::Features::Instance().Enabled("Renderer", true)) {
            auto&& pContext = pEngine->GetRenderContext();
            if (!pContext) {
                SR_ERROR("EngineScene::Init() : failed to get render context!");
                return false;
            }

            pRenderScene = pContext->CreateScene(pScene);

            if (pRenderScene) {
                if (CoreResLoader::GetResPath().Concat(pContext->GetSettings().overlayRenderTechnique).IsFile()) {
                    pRenderScene->SetTechnique(pContext->GetSettings().overlayRenderTechnique);
                }
                else {
                    SR_LOG("EngineScene::Init() : missing overlay render technique.");
                }

                if (pEngine->GetEditor()) {
                    pRenderScene->Register(pEngine->GetEditor());
                }
                pRenderScene->Register(&Graphics::GUI::GlobalWidgetManager::Instance());

                if (pEngine->GetEditor()) {
                    pRenderScene->SetOverlayEnabled(pEngine->GetEditor()->Enabled());
                }
            }
        }

        if (SR_UTILS_NS::Features::Instance().Enabled("Physics", true)) {
            pPhysicsScene = new SR_PHYSICS_NS::PhysicsScene(pScene);
            if (!pPhysicsScene->Init()) {
                SR_ERROR("InitializeScene() : failed to initialize physics scene!");
                SR_ERROR("InitializeScene() : will work without physics!");
            }
            pScene->SetModule("Physics", pPhysicsScene.Get());
        }

        pSceneUpdater = pScene->GetSceneUpdater();

        return true;
    }

    void EngineScene::SetSpeed(float_t speed) {
        m_speed = speed;
        if (pScene) {
            pScene->SetSpeed(m_speed);
        }
        UpdateFrequency();
        m_accumulator = m_updateFrequency;
    }

    void EngineScene::UpdateMainCamera() {
        SR_TRACY_ZONE;
        if (pRenderScene) {
            pMainCamera = pRenderScene->GetMainCamera();
        }
    }

    void EngineScene::SetActive(bool active) {
        pSceneUpdater->SetDirty();
        pSceneUpdater->InvalidateUIInput(true);
    }

    void EngineScene::SetPaused(bool pause) {
        pSceneUpdater->SetDirty();
        pSceneUpdater->InvalidateUIInput(true);
    }

    void EngineScene::SetGameMode(bool gameMode) {
        if (pRenderScene) {
            pRenderScene->SetOverlayEnabled(!gameMode);
        }

        if (pPhysicsScene) {
            pPhysicsScene->SetIsGameMode(gameMode);
        }
    }

    void EngineScene::UpdateChunkDebug() {
        SR_TRACY_ZONE;

        if (auto&& pEditor = pEngine->GetEditor(); !pEditor || !pEditor->Enabled()) {
            return;
        }

        /// if (!EditorSettings::Instance().IsNeedDebugChunks()) {
        ///     return;
        /// }

        if (!pScene) {
            return;
        }

        //if (auto&& pLogic = pScene->GetLogicBase().DynamicCast<SR_WORLD_NS::SceneCubeChunkLogic>()) {
        //    pLogic->UpdateDebug();
        //}
    }

    void EngineScene::UpdateFrequency() {
        const uint32_t framesPerSecond = 60;
        m_updateFrequency = (1.f / (static_cast<float_t>(framesPerSecond) * m_speed));
        SR_HTYPES_NS::Time::Instance().SetFixedDeltaTime(m_updateFrequency);
    }

    void EngineScene::FixedStep(bool isPaused) {
        SR_TRACY_ZONE;
        SR_TRACY_ZONE_VALUE(m_accumulator);

        if (!isPaused && pPhysicsScene) {
            pPhysicsScene->FixedUpdate();
        }

        pEngine->FixedUpdate();

        pSceneUpdater->FixedUpdate(isPaused);
    }

    void EngineScene::Update(float_t dt) {
        SR_TRACY_ZONE;

        if (dt < 0.f) {
            SR_WARN("EngineScene::Update() : delta time is negative! Reset it... dt: {}", dt);
            dt = 0.f;
        }

        pScene->GetLogicBase()->Prepare();
        pScene->Prepare();

        pScene->SetEditorMode(pEngine->GetEditor() && pEngine->GetEditor()->Enabled());

        const bool isPaused = pEngine->IsPaused() || !pEngine->IsActive() || pEngine->HasSceneInQueue();

        /// Только пауза пользователя, без !IsActive: компоненты, работающие в редакторе, вне запуска не замирают
        pScene->SetPausedMode(pEngine->IsPaused());

        if (pPhysicsScene) {
            pPhysicsScene->SetSimulating(!isPaused);
        }

        pSceneUpdater->Build(isPaused);
        if (SR_SCRIPTING_NS::ScriptSystem::Instance().IsLoading()) {
            SR_TRACY_ZONE_N("Update UI while scripts are loading");
            pSceneUpdater->Update(dt, isPaused, false);
            pSceneUpdater->LateUpdate(isPaused, false);
            m_accumulator = 0.f;
            m_inputAccumulator.Reset();
            SR_HTYPES_NS::Time::Instance().SetFixedAlpha(0.f);
            return;
        }
        pSceneUpdater->Update(dt * m_speed, isPaused);

        SR_UTILS_NS::Broadcaster::Instance().Broadcast(SR_UTILS_NS::Events::EVENT_ON_ENGINE_UPDATE_ID);

        UpdateFrequency();

        if (m_accumulateDt) {
            m_accumulator += dt;
        }
        else {
            m_accumulator += SR_MIN(dt, m_updateFrequency);
        }

        constexpr float_t maxDeltaTime = 60.f; /// seconds
        if (m_accumulator > maxDeltaTime) {
            SR_WARN("EngineScene::Update() : delta time is too big! Reset it... Accumulator: {}. Max delta time: {}", m_accumulator, maxDeltaTime);
            m_accumulator = 0.f;
        }

        if (m_accumulator < 0.f) {
            SR_WARN("EngineScene::Update() : delta time is negative! Reset it... Accumulator: {}", m_accumulator);
            m_accumulator = 0.f;
        }

        const auto steps = static_cast<uint32_t>(m_accumulator / m_updateFrequency);
        if (steps > 0) {
            m_inputAccumulator.Apply(steps);

            /// fixed update
            if (m_accumulator >= m_updateFrequency)
            {
                while (m_accumulator >= m_updateFrequency)
                {
                    FixedStep(isPaused);
                    m_accumulator -= m_updateFrequency;
                    m_inputAccumulator.ResetKeyboard();
                }
            }
            m_inputAccumulator.Reset();
        }
        else {
            m_inputAccumulator.Accumulate();
        }

        /// Физика шагает с фиксированной частотой, а кадры идут чаще или реже. Доля до следующего шага
        /// нужна для интерполяции визуального положения физических объектов между шагами
        const float_t fixedAlpha = m_updateFrequency > 0.f ? SR_CLAMP01(m_accumulator / m_updateFrequency) : 1.f;
        SR_HTYPES_NS::Time::Instance().SetFixedAlpha(fixedAlpha);

        /// До LateUpdate, чтобы зависящие от позиции компоненты (кости, камера) видели уже плавную позицию
        if (!isPaused && pPhysicsScene) {
            pPhysicsScene->Interpolate(fixedAlpha);
        }

        pSceneUpdater->LateUpdate(isPaused);

        if (!isPaused) {
            SR_HTYPES_NS::GameClock::Instance().Advance(dt * m_speed);
        }

        /// После физики и LateUpdate, до подготовки рендера: кадр рисуется уже в сдвинутых координатах
        UpdateFloatingOrigin(isPaused);
        /// После сдвига начала: наблюдатель и опорное тело уже в новых координатах
        UpdateCelestialSystem(dt * m_speed, isPaused);

        pEngine->SetOneFramePauseSkip(false);
    }

    EngineScene::CameraPtr EngineScene::GetObserverCamera() const {
        if (!pRenderScene) {
            return CameraPtr();
        }

        /// Наблюдатель как у Terrain::GetObserver: в режиме редактора - редакторная камера, иначе игровая
        CameraPtr pCamera = pScene->IsEditorMode() ? pRenderScene->GetMainCamera() : pRenderScene->GetGameCamera();
        if (!pCamera) {
            pCamera = pRenderScene->GetMainCamera();
        }

        return pCamera;
    }

    void EngineScene::UpdateFloatingOrigin(bool isPaused) {
        auto&& pFloatingOrigin = SR_UTILS_NS::FloatingOrigin::Find(pScene.Get());
        if (!pFloatingOrigin || !pRenderScene) {
            return;
        }

        SR_TRACY_ZONE;

        if (auto&& pCamera = GetObserverCamera()) {
            pFloatingOrigin->UpdateObserver(pCamera->GetPosition(), !isPaused);
        }
    }

    void EngineScene::UpdateCelestialSystem(float_t dt, bool isPaused) {
        auto&& pCelestialSystem = SR_UTILS_NS::CelestialSystem::Find(pScene.Get());
        if (!pCelestialSystem) {
            return;
        }

        if (auto&& pCamera = GetObserverCamera()) {
            pCelestialSystem->Update(pCamera->GetPosition(), dt, !isPaused);
        }
    }
}
