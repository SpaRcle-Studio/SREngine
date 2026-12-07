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
        const uint32_t ticksPerSecond = 60;
        m_updateFrequency = 1.f / static_cast<float_t>(ticksPerSecond);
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

        if (!isPaused) {
            SR_HTYPES_NS::GameClock::Instance().Advance(m_updateFrequency);
            SR_HTYPES_NS::Time::Instance().AdvanceFixedTick();
        }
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

        if (!pEngine->IsPauseRequested() && pEngine->GetPausedFixedSteps() > 0) {
            pEngine->ClearPausedFixedSteps();
        }

        const bool isPaused = pEngine->IsPaused() || !pEngine->IsActive() || pEngine->HasSceneInQueue();
        const bool isPausedStepFrame = !isPaused && pEngine->GetPausedFixedSteps() > 0;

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

        UpdateFrequency();

        const float_t updateDt = isPausedStepFrame ? m_updateFrequency : dt * m_speed;

        pSceneUpdater->Update(updateDt, isPaused);

        SR_UTILS_NS::Broadcaster::Instance().Broadcast(SR_UTILS_NS::Events::EVENT_ON_ENGINE_UPDATE_ID);

        /// Шаги считаются от реального времени кадра, а не от ограниченного dt: при низком FPS симуляция
        /// догоняет реальное время, а не замедляется
        float_t frameTime = SR_HTYPES_NS::Time::Instance().RawDeltaTime();

        /// Такой кадр - остановка процесса (отладчик, перетаскивание окна, сон системы), а не медленная игра:
        /// пропущенное время не догоняется
        constexpr float_t maxFrameTime = 5.f;
        if (frameTime > maxFrameTime) {
            SR_WARN("EngineScene::Update() : frame took {} s, the time is skipped as a pause", frameTime);
            frameTime = 0.f;
        }

        /// Скорость игры меняет число шагов, а не их длину: физика и скрипты видят один и тот же dt
        const float_t speed = SR_MAX(m_speed, 0.f);

        if (m_accumulateDt) {
            m_accumulator += frameTime * speed;
        }
        else {
            m_accumulator += SR_MIN(frameTime * speed, m_updateFrequency);
        }

        /// Шаг дороже своего dt - симуляция не успевает за реальным временем, и долг растет с каждым кадром.
        /// Сверх maxLag секунд он отбрасывается
        constexpr float_t maxLag = 5.f;
        if (m_accumulator > maxLag * SR_MAX(speed, 1.f)) {
            SR_WARN("EngineScene::Update() : simulation can't keep up, skipping {} s", m_accumulator);
            m_accumulator = std::fmod(m_accumulator, m_updateFrequency);
        }

        const auto pendingSteps = static_cast<uint32_t>(m_accumulator / m_updateFrequency);
        if (isPausedStepFrame) {
            m_inputAccumulator.Apply(1);
            FixedStep(false);
            pEngine->ConsumePausedFixedStep();
            m_accumulator = 0.f;
            m_inputAccumulator.Reset();
        }
        else if (pendingSteps > 0) {
            m_inputAccumulator.Apply(pendingSteps);

            /// Долг выполняется в пределах бюджета реального времени, остаток - в следующих кадрах:
            /// окно и рендер не замирают, пока симуляция догоняет
            constexpr float_t stepsTimeBudget = 0.25f;
            const auto stepsStart = SR_HTYPES_NS::Time::ClockT::now();

            for (uint32_t i = 0; i < pendingSteps; ++i) {
                if (i > 0 && std::chrono::duration<float_t>(SR_HTYPES_NS::Time::ClockT::now() - stepsStart).count() > stepsTimeBudget) {
                    break;
                }

                FixedStep(isPaused);
                m_accumulator -= m_updateFrequency;
                m_inputAccumulator.ResetKeyboard();
            }

            m_inputAccumulator.Reset();
        }
        else {
            m_inputAccumulator.Accumulate();
        }

        /// Физика шагает с фиксированной частотой, а кадры идут чаще или реже. Доля до следующего шага
        /// нужна для интерполяции визуального положения физических объектов между шагами
        /// Аккумулятор после шага на паузе пуст, интерполяция по нему показала бы позу до шага
        const float_t fixedAlpha = (isPausedStepFrame || m_updateFrequency <= 0.f) ? 1.f : SR_CLAMP01(m_accumulator / m_updateFrequency);
        SR_HTYPES_NS::Time::Instance().SetFixedAlpha(fixedAlpha);

        /// До LateUpdate, чтобы зависящие от позиции компоненты (кости, камера) видели уже плавную позицию
        if (!isPaused && pPhysicsScene) {
            pPhysicsScene->Interpolate(fixedAlpha);
        }

        pSceneUpdater->LateUpdate(isPaused);

        /// После физики и LateUpdate, до подготовки рендера: кадр рисуется уже в сдвинутых координатах
        UpdateFloatingOrigin(isPaused);
        /// После сдвига начала: наблюдатель и опорное тело уже в новых координатах
        UpdateCelestialSystem(updateDt, isPaused);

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
