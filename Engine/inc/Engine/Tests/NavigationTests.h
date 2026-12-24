//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_TESTS_NAVIGATION_TESTS_H
#define SR_ENGINE_TESTS_NAVIGATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Navigation/NavigationRegion.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Модуль Navigation: настройки проекта через фабрику кодогена, сетка тайлов из Engine, сборка тайлов из синтетической
    /// геометрии и запросы (путь, ближайшая точка, луч, случайная точка), размеры агентов, области, ревизии тайлов, поворот якоря
    class NavigationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestSettings() const;
        SR_NODISCARD bool TestNavMesh() const;
        SR_NODISCARD bool TestPaths() const;
        SR_NODISCARD bool TestSlopesAndFloors() const;
        SR_NODISCARD bool TestAgentSizes() const;
        SR_NODISCARD bool TestAreas() const;
        SR_NODISCARD bool TestRebuild() const;
        SR_NODISCARD bool TestRotatedAnchor() const;
        SR_NODISCARD bool TestQueries() const;
        SR_NODISCARD bool TestPathQueueAndCorridor() const;
        SR_NODISCARD bool TestAvoidance() const;
        SR_NODISCARD bool TestLinks() const;
        SR_NODISCARD bool TestPassableVolumes() const;

        SR_NODISCARD static bool CreateRegion(SR_NAVIGATION_NS::NavigationRegion& region, const SR_MATH_NS::FVector3& anchorPosition, const SR_MATH_NS::Quaternion& anchorRotation);
        SR_NODISCARD static bool BuildTiles(SR_NAVIGATION_NS::NavigationRegion& region, uint32_t agentType, const SR_NAVIGATION_NS::NavTileInput& input);
        static void AddPlane(SR_NAVIGATION_NS::NavTileInput& input, float_t halfSize, float_t height);
        SR_NODISCARD static float_t GetPathLength(const SR_NAVIGATION_NS::NavPath& path);

    };
}

#endif //SR_ENGINE_TESTS_NAVIGATION_TESTS_H
