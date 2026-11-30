//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_GUI_PARTICLE_PRESET_LIBRARY_H
#define SR_ENGINE_GUI_PARTICLE_PRESET_LIBRARY_H

#include <Engine/stdInclude.h>

#include <Utils/World/Scene.h>
#include <Utils/ECS/SceneObject.h>

namespace SR_CORE_GUI_NS {
    /// Пресеты частиц - префабы в папке ресурсов, меню редактора строится по ней
    class ParticlePresetLibrary final {
    public:
        ParticlePresetLibrary() = delete;

    public:
        /// Пути префабов относительно ресурсов, по имени
        static void GetPresetFiles(SR_UTILS_NS::Vector<SR_UTILS_NS::Path>& out);

        /// Самостоятельный объект: связь с префабом разрывается, правки пресет не меняют
        static SR_UTILS_NS::SceneObject::Ptr Instantiate(const SR_WORLD_NS::Scene::Ptr& pScene, const SR_UTILS_NS::Path& path);

    };
}

#endif //SR_ENGINE_GUI_PARTICLE_PRESET_LIBRARY_H
