//
// Created by Monika on 24.12.2026.
//

#include <Engine/Tests/NavigationTests.h>

#include <Navigation/NavAvoidance.h>
#include <Navigation/NavigationRegion.h>
#include <Navigation/NavigationSettings.h>
#include <Navigation/NavMesh.h>
#include <Navigation/NavTileBuilder.h>

#include <Utils/Debug.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/Types/RawPointerHolder.h>

#include <Codegen/NavigationTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    static constexpr uint32_t SR_NAV_TEST_SMALL_AGENT = 0;
    static constexpr uint32_t SR_NAV_TEST_BIG_AGENT = 1;
    static constexpr uint32_t SR_NAV_TEST_FLYING_AGENT = 2;
    static constexpr uint8_t SR_NAV_TEST_WATER_AREA = 1;
    static constexpr uint8_t SR_NAV_TEST_BLOCKED_AREA = 2;

    SR_UTILS_NS::TestExecutionResult NavigationTest::Run() {
        SR_TRACY_ZONE;

        bool isSuccess = TestSettings();
        isSuccess = TestNavMesh() && isSuccess;

        if (SR_NAVIGATION_NS::NavMesh::IsSupported()) {
            isSuccess = TestPaths() && isSuccess;
            isSuccess = TestSlopesAndFloors() && isSuccess;
            isSuccess = TestAgentSizes() && isSuccess;
            isSuccess = TestAreas() && isSuccess;
            isSuccess = TestRebuild() && isSuccess;
            isSuccess = TestRotatedAnchor() && isSuccess;
            isSuccess = TestQueries() && isSuccess;
            isSuccess = TestPathQueueAndCorridor() && isSuccess;
            isSuccess = TestAvoidance() && isSuccess;
            isSuccess = TestLinks() && isSuccess;
            isSuccess = TestPassableVolumes() && isSuccess;
        }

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

        SR_NAVIGATION_NS::NavigationRegion region;
        if (SR_NAVIGATION_NS::NavMesh::IsSupported() &&
            !region.Init(pSettings->agentTypes, pSettings->areaTypes, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity()))
        {
            SR_ERROR("NavigationTest::TestSettings() : failed to create a region from the engine settings!");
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

    bool NavigationTest::TestPaths() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        if (region.GetLayer(SR_NAV_TEST_SMALL_AGENT)->GetTileCount() < 9) {
            SR_ERROR("NavigationTest::TestPaths() : plane must cover at least 9 tiles, built: {}!", region.GetLayer(SR_NAV_TEST_SMALL_AGENT)->GetTileCount());
            return false;
        }

        const SR_MATH_NS::FVector3 start(-10.f, 0.f, -10.f);
        const SR_MATH_NS::FVector3 target(10.f, 0.f, 10.f);
        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Complete ||
            (path.points.back().position - target).Length() > 0.3f || GetPathLength(path) > (target - start).Length() + 0.5f)
        {
            SR_ERROR("NavigationTest::TestPaths() : no straight path across plane tiles! Points: {}, length: {}", path.points.size(), GetPathLength(path));
            return false;
        }

        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, 0.f), SR_MATH_NS::FVector3(0.25f, 1.f, 8.f), SR_MATH_NS::Quaternion::Identity());
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-6.f, 0.f, 0.f), SR_MATH_NS::FVector3(6.f, 0.f, 0.f), filter, path) ||
            path.status != SR_NAVIGATION_NS::NavPathStatus::Complete || GetPathLength(path) < 19.f)
        {
            SR_ERROR("NavigationTest::TestPaths() : path does not go around the wall! Status: {}, length: {}", static_cast<int32_t>(path.status), GetPathLength(path));
            return false;
        }

        const SR_MATH_NS::FVector3 pitCenter(6.f, 0.f, -6.f);
        input.AddBox(pitCenter + SR_MATH_NS::FVector3(2.f, 1.f, 0.f), SR_MATH_NS::FVector3(0.25f, 1.f, 2.25f), SR_MATH_NS::Quaternion::Identity());
        input.AddBox(pitCenter + SR_MATH_NS::FVector3(-2.f, 1.f, 0.f), SR_MATH_NS::FVector3(0.25f, 1.f, 2.25f), SR_MATH_NS::Quaternion::Identity());
        input.AddBox(pitCenter + SR_MATH_NS::FVector3(0.f, 1.f, 2.f), SR_MATH_NS::FVector3(2.25f, 1.f, 0.25f), SR_MATH_NS::Quaternion::Identity());
        input.AddBox(pitCenter + SR_MATH_NS::FVector3(0.f, 1.f, -2.f), SR_MATH_NS::FVector3(2.25f, 1.f, 0.25f), SR_MATH_NS::Quaternion::Identity());
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-6.f, 0.f, -6.f), pitCenter, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Partial) {
            SR_ERROR("NavigationTest::TestPaths() : path into a closed enclosure must be partial! Status: {}", static_cast<int32_t>(path.status));
            return false;
        }

        return true;
    }

    bool NavigationTest::TestSlopesAndFloors() const {
        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;

        const SR_MATH_NS::FVector3 platformTop(7.f, 2.f, 0.f);

        for (const bool isSteep : { false, true }) {
            SR_NAVIGATION_NS::NavigationRegion region;
            if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
                return false;
            }

            SR_NAVIGATION_NS::NavTileInput input;
            AddPlane(input, 12.f, 0.f);
            input.AddBox(SR_MATH_NS::FVector3(7.f, 1.f, 0.f), SR_MATH_NS::FVector3(3.f, 1.f, 3.f), SR_MATH_NS::Quaternion::Identity());

            // пологий пандус - 27 градусов, крутой - 76: Recast проходит склон как ступени, пока подъём на клетку не больше maxClimb
            const float_t rampStart = isSteep ? 3.5f : 0.f;
            const std::array<SR_MATH_NS::FVector3, 4> rampVertices = {
                SR_MATH_NS::FVector3(rampStart, 0.f, -2.f), SR_MATH_NS::FVector3(rampStart, 0.f, 2.f),
                SR_MATH_NS::FVector3(4.f, 2.f, 2.f), SR_MATH_NS::FVector3(4.f, 2.f, -2.f)
            };
            static constexpr std::array<int32_t, 6> rampIndices = { 0, 1, 2, 0, 2, 3 };
            input.AddTriangles(rampVertices, rampIndices);

            if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
                return false;
            }

            if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-8.f, 0.f, 0.f), platformTop, filter, path)) {
                SR_ERROR("NavigationTest::TestSlopesAndFloors() : no path towards the platform!");
                return false;
            }

            const auto expectedStatus = isSteep ? SR_NAVIGATION_NS::NavPathStatus::Partial : SR_NAVIGATION_NS::NavPathStatus::Complete;
            if (path.status != expectedStatus) {
                SR_ERROR("NavigationTest::TestSlopesAndFloors() : {} ramp gives path status {}!", isSteep ? "steep" : "gentle", static_cast<int32_t>(path.status));
                return false;
            }
        }

        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddBox(SR_MATH_NS::FVector3(0.f, 3.f, 0.f), SR_MATH_NS::FVector3(4.f, 0.25f, 4.f), SR_MATH_NS::Quaternion::Identity());
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        SR_MATH_NS::FVector3 lower;
        SR_MATH_NS::FVector3 upper;
        if (!region.FindNearestPoint(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(1.f, 0.3f, 1.f), filter, lower) ||
            !region.FindNearestPoint(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(1.f, 3.5f, 1.f), filter, upper) ||
            SR_ABS(lower.y) > 0.3f || SR_ABS(upper.y - 3.25f) > 0.3f)
        {
            SR_ERROR("NavigationTest::TestSlopesAndFloors() : floors under and on the slab are not found! Lower: {}, upper: {}", lower.y, upper.y);
            return false;
        }

        return true;
    }

    bool NavigationTest::TestAgentSizes() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        // стена через всю плоскость с проходом 1.2 м: мелкому агенту (диаметр 0.6 м) хватает, крупному (2 м) - нет
        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, -6.6f), SR_MATH_NS::FVector3(0.25f, 1.f, 6.f), SR_MATH_NS::Quaternion::Identity());
        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, 6.6f), SR_MATH_NS::FVector3(0.25f, 1.f, 6.f), SR_MATH_NS::Quaternion::Identity());

        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input) || !BuildTiles(region, SR_NAV_TEST_BIG_AGENT, input)) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;
        const SR_MATH_NS::FVector3 start(-6.f, 0.f, 3.f);
        const SR_MATH_NS::FVector3 target(6.f, 0.f, 3.f);

        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Complete) {
            SR_ERROR("NavigationTest::TestAgentSizes() : small agent does not pass the gap! Status: {}", static_cast<int32_t>(path.status));
            return false;
        }

        if (!region.FindPath(SR_NAV_TEST_BIG_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Partial) {
            SR_ERROR("NavigationTest::TestAgentSizes() : big agent passes the gap narrower than itself! Status: {}", static_cast<int32_t>(path.status));
            return false;
        }

        return true;
    }

    bool NavigationTest::TestAreas() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        auto&& makeStrip = [](float_t minX, float_t maxX, float_t halfDepth, uint8_t area) {
            SR_NAVIGATION_NS::NavConvexVolume volume;
            volume.points.emplace_back(minX, 0.f, -halfDepth);
            volume.points.emplace_back(minX, 0.f, halfDepth);
            volume.points.emplace_back(maxX, 0.f, halfDepth);
            volume.points.emplace_back(maxX, 0.f, -halfDepth);
            volume.minY = -1.f;
            volume.maxY = 1.f;
            volume.area = area;
            return volume;
        };

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddVolume(makeStrip(-1.f, 1.f, 4.f, SR_NAV_TEST_WATER_AREA));
        input.AddVolume(makeStrip(-1.f, 1.f, 12.f, SR_NAV_TEST_BLOCKED_AREA));
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        // объём «не ходить» лёг поверх воды: прохода нет нигде
        SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;
        const SR_MATH_NS::FVector3 start(-6.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 target(6.f, 0.f, 0.f);
        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Partial) {
            SR_ERROR("NavigationTest::TestAreas() : path crosses a not walkable area! Status: {}", static_cast<int32_t>(path.status));
            return false;
        }

        /// Край сетки отступает от непроходимого объёма на радиус агента
        const float_t radius = region.GetAgentType(SR_NAV_TEST_SMALL_AGENT).radius;
        SR_MATH_NS::FVector3 nearest;
        if (!region.FindNearestPoint(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-1.05f, 0.f, 0.f), filter, nearest) ||
            nearest.x > -1.f - radius + region.GetAgentType(SR_NAV_TEST_SMALL_AGENT).cellSize)
        {
            SR_ERROR("NavigationTest::TestAreas() : mesh edge is {} m from the not walkable area, the agent radius is {}", -1.f - nearest.x, radius);
            return false;
        }

        input.Clear();
        AddPlane(input, 12.f, 0.f);
        input.AddVolume(makeStrip(-1.f, 1.f, 4.f, SR_NAV_TEST_WATER_AREA));
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        auto&& hasWater = [](const SR_NAVIGATION_NS::NavPath& navPath) {
            for (auto&& point : navPath.points) {
                if (point.area == SR_NAV_TEST_WATER_AREA) {
                    return true;
                }
            }
            return false;
        };

        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Complete || hasWater(path)) {
            SR_ERROR("NavigationTest::TestAreas() : path must go around the expensive water! Status: {}, length: {}", static_cast<int32_t>(path.status), GetPathLength(path));
            return false;
        }

        filter.areaCosts[SR_NAV_TEST_WATER_AREA] = 0.1f;
        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Complete || !hasWater(path)) {
            SR_ERROR("NavigationTest::TestAreas() : path must cross the cheap water! Status: {}, length: {}", static_cast<int32_t>(path.status), GetPathLength(path));
            return false;
        }

        filter.areaCosts[SR_NAV_TEST_WATER_AREA] = 1.f;
        filter.areaMask = static_cast<uint16_t>(~(1u << SR_NAV_TEST_WATER_AREA));
        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || hasWater(path)) {
            SR_ERROR("NavigationTest::TestAreas() : path crosses water excluded by the filter!");
            return false;
        }

        return true;
    }

    bool NavigationTest::TestLinks() const {
        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;
        const SR_MATH_NS::FVector3 platformTop(7.f, 2.f, 0.f);
        const SR_MATH_NS::FVector3 ground(-6.f, 0.f, 0.f);

        for (const bool hasLink : { false, true }) {
            SR_NAVIGATION_NS::NavigationRegion region;
            if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
                return false;
            }

            SR_NAVIGATION_NS::NavTileInput input;
            AddPlane(input, 12.f, 0.f);
            input.AddBox(SR_MATH_NS::FVector3(7.f, 1.f, 0.f), SR_MATH_NS::FVector3(3.f, 1.f, 3.f), SR_MATH_NS::Quaternion::Identity());

            if (hasLink) {
                SR_NAVIGATION_NS::NavLinkInput link;
                link.start = SR_MATH_NS::FVector3(4.6f, 2.f, 0.f);
                link.end = SR_MATH_NS::FVector3(2.5f, 0.f, 0.f);
                link.isBidirectional = false;
                input.AddLink(link);
            }

            if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
                return false;
            }

            if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, platformTop, ground, filter, path)) {
                SR_ERROR("NavigationTest::TestLinks() : no path from the platform!");
                return false;
            }

            bool isLinkUsed = false;
            for (auto&& point : path.points) {
                isLinkUsed |= point.isLink;
            }

            const auto expectedStatus = hasLink ? SR_NAVIGATION_NS::NavPathStatus::Complete : SR_NAVIGATION_NS::NavPathStatus::Partial;
            if (path.status != expectedStatus || isLinkUsed != hasLink) {
                SR_ERROR("NavigationTest::TestLinks() : path from the platform {} a link has status {}, link used: {}",
                    hasLink ? "with" : "without", static_cast<int32_t>(path.status), isLinkUsed
                );
                return false;
            }

            if (!hasLink) {
                continue;
            }

            /// Связь односторонняя: снизу на платформу пути нет
            if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, ground, platformTop, filter, path) || path.status != SR_NAVIGATION_NS::NavPathStatus::Partial) {
                SR_ERROR("NavigationTest::TestLinks() : one-way link is passed backwards! Status: {}", static_cast<int32_t>(path.status));
                return false;
            }

            auto&& layer = *region.GetLayer(SR_NAV_TEST_SMALL_AGENT);
            const SR_UTILS_NS::RawPointerHolder<SR_NAVIGATION_NS::INavFollower> pFollower(layer.CreateFollower());
            const SR_MATH_NS::FVector3 extents(1.f, 2.f, 1.f);
            if (!pFollower || !pFollower->Reset(layer, platformTop, extents, filter)) {
                SR_ERROR("NavigationTest::TestLinks() : corridor is not on the platform!");
                return false;
            }
            auto&& corridor = *pFollower;

            const uint32_t requestId = layer.RequestPath(corridor.GetPosition(), ground, filter);
            layer.UpdatePaths(100000);
            if (!layer.ApplyPathResult(requestId, corridor)) {
                SR_ERROR("NavigationTest::TestLinks() : path from the platform is not applied to the corridor!");
                return false;
            }

            bool isCrossed = false;
            std::array<SR_NAVIGATION_NS::NavCorner, 4> corners;
            for (uint32_t step = 0; step < 200 && !isCrossed; ++step) {
                const uint32_t count = corridor.FindCorners(layer, filter, corners);
                if (count == 0) {
                    break;
                }

                auto&& last = corners[count - 1];
                SR_MATH_NS::FVector3 toLink = last.position - corridor.GetPosition();
                toLink.y = 0.f;
                if (last.isLink && toLink.Length() < 0.4f) {
                    SR_MATH_NS::FVector3 start;
                    SR_MATH_NS::FVector3 end;
                    isCrossed = corridor.MoveOverLink(layer, last, start, end) && end.y < 0.5f && start.y > 1.5f;
                    break;
                }

                SR_MATH_NS::FVector3 direction = corners[0].position - corridor.GetPosition();
                const float_t distance = direction.Length();
                corridor.MovePosition(layer, corridor.GetPosition() + direction * (SR_MIN(0.25f, distance) / SR_MAX(distance, 1e-4f)), filter);
            }

            if (!isCrossed || SR_ABS(corridor.GetPosition().y) > 0.3f) {
                SR_ERROR("NavigationTest::TestLinks() : corridor did not move over the link! Position: ({}, {}, {})",
                    corridor.GetPosition().x, corridor.GetPosition().y, corridor.GetPosition().z
                );
                return false;
            }
        }

        return true;
    }

    bool NavigationTest::TestPassableVolumes() const {
        std::array<SR_MATH_NS::FVector3, 8> corners;
        const SR_MATH_NS::Quaternion rotation = SR_MATH_NS::Quaternion::FromEuler(SR_MATH_NS::FVector3(0.f, 30.f, 0.f));
        for (int32_t i = 0; i < 8; ++i) {
            corners[i] = rotation * SR_MATH_NS::FVector3((i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 20.f : -20.f);
        }

        auto&& volume = SR_NAVIGATION_NS::NavConvexVolume::FromPoints(corners, SR_NAV_TEST_WATER_AREA);
        if (volume.points.size() != 4 || !volume.Contains(SR_MATH_NS::FVector3::Zero()) || volume.Contains(SR_MATH_NS::FVector3(3.f, 0.f, 0.f))) {
            SR_ERROR("NavigationTest::TestPassableVolumes() : wrong hull of a rotated box, points: {}", volume.points.size());
            return false;
        }

        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddVolume(SR_NAVIGATION_NS::NavConvexVolume(volume));
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;
        const SR_MATH_NS::FVector3 start(-6.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 target(6.f, 0.f, 0.f);

        for (const bool isPassable : { false, true, false }) {
            if (region.SetVolumePassable(volume, isPassable) == 0) {
                SR_ERROR("NavigationTest::TestPassableVolumes() : no polygons of the volume area are found!");
                return false;
            }

            const auto expectedStatus = isPassable ? SR_NAVIGATION_NS::NavPathStatus::Complete : SR_NAVIGATION_NS::NavPathStatus::Partial;
            if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || path.status != expectedStatus) {
                SR_ERROR("NavigationTest::TestPassableVolumes() : {} volume gives path status {}!", isPassable ? "open" : "closed", static_cast<int32_t>(path.status));
                return false;
            }
        }

        /// Перестроенный тайл снова открыт
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input) || !region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) ||
            path.status != SR_NAVIGATION_NS::NavPathStatus::Complete)
        {
            SR_ERROR("NavigationTest::TestPassableVolumes() : rebuilt tile stays closed! Status: {}", static_cast<int32_t>(path.status));
            return false;
        }

        return true;
    }

    bool NavigationTest::TestRebuild() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavPath path;
        const SR_MATH_NS::FVector3 start(-3.f, 0.f, 1.f);
        const SR_MATH_NS::FVector3 target(3.f, 0.f, 1.f);

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input) || !region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) || GetPathLength(path) > 6.5f) {
            SR_ERROR("NavigationTest::TestRebuild() : no straight path before the rebuild! Length: {}", GetPathLength(path));
            return false;
        }

        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, 1.f), SR_MATH_NS::FVector3(0.25f, 1.f, 4.f), SR_MATH_NS::Quaternion::Identity());

        int32_t tileX = 0;
        int32_t tileZ = 0;
        region.GetTileCoord(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(0.1f, 0.f, 1.f), tileX, tileZ);

        // сборка, начатая до второй правки, применяется, но тайл остаётся грязным
        const uint64_t firstRevision = region.MarkTileDirty(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ);
        SR_NAVIGATION_NS::NavTileData firstData;
        if (!SR_NAVIGATION_NS::NavTileBuilder::Build(region.GetBuildConfig(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ), input, firstData)) {
            return false;
        }

        const uint64_t secondRevision = region.MarkTileDirty(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ);
        if (region.ApplyTile(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ, firstRevision, std::move(firstData)) || !region.IsTileDirty(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ)) {
            SR_ERROR("NavigationTest::TestRebuild() : outdated build leaves the tile clean!");
            return false;
        }

        SR_NAVIGATION_NS::NavTileData secondData;
        if (!SR_NAVIGATION_NS::NavTileBuilder::Build(region.GetBuildConfig(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ), input, secondData) ||
            !region.ApplyTile(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ, secondRevision, std::move(secondData)) ||
            region.IsTileDirty(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ))
        {
            SR_ERROR("NavigationTest::TestRebuild() : current build does not clean the tile!");
            return false;
        }

        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input) || !region.FindPath(SR_NAV_TEST_SMALL_AGENT, start, target, filter, path) ||
            path.status != SR_NAVIGATION_NS::NavPathStatus::Complete || GetPathLength(path) < 8.f)
        {
            SR_ERROR("NavigationTest::TestRebuild() : path does not change after the wall is added! Status: {}, length: {}", static_cast<int32_t>(path.status), GetPathLength(path));
            return false;
        }

        /// Результат, пришедший после выгрузки тайла, не возвращает его в сетку
        const uint64_t unloadedRevision = region.MarkTileDirty(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ);
        SR_NAVIGATION_NS::NavTileData lateData;
        if (!SR_NAVIGATION_NS::NavTileBuilder::Build(region.GetBuildConfig(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ), input, lateData)) {
            return false;
        }

        region.RemoveTile(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ);
        if (region.ApplyTile(SR_NAV_TEST_SMALL_AGENT, tileX, tileZ, unloadedRevision, std::move(lateData)) ||
            region.GetLayer(SR_NAV_TEST_SMALL_AGENT)->HasTile(tileX, tileZ))
        {
            SR_ERROR("NavigationTest::TestRebuild() : a build of an unloaded tile is applied!");
            return false;
        }

        return true;
    }

    bool NavigationTest::TestRotatedAnchor() const {
        // стена несимметрична: обход с одной стороны короче, иначе погрешность выбирает сторону случайно
        SR_NAVIGATION_NS::NavTileInput localInput;
        AddPlane(localInput, 12.f, 0.f);
        localInput.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, -2.f), SR_MATH_NS::FVector3(0.25f, 1.f, 8.f), SR_MATH_NS::Quaternion::Identity());

        const SR_MATH_NS::FVector3 localStart(-6.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 localTarget(6.f, 0.f, 0.f);
        const SR_NAVIGATION_NS::NavQueryFilter filter;

        SR_NAVIGATION_NS::NavigationRegion flatRegion;
        SR_NAVIGATION_NS::NavPath flatPath;
        if (!CreateRegion(flatRegion, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity()) || !BuildTiles(flatRegion, SR_NAV_TEST_SMALL_AGENT, localInput) ||
            !flatRegion.FindPath(SR_NAV_TEST_SMALL_AGENT, localStart, localTarget, filter, flatPath))
        {
            SR_ERROR("NavigationTest::TestRotatedAnchor() : no path in the region without rotation!");
            return false;
        }

        // та же геометрия на наклонённой поверхности вдали от начала координат, как касательная плоскость к сфере
        const SR_MATH_NS::FVector3 anchorPosition(1000.f, 200.f, -500.f);
        const SR_MATH_NS::Quaternion anchorRotation = SR_MATH_NS::Quaternion::Identity().RotateX(35.f).RotateZ(-20.f);

        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, anchorPosition, anchorRotation)) {
            return false;
        }

        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> worldVertices;
        for (auto&& vertex : localInput.GetVertices()) {
            worldVertices.push_back(anchorPosition + anchorRotation * vertex);
        }

        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> regionVertices;
        for (auto&& vertex : worldVertices) {
            regionVertices.push_back(region.ToLocal(vertex));
        }

        SR_NAVIGATION_NS::NavTileInput regionInput;
        regionInput.AddTriangles(
            std::span<const SR_MATH_NS::FVector3>(regionVertices.data(), regionVertices.size()),
            std::span<const int32_t>(localInput.GetIndices().data(), localInput.GetIndices().size())
        );
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, regionInput)) {
            return false;
        }

        SR_NAVIGATION_NS::NavPath path;
        if (!region.FindPath(SR_NAV_TEST_SMALL_AGENT, anchorPosition + anchorRotation * localStart, anchorPosition + anchorRotation * localTarget, filter, path) ||
            path.status != flatPath.status || path.points.size() != flatPath.points.size())
        {
            SR_ERROR("NavigationTest::TestRotatedAnchor() : rotated region gives another path! Points: {} instead of {}", path.points.size(), flatPath.points.size());
            return false;
        }

        for (SR_UTILS_NS::SizeType i = 0; i < path.points.size(); ++i) {
            const SR_MATH_NS::FVector3 expected = anchorPosition + anchorRotation * flatPath.points[i].position;
            if ((path.points[i].position - expected).Length() > 0.1f) {
                SR_ERROR("NavigationTest::TestRotatedAnchor() : point {} differs by {} m!", i, (path.points[i].position - expected).Length());
                return false;
            }
        }

        return true;
    }

    bool NavigationTest::TestQueries() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, 0.f), SR_MATH_NS::FVector3(0.25f, 1.f, 4.f), SR_MATH_NS::Quaternion::Identity());
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        SR_NAVIGATION_NS::NavRaycastHit hit;

        if (!region.Raycast(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-5.f, 0.f, 0.f), SR_MATH_NS::FVector3(5.f, 0.f, 0.f), filter, hit) || !hit.isHit || hit.position.x > 0.f) {
            SR_ERROR("NavigationTest::TestQueries() : ray through the wall does not hit it! Hit: {}, x: {}", hit.isHit, hit.position.x);
            return false;
        }

        if (!region.Raycast(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(-5.f, 0.f, 6.f), SR_MATH_NS::FVector3(5.f, 0.f, 6.f), filter, hit) || hit.isHit) {
            SR_ERROR("NavigationTest::TestQueries() : ray past the wall hits something at x {}!", hit.position.x);
            return false;
        }

        const SR_MATH_NS::FVector3 center(-6.f, 0.f, 0.f);
        for (int32_t i = 0; i < 32; ++i) {
            SR_MATH_NS::FVector3 point;
            if (!region.FindRandomPoint(SR_NAV_TEST_SMALL_AGENT, center, 3.f, filter, point)) {
                SR_ERROR("NavigationTest::TestQueries() : random point is not found!");
                return false;
            }

            // Detour не ограничивает точку кругом, круг ограничивает только перебираемые полигоны
            SR_MATH_NS::FVector3 nearest;
            if (!region.FindNearestPoint(SR_NAV_TEST_SMALL_AGENT, point, filter, nearest) || (nearest - point).Length() > 0.1f) {
                SR_ERROR("NavigationTest::TestQueries() : random point is off the mesh! Distance to the mesh: {}", (nearest - point).Length());
                return false;
            }
        }

        SR_MATH_NS::FVector3 nearest;
        if (region.FindNearestPoint(SR_NAV_TEST_SMALL_AGENT, SR_MATH_NS::FVector3(50.f, 0.f, 50.f), filter, nearest)) {
            SR_ERROR("NavigationTest::TestQueries() : point far outside the mesh has a nearest point!");
            return false;
        }

        return true;
    }

    bool NavigationTest::TestPathQueueAndCorridor() const {
        SR_NAVIGATION_NS::NavigationRegion region;
        if (!CreateRegion(region, SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity())) {
            return false;
        }

        SR_NAVIGATION_NS::NavTileInput input;
        AddPlane(input, 12.f, 0.f);
        input.AddBox(SR_MATH_NS::FVector3(0.f, 1.f, 0.f), SR_MATH_NS::FVector3(0.25f, 1.f, 8.f), SR_MATH_NS::Quaternion::Identity());
        if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
            return false;
        }

        const SR_NAVIGATION_NS::NavQueryFilter filter;
        const SR_MATH_NS::FVector3 start(-6.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 target(6.f, 0.f, 0.f);
        auto&& layer = *region.GetLayer(SR_NAV_TEST_SMALL_AGENT);
        const SR_MATH_NS::FVector3 extents(2.f, 4.f, 2.f);

        const uint32_t requestId = layer.RequestPath(start, target, filter);
        if (requestId == 0) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : path request is not created!");
            return false;
        }

        layer.UpdatePaths(1);
        if (layer.GetPathStatus(requestId) != SR_NAVIGATION_NS::NavPathRequestStatus::Pending) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : one iteration must not finish the path around the wall!");
            return false;
        }

        uint32_t updates = 1;
        while (layer.GetPathStatus(requestId) == SR_NAVIGATION_NS::NavPathRequestStatus::Pending && updates < 10000) {
            layer.UpdatePaths(4);
            ++updates;
        }

        SR_NAVIGATION_NS::NavPathResultInfo info;
        if (!layer.GetPathResult(requestId, info) || info.status != SR_NAVIGATION_NS::NavPathStatus::Complete || info.length < 19.f ||
            !SR_EQUALS_T(info.cost, info.length, 1e-3f))
        {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : wrong queued path around the wall! Status: {}, length: {}, cost: {}, updates: {}",
                static_cast<int32_t>(info.status), info.length, info.cost, updates
            );
            return false;
        }

        const SR_UTILS_NS::RawPointerHolder<SR_NAVIGATION_NS::INavFollower> pFollower(layer.CreateFollower());
        if (!pFollower) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : the layer did not create a follower!");
            return false;
        }

        auto&& corridor = *pFollower;
        if (!corridor.Reset(layer, start, extents, filter) || !layer.ApplyPathResult(requestId, corridor) || !corridor.HasPath()) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : queued path is not applied to the corridor!");
            return false;
        }

        if (layer.GetPathStatus(requestId) != SR_NAVIGATION_NS::NavPathRequestStatus::Unknown) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : applied request must be removed from the queue!");
            return false;
        }

        std::array<SR_NAVIGATION_NS::NavCorner, 4> corners;
        SR_MATH_NS::FVector3 position = corridor.GetPosition();
        float_t walked = 0.f;
        bool isArrived = false;
        bool isRebuilt = false;

        for (uint32_t step = 0; step < 1000 && !isArrived; ++step) {
            const uint32_t count = corridor.FindCorners(layer, filter, corners);
            if (count == 0) {
                isArrived = true;
                break;
            }

            SR_MATH_NS::FVector3 delta = corners[0].position - position;
            delta.y = 0.f;
            const float_t distance = delta.Length();
            if (corners[0].isEnd && distance < 0.05f) {
                isArrived = true;
                break;
            }

            position += delta * (SR_MIN(distance, 0.1f) / SR_MAX(distance, 1e-4f));
            corridor.MovePosition(layer, position, filter);
            walked += SR_MIN(distance, 0.1f);
            position = corridor.GetPosition();

            /// Перестройка тайлов меняет ссылки на полигоны: коридор должен это увидеть
            if (!isRebuilt && walked > 8.f) {
                if (!BuildTiles(region, SR_NAV_TEST_SMALL_AGENT, input)) {
                    return false;
                }

                if (corridor.IsValid(layer, filter)) {
                    SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : corridor stays valid after its tiles are rebuilt!");
                    return false;
                }

                if (!corridor.Reset(layer, position, extents, filter)) {
                    SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : agent is off the rebuilt mesh!");
                    return false;
                }

                const uint32_t repathId = layer.RequestPath(position, target, filter);
                while (layer.GetPathStatus(repathId) == SR_NAVIGATION_NS::NavPathRequestStatus::Pending) {
                    layer.UpdatePaths(256);
                }

                if (!layer.ApplyPathResult(repathId, corridor)) {
                    SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : repath is not applied!");
                    return false;
                }

                isRebuilt = true;
            }
        }

        if (!isArrived || !isRebuilt || (position - target).Length() > 0.3f) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : agent did not walk the corridor to the target! Position: ({}, {}, {}), rebuilt: {}",
                position.x, position.y, position.z, isRebuilt
            );
            return false;
        }

        if (layer.RequestPath(start, SR_MATH_NS::FVector3(50.f, 0.f, 50.f), filter) != 0) {
            SR_ERROR("NavigationTest::TestPathQueueAndCorridor() : request to a target off the mesh must fail!");
            return false;
        }

        return true;
    }

    bool NavigationTest::TestAvoidance() const {
        SR_NAVIGATION_NS::NavAvoidance avoidance;
        if (!avoidance.Init()) {
            SR_ERROR("NavigationTest::TestAvoidance() : failed to initialize avoidance!");
            return false;
        }

        const SR_MATH_NS::FVector3 position(0.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 desired(1.f, 0.f, 0.f);

        avoidance.Reset();
        const SR_MATH_NS::FVector3 free = avoidance.Sample(position, 0.3f, 1.f, desired, desired);
        if ((free - desired).Length() > 0.05f) {
            SR_ERROR("NavigationTest::TestAvoidance() : velocity without obstacles changes: ({}, {}, {})!", free.x, free.y, free.z);
            return false;
        }

        avoidance.Reset();
        avoidance.AddNeighbor(SR_MATH_NS::FVector3(1.2f, 0.f, 0.f), 0.3f, -desired, -desired);
        const SR_MATH_NS::FVector3 avoided = avoidance.Sample(position, 0.3f, 1.f, desired, desired);
        if ((avoided - desired).Length() < 0.1f) {
            SR_ERROR("NavigationTest::TestAvoidance() : velocity does not avoid an oncoming neighbor: ({}, {}, {})!", avoided.x, avoided.y, avoided.z);
            return false;
        }

        return true;
    }

    bool NavigationTest::CreateRegion(SR_NAVIGATION_NS::NavigationRegion& region, const SR_MATH_NS::FVector3& anchorPosition, const SR_MATH_NS::Quaternion& anchorRotation) {
        SR_UTILS_NS::Vector<SR_NAVIGATION_NS::NavAgentTypeInfo> agentTypes;

        auto&& small = agentTypes.emplace_back();
        small.name = "Small";
        small.radius = 0.3f;
        small.height = 1.8f;
        small.maxClimb = 0.4f;
        small.maxSlope = 45.f;
        small.cellSize = 0.15f;
        small.cellHeight = 0.1f;
        small.tileSize = 8.f;

        auto&& big = agentTypes.emplace_back();
        big.name = "Big";
        big.radius = 1.f;
        big.height = 2.f;
        big.maxClimb = 0.4f;
        big.maxSlope = 45.f;
        big.cellSize = 0.25f;
        big.cellHeight = 0.1f;
        big.tileSize = 8.f;

        auto&& flying = agentTypes.emplace_back();
        flying.name = "Flying";
        flying.movement = SR_NAVIGATION_NS::NavMovementType::Fly;

        SR_UTILS_NS::Vector<SR_NAVIGATION_NS::NavAreaTypeInfo> areaTypes;
        areaTypes.emplace_back().name = "Ground";

        auto&& water = areaTypes.emplace_back();
        water.name = "Water";
        water.cost = 10.f;

        auto&& blocked = areaTypes.emplace_back();
        blocked.name = "NotWalkable";
        blocked.notWalkable = true;

        if (!region.Init(agentTypes, areaTypes, anchorPosition, anchorRotation)) {
            SR_ERROR("NavigationTest::CreateRegion() : failed to create a region!");
            return false;
        }

        if (!region.GetLayer(SR_NAV_TEST_SMALL_AGENT) || !region.GetLayer(SR_NAV_TEST_BIG_AGENT) || region.GetLayer(SR_NAV_TEST_FLYING_AGENT)) {
            SR_ERROR("NavigationTest::CreateRegion() : walking types must have a layer, the flying one must not!");
            return false;
        }

        return true;
    }

    bool NavigationTest::BuildTiles(SR_NAVIGATION_NS::NavigationRegion& region, uint32_t agentType, const SR_NAVIGATION_NS::NavTileInput& input) {
        const SR_MATH_NS::AABB bounds = input.GetBounds();
        auto&& pLayer = region.GetLayer(agentType);
        if (!pLayer) {
            SR_ERROR("NavigationTest::BuildTiles() : agent type {} has no layer!", agentType);
            return false;
        }

        int32_t minX = 0;
        int32_t minZ = 0;
        int32_t maxX = 0;
        int32_t maxZ = 0;
        pLayer->GetTileCoord(bounds.min, minX, minZ);
        pLayer->GetTileCoord(bounds.max, maxX, maxZ);

        for (int32_t tileX = minX - 1; tileX <= maxX + 1; ++tileX) {
            for (int32_t tileZ = minZ - 1; tileZ <= maxZ + 1; ++tileZ) {
                const uint64_t revision = region.MarkTileDirty(agentType, tileX, tileZ);

                SR_NAVIGATION_NS::NavTileData data;
                if (!SR_NAVIGATION_NS::NavTileBuilder::Build(region.GetBuildConfig(agentType, tileX, tileZ), input, data)) {
                    SR_ERROR("NavigationTest::BuildTiles() : failed to build tile ({}, {})!", tileX, tileZ);
                    return false;
                }

                if (!region.ApplyTile(agentType, tileX, tileZ, revision, std::move(data))) {
                    SR_ERROR("NavigationTest::BuildTiles() : failed to apply tile ({}, {})!", tileX, tileZ);
                    return false;
                }
            }
        }

        return true;
    }

    void NavigationTest::AddPlane(SR_NAVIGATION_NS::NavTileInput& input, float_t halfSize, float_t height) {
        const std::array<SR_MATH_NS::FVector3, 4> vertices = {
            SR_MATH_NS::FVector3(-halfSize, height, -halfSize), SR_MATH_NS::FVector3(-halfSize, height, halfSize),
            SR_MATH_NS::FVector3(halfSize, height, halfSize), SR_MATH_NS::FVector3(halfSize, height, -halfSize)
        };
        static constexpr std::array<int32_t, 6> indices = { 0, 1, 2, 0, 2, 3 };
        input.AddTriangles(vertices, indices);
    }

    float_t NavigationTest::GetPathLength(const SR_NAVIGATION_NS::NavPath& path) {
        float_t length = 0.f;
        for (SR_UTILS_NS::SizeType i = 1; i < path.points.size(); ++i) {
            length += (path.points[i].position - path.points[i - 1].position).Length();
        }
        return length;
    }
}
