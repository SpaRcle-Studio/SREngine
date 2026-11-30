//
// Created by Monika on 30.11.2026.
//

#include <Engine/GUI/ParticlePresetLibrary.h>

#include <Utils/Resources/ResourceManager.h>

namespace SR_CORE_GUI_NS {
    static const SR_UTILS_NS::Path ParticlePresetFolder = "Engine/Particles/Presets";

    void ParticlePresetLibrary::GetPresetFiles(SR_UTILS_NS::Vector<SR_UTILS_NS::Path>& out) {
        auto&& resPath = CoreResLoader::GetResPath();
        auto&& folder = resPath.Concat(ParticlePresetFolder);

        if (!folder.IsDir()) {
            return;
        }

        SR_UTILS_NS::Vector<SR_UTILS_NS::Path> files;
        folder.GetFiles(files);

        for (auto&& file : files) {
            if (file.GetExtensionView() == "prefab") {
                out.emplace_back(file.RemoveSubPath(resPath));
            }
        }

        std::sort(out.begin(), out.end());
    }

    SR_UTILS_NS::SceneObject::Ptr ParticlePresetLibrary::Instantiate(const SR_WORLD_NS::Scene::Ptr& pScene, const SR_UTILS_NS::Path& path) {
        if (!pScene) {
            return SR_UTILS_NS::SceneObject::Ptr();
        }

        auto&& pSceneObject = pScene->InstanceFromFile(path);
        if (!pSceneObject) {
            SR_ERROR("ParticlePresetLibrary::Instantiate() : failed to instance particle preset \"{}\"!", path);
            return pSceneObject;
        }

        if (pSceneObject->GetPrefab()) {
            pSceneObject->UnlinkPrefab();
        }

        return pSceneObject;
    }
}
