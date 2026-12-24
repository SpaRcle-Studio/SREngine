//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavigationSettings.h>

#include <Codegen/NavigationSettings.generated.hpp>

namespace SR_NAVIGATION_NS {
    const NavAgentTypeInfo* NavigationSettings::FindAgentType(SR_UTILS_NS::StringAtom name) const {
        for (auto&& agentType : agentTypes) {
            if (agentType.name == name) {
                return &agentType;
            }
        }

        return nullptr;
    }

    const NavAreaTypeInfo* NavigationSettings::FindAreaType(SR_UTILS_NS::StringAtom name) const {
        for (auto&& areaType : areaTypes) {
            if (areaType.name == name) {
                return &areaType;
            }
        }

        return nullptr;
    }
}
