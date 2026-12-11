//
// Created by Monika on 11.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Audio/SoundManager.h>
#include <Audio/Types/AudioSource.h>

#include <Utils/ECS/SceneObject.h>
#include <Utils/World/Scene.h>

namespace SR_CORE_NS::AutomationCommands {
    static void CollectSoundOwners(const SR_UTILS_NS::SceneObject::Ptr& pObject, const SR_UTILS_NS::String& parentPath,
        SR_UTILS_NS::Map<void*, SR_UTILS_NS::String>& owners)
    {
        if (!pObject) {
            return;
        }

        const SR_UTILS_NS::String path = parentPath + SR_UTILS_NS::String(pObject->GetName().ToStringView());

        for (auto&& pComponent : pObject->GetComponents()) {
            auto&& pSource = dynamic_cast<const SR_AUDIO_NS::AudioSource*>(pComponent.Get());
            if (pSource && pSource->GetHandle()) {
                owners[pSource->GetHandle()] = path;
            }
        }

        for (auto&& pChild : pObject->GetChildrenRef()) {
            CollectSoundOwners(pChild, path + "/", owners);
        }
    }

    static SR_UTILS_NS::JsonValue DescribeSound(const SR_AUDIO_NS::SoundSnapshot& snapshot,
        const SR_UTILS_NS::Map<void*, SR_UTILS_NS::String>& owners)
    {
        auto&& result = AutomationJson::MakeObject();
        result.Set("sound", AutomationJson::MakeString(snapshot.path));

        if (auto&& pIt = owners.find(snapshot.pHandle); pIt != owners.end()) {
            result.Set("object", AutomationJson::MakeString(pIt->second));
        }

        result.Set("state", AutomationJson::MakeString(!snapshot.isStarted ? "loading" : (snapshot.isPaused ? "paused" : "playing")));
        result.Set("gain", AutomationJson::MakeNumber(snapshot.gain));
        result.Set("audible", AutomationJson::MakeNumber(snapshot.audibleGain));
        result.Set("pitch", AutomationJson::MakeNumber(snapshot.pitch));
        result.Set("time", AutomationJson::MakeNumber(snapshot.playbackPosition));
        result.Set("duration", AutomationJson::MakeNumber(snapshot.duration));
        result.Set("loop", AutomationJson::MakeBool(snapshot.isLooped));
        result.Set("streaming", AutomationJson::MakeBool(snapshot.isStreaming));

        if (snapshot.isSpatial) {
            result.Set("distance", AutomationJson::MakeNumber(snapshot.distance));
        }

        return result;
    }

    void RegisterAudio(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "audio.sources",
            "Sounds that play, wait for loading or are paused, with the object of the AudioSource; audible - gain with the distance "
            "attenuation; outputGain - what really reaches the device: 0 when muted, unfocused or no sound was played yet",
            "minAudible: number - only sounds at least this loud, default 0",
            [](AutomationCall& call, Engine& engine) {
                SR_UTILS_NS::Map<void*, SR_UTILS_NS::String> owners;
                if (auto&& pScene = engine.GetScene()) {
                    for (auto&& pRoot : pScene->GetRootSceneObjects()) {
                        CollectSoundOwners(pRoot, SR_UTILS_NS::String(), owners);
                    }
                }

                auto&& soundManager = SR_AUDIO_NS::SoundManager::Instance();
                const double_t minAudible = call.GetNumber("minAudible", 0.0);

                auto&& sounds = AutomationJson::MakeArray();
                for (auto&& snapshot : soundManager.GetSnapshots()) {
                    if (snapshot.audibleGain >= minAudible) {
                        sounds.Append(DescribeSound(snapshot, owners));
                    }
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("muted", AutomationJson::MakeBool(soundManager.IsMuted()));
                result.Set("outputGain", AutomationJson::MakeNumber(soundManager.GetOutputGain()));
                result.Set("sounds", sounds);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "audio.mute",
            "Silences the output of this process (as --mute): sounds keep playing and stay visible in audio.sources",
            "muted: bool - default true",
            [](AutomationCall& call, Engine&) {
                SR_AUDIO_NS::SoundManager::Instance().SetMuted(call.GetBool("muted", true));
                call.Succeed();
            }
        });
    }
}
