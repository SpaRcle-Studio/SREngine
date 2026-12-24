//
// Created by Monika on 24.12.2026.
//

#include <Engine/Tests/NavigationTests.h>

#include <Navigation/NavigationSettings.h>
#include <Navigation/NavMesh.h>

#include <Utils/Debug.h>
#include <Utils/Resources/ResourceManager.h>

#include <Codegen/NavigationTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult NavigationTest::Run() {
        SR_TRACY_ZONE;

        bool isSuccess = TestSettings();
        isSuccess = TestNavMesh() && isSuccess;
        return isSuccess ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
    }

    bool NavigationTest::TestSettings() const {
        auto&& pSettings = CoreResLoader::Load<SR_NAVIGATION_NS::NavigationSettings>("Engine/Configs/Navigation.sras");
        if (!pSettings) {
            SR_ERROR("NavigationTest::TestSettings() : failed to load Engine/Configs/Navigation.sras!");
            return false;
        }

        auto&& pAgentType = pSettings->FindAgentType("Default");
        if (!pAgentType || pAgentType->movement != SR_NAVIGATION_NS::NavMovementType::Ground || !SR_EQUALS(pAgentType->radius, 0.4f)) {
            SR_ERROR("NavigationTest::TestSettings() : agent type 'Default' is missing or has wrong values!");
            return false;
        }

        auto&& pGround = pSettings->FindAreaType("Ground");
        auto&& pNotWalkable = pSettings->FindAreaType("NotWalkable");
        if (!pGround || pGround->notWalkable || !pNotWalkable || !pNotWalkable->notWalkable) {
            SR_ERROR("NavigationTest::TestSettings() : area types 'Ground' and 'NotWalkable' are missing or have wrong values!");
            return false;
        }

        if (pSettings->FindAgentType("Missing")) {
            SR_ERROR("NavigationTest::TestSettings() : unknown agent type is found!");
            return false;
        }

        return true;
    }

    bool NavigationTest::TestNavMesh() const {
        SR_NAVIGATION_NS::NavMesh navMesh;

        if (!SR_NAVIGATION_NS::NavMesh::IsSupported()) {
            SR_UTILS_NS::DebugExpectedErrorsScope expectedErrors;
            if (navMesh.Init(SR_NAVIGATION_NS::NavMeshParams()) || navMesh.IsValid()) {
                SR_ERROR("NavigationTest::TestNavMesh() : navigation mesh is created without recastnavigation!");
                return false;
            }
            return true;
        }

        SR_NAVIGATION_NS::NavMeshParams params;
        params.maxTiles = 1000;
        if (!navMesh.Init(params) || !navMesh.IsValid()) {
            SR_ERROR("NavigationTest::TestNavMesh() : failed to create a navigation mesh!");
            return false;
        }

        if (navMesh.GetMaxTiles() < params.maxTiles) {
            SR_ERROR("NavigationTest::TestNavMesh() : navigation mesh has {} tiles, expected at least {}!", navMesh.GetMaxTiles(), params.maxTiles);
            return false;
        }

        {
            SR_UTILS_NS::DebugExpectedErrorsScope expectedErrors;

            params.tileSize = 0.f;
            if (navMesh.Init(params) || navMesh.IsValid()) {
                SR_ERROR("NavigationTest::TestNavMesh() : navigation mesh is created with zero tile size!");
                return false;
            }

            params.tileSize = 32.f;
            params.maxTiles = 1u << 16;
            params.maxPolysPerTile = 1u << 16;
            if (navMesh.Init(params) || navMesh.IsValid()) {
                SR_ERROR("NavigationTest::TestNavMesh() : navigation mesh is created with too many tiles and polygons!");
                return false;
            }
        }

        navMesh.Clear();
        return !navMesh.IsValid();
    }
}
