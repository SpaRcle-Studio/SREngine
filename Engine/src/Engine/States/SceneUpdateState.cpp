//
// Created by Monika on 10.04.2024.
//

#include <Engine/Engine.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/States/SceneUpdateState.h>
#include <Engine/World/EngineScene.h>

#include <Graphics/Render/RenderScene.h>

#include <Utils/World/Scene.h>
#include <Utils/World/SceneLogic.h>
#include <Utils/DebugDraw.h>
#include <Utils/Types/Time.h>
#include <Utils/Common/StoreUtils.h>

#include <Codegen/SceneUpdateState.generated.hpp>

namespace SR_CORE_NS {
    SR_UTILS_NS::ThreadWorkerResult SceneUpdateState::ExecuteImpl() {
        SR_TRACY_ZONE_N("SceneUpdateState");

        const float_t dt = SR_HTYPES_NS::Time::Instance().DeltaTime();

        Engine::Ptr pEngine = (Engine*)SR_UTILS_NS::StoreUtils::Temp::GetPointer("Engine");
        if (auto&& pEngineScene = pEngine->GetEngineScene()) {
            pEngineScene->Update(dt);
        }

        if (auto&& pEditor = pEngine->GetEditor()) {
            if (pEngine->IsApplicationFocused()) {
                pEditor->Update(dt);
            }
            pEditor->UpdateGizmos();
        }

        return SR_UTILS_NS::ThreadWorkerResult::Success;
    }
}
