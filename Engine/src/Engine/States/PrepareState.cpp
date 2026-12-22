//
// Created by Monika on 13.04.2024.
//

#include <Engine/States/PrepareState.h>
#include <Engine/World/EngineScene.h>
#include <Engine/World/PhysicsParticleCollider.h>
#include <Engine/Engine.h>

#include <Physics/3D/Raycast3D.h>
#include <Physics/PhysicsScene.h>

#include <Scripting/Base/ScriptSystem.h>

#include <Graphics/Render/RenderScene.h>
#include <Graphics/Render/DebugRenderer.h>
#include <Graphics/Pipeline/Pipeline.h>

#include <Utils/CommandManager/CmdManager.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/DebugDraw.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/Types/Time.h>
#include <Utils/Common/StoreUtils.h>

#include <Codegen/PrepareState.generated.hpp>

namespace SR_CORE_NS {
    SR_UTILS_NS::ThreadWorkerResult PrepareState::ExecuteImpl() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::ResourceManager::Instance().Update(false);
        SR_UTILS_NS::TaskManager::Instance().Update();

        Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");

        pEngine->FlushScene();

        if (auto&& pRenderContext = pEngine->GetRenderContext()) {
            pRenderContext->Update();
        }

        if (auto&& pRenderScene = pEngine->GetRenderScene()) {
            if (auto&& pDebugRenderer = pRenderScene->GetRenderer<SR_GRAPH_NS::DebugRenderer>()) {
                SR_UTILS_NS::DebugDraw::Instance().SwitchCallbacks(pDebugRenderer);
            }
            if (auto&& pDebugRenderer = pRenderScene->GetRenderer<SR_GRAPH_NS::DebugOverlayRenderer>()) {
                SR_UTILS_NS::DebugOverlayDraw::Instance().SwitchCallbacks(pDebugRenderer);
            }
        }

        static PhysicsParticleCollider particleCollider;

        if (auto&& pPhysicsScene = pEngine->GetPhysicsScene()) {
            SR_PHYSICS_NS::RayCast3D::Instance().SwitchPhysics(pPhysicsScene->Get3DWorld());
            SR_GRAPH_NS::ParticleWorldCollider::SetInstance(&particleCollider);
        }
        else {
            SR_GRAPH_NS::ParticleWorldCollider::SetInstance(nullptr);
        }

        if (auto&& pCommandManager = pEngine->GetCmdManager()) {
            pCommandManager->Update();
        }

        if (auto&& pEngineScene = pEngine->GetEngineScene()) {
            pEngineScene->UpdateMainCamera();
        }

        const auto dt = SR_HTYPES_NS::Time::Instance().DeltaTime();

        auto&& resourceManager = SR_UTILS_NS::ResourceManager::Instance();
        resourceManager.PullWatchers();

        const bool isReloadAllowed = pEngine->IsNeedReloadResources() || resourceManager.HasRequestedReload();
        if (isReloadAllowed && resourceManager.HasDirtyResources()) {
            if (auto&& pRenderContext = pEngine->GetRenderContext()) {
                if (auto&& pPipeline = pRenderContext->GetPipeline()) {
                    pPipeline->WaitDeviceIdle();
                    pPipeline->WaitRenderIdle();
                }
            }
            resourceManager.ReloadResources(dt);
        }

        SR_SCRIPTING_NS::ScriptSystem::Instance().ReloadModulesIfNeeded();

        pEngine->ProcessInput(dt);

        return SR_UTILS_NS::ThreadWorkerResult::Success;
    }
}
