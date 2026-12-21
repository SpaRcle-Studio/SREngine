//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Utils/Common/CLIManager.h>
#include <Utils/Platform/Platform.h>
#include <Utils/World/Scene.h>

namespace SR_CORE_NS::AutomationCommands {
    void RegisterAll(Automation& automation) {
        RegisterCore(automation);
        RegisterLog(automation);
        RegisterWait(automation);
        RegisterTime(automation);
        RegisterConsole(automation);
        RegisterCapture(automation);
        RegisterScene(automation);
        RegisterInput(automation);
        RegisterAudio(automation);
        RegisterEditor(automation);
        RegisterRender(automation);
    }

    void RegisterCore(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "rpc.hello",
            "Authorizes the connection; must be the first call",
            "token: string - token from the discovery file",
            [](AutomationCall& call, Engine& engine) {
                auto&& automation = Automation::Instance();
                if (!automation.Authorize(call.GetClient(), call.GetString("token"))) {
                    call.Fail("invalid token", AutomationError::Unauthorized);
                    return;
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("protocol", AutomationJson::MakeInt(Automation::PROTOCOL_VERSION));
                result.Set("pid", AutomationJson::MakeInt(SR_PLATFORM_NS::GetCurrentProcessId()));
                result.Set("mode", AutomationJson::MakeString(engine.GetEditor() ? "editor" : "game"));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "rpc.cancel",
            "Cancels a pending call of this connection (its response comes with the cancelled error)",
            "id: the id of the call to cancel",
            [](AutomationCall& call, Engine&) {
                auto&& id = call.GetParam("id");
                if (!id.IsValid()) {
                    call.Fail("id is required");
                    return;
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("cancelled", AutomationJson::MakeBool(Automation::Instance().CancelCall(call.GetClient(), id)));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "rpc.describe",
            "Lists all commands with their parameters",
            "",
            [](AutomationCall& call, Engine&) {
                auto&& commands = AutomationJson::MakeArray();
                for (auto&& command : Automation::Instance().GetCommands()) {
                    auto&& entry = AutomationJson::MakeObject();
                    entry.Set("name", AutomationJson::MakeString(command.name));
                    entry.Set("description", AutomationJson::MakeString(command.description));
                    entry.Set("params", AutomationJson::MakeString(command.params));
                    commands.Append(entry);
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("commands", commands);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "engine.info",
            "Process, mode, project, scene and simulation state",
            "",
            [](AutomationCall& call, Engine& engine) {
                auto&& cli = SR_UTILS_NS::CLIManager::Instance();
                auto&& pScene = engine.GetScene();

                auto&& result = AutomationJson::MakeObject();
                result.Set("pid", AutomationJson::MakeInt(SR_PLATFORM_NS::GetCurrentProcessId()));
                result.Set("mode", AutomationJson::MakeString(engine.GetEditor() ? "editor" : "game"));
                result.Set("editorVisible", AutomationJson::MakeBool(engine.GetEditor() && !engine.IsGameMode()));
                result.Set("headless", AutomationJson::MakeBool(cli.IsHeadlessMode()));
                result.Set("project", AutomationJson::MakeString(cli.GetProjectPath() ? cli.GetProjectPath()->ToStringView() : SR_UTILS_NS::StringView()));
                result.Set("scene", AutomationJson::MakeString(pScene ? pScene->GetPath().ToStringView() : SR_UTILS_NS::StringView()));
                result.Set("frame", AutomationJson::MakeInt(static_cast<int64_t>(Automation::Instance().GetFrame())));
                result.Set("active", AutomationJson::MakeBool(engine.IsActive()));
                result.Set("paused", AutomationJson::MakeBool(engine.IsPauseRequested()));
                result.Set("gameMode", AutomationJson::MakeBool(engine.IsGameMode()));
                result.Set("focused", AutomationJson::MakeBool(engine.IsApplicationFocused()));
                result.Set("fps", AutomationJson::MakeNumber(engine.GetFramerate()));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "engine.quit",
            "Closes the application",
            "",
            [](AutomationCall& call, Engine& engine) {
                engine.RequestQuit();
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "events.subscribe",
            "Chooses which events the connection receives (method \"event\")",
            "log: string - none|errors|warnings|all; script: bool - flags and script events",
            [](AutomationCall& call, Engine&) {
                const auto log = call.GetString("log", "none");

                AutomationLogLevel level = AutomationLogLevel::None;
                if (log == "errors") {
                    level = AutomationLogLevel::Errors;
                }
                else if (log == "warnings") {
                    level = AutomationLogLevel::Warnings;
                }
                else if (log == "all") {
                    level = AutomationLogLevel::All;
                }
                else if (log != "none") {
                    call.Fail("log must be none, errors, warnings or all");
                    return;
                }

                if (auto&& pClient = Automation::Instance().FindClient(call.GetClient())) {
                    pClient->log = level;
                    pClient->scriptEvents = call.GetBool("script", false);
                }
                call.Succeed();
            }
        });
    }
}
