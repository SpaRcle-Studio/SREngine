//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/Hierarchy.h>
#include <Engine/GUI/SceneRunner.h>

#include <Utils/World/Scene.h>

namespace SR_CORE_NS::AutomationCommands {
    static SR_CORE_GUI_NS::SceneRunner* FindSceneRunner(AutomationCall& call, Engine& engine) {
        auto&& pEditor = engine.GetEditor();
        auto&& pHierarchy = pEditor ? pEditor->GetWidget<SR_CORE_GUI_NS::Hierarchy>() : nullptr;
        auto&& pSceneRunner = pHierarchy ? dynamic_cast<SR_CORE_GUI_NS::SceneRunner*>(pHierarchy->GetSceneRunnerWidget()) : nullptr;
        if (!pSceneRunner) {
            call.Fail("no editor in this process");
        }
        return pSceneRunner;
    }

    void RegisterEditor(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "editor.state",
            "Editor play state and the current scene",
            "",
            [](AutomationCall& call, Engine& engine) {
                auto&& pScene = engine.GetScene();

                auto&& result = AutomationJson::MakeObject();
                result.Set("hasEditor", AutomationJson::MakeBool(engine.GetEditor() != nullptr));
                result.Set("playing", AutomationJson::MakeBool(engine.IsActive()));
                result.Set("paused", AutomationJson::MakeBool(engine.IsPauseRequested()));
                result.Set("gameMode", AutomationJson::MakeBool(engine.IsGameMode()));
                result.Set("scene", AutomationJson::MakeString(pScene ? pScene->GetPath().ToStringView() : SR_UTILS_NS::StringView()));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "editor.play",
            "Saves the edited scene and runs it as the Play button does; gameMode hides the editor",
            "gameMode: bool - default false",
            [](AutomationCall& call, Engine& engine) {
                auto&& pSceneRunner = FindSceneRunner(call, engine);
                if (!pSceneRunner) {
                    return;
                }

                if (engine.IsActive()) {
                    call.Fail("the scene is already playing");
                    return;
                }

                if (!pSceneRunner->PlayScene()) {
                    call.Fail("failed to play the scene, see the log");
                    return;
                }

                if (call.GetBool("gameMode", false)) {
                    engine.SetGameMode(true);
                }

                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "editor.stop",
            "Stops playing and returns to the edited scene (Stop button)",
            "",
            [](AutomationCall& call, Engine& engine) {
                auto&& pSceneRunner = FindSceneRunner(call, engine);
                if (!pSceneRunner) {
                    return;
                }

                if (!engine.IsActive()) {
                    call.Fail("the scene is not playing");
                    return;
                }

                engine.SetGameMode(false);
                pSceneRunner->StopScene();
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "editor.open",
            "Opens a scene for editing (not while playing); the edited scene is saved first, as Play does",
            "path: string - scene path from Resources; save: bool - save the edited scene first, default true",
            [](AutomationCall& call, Engine& engine) {
                if (!engine.GetEditor()) {
                    call.Fail("no editor in this process");
                    return;
                }

                if (engine.IsActive()) {
                    call.Fail("stop playing first (editor.stop)");
                    return;
                }

                const SR_UTILS_NS::Path path(call.GetString("path"));
                if (path.empty()) {
                    call.Fail("path is required");
                    return;
                }

                auto&& pEdited = engine.GetScene();
                if (pEdited && call.GetBool("save", true) && !pEdited->SaveScene()) {
                    call.Fail("failed to save the edited scene '{}' (pass save: false to drop its changes)"_format(pEdited->GetPath().ToStringView()));
                    return;
                }

                auto&& pScene = SR_WORLD_NS::Scene::LoadScene(path);
                if (!pScene) {
                    call.Fail("failed to load scene '{}'"_format(path.ToStringView()));
                    return;
                }

                if (!call.GetBool("save", true)) {
                    engine.DropEditedScene();
                }
                engine.AddSceneToQueue(pScene);
                call.Succeed();
            }
        });
    }
}
