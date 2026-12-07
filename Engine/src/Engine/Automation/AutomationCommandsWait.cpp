//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>

#include <Utils/TaskManager/TaskManager.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr double_t AUTOMATION_DEFAULT_WAIT_TIMEOUT = 30.0;
    /// Загруженное задачей уходит на GPU и в атласы в следующих кадрах
    static constexpr int64_t AUTOMATION_DEFAULT_IDLE_FRAMES = 5;

    void RegisterWait(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "wait.frames",
            "Completes after the given number of engine frames",
            "count: int; timeout: number - seconds, default 30 + count / 10",
            [](AutomationCall& call, Engine&) {
                const auto count = static_cast<uint64_t>(SR_MAX(call.GetInt("count", 1), static_cast<int64_t>(0)));
                const uint64_t target = Automation::Instance().GetFrame() + count;
                call.Wait([target](AutomationCall& waiting, Engine&) {
                    if (Automation::Instance().GetFrame() >= target) {
                        waiting.Succeed();
                    }
                }, AUTOMATION_DEFAULT_WAIT_TIMEOUT + static_cast<double_t>(count) / 10.0);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "wait.seconds",
            "Completes after the given real time",
            "seconds: number",
            [](AutomationCall& call, Engine&) {
                const double_t seconds = SR_MAX(call.GetNumber("seconds", 0.0), 0.0);
                const auto duration = std::chrono::duration<double_t>(seconds);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(duration);
                call.Wait([deadline](AutomationCall& waiting, Engine&) {
                    if (std::chrono::steady_clock::now() >= deadline) {
                        waiting.Succeed();
                    }
                }, seconds + AUTOMATION_DEFAULT_WAIT_TIMEOUT);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "wait.flag",
            "Completes when the game sets the flag (Automation::SetFlag), or clears it with value false",
            "name: string; value: bool - default true; timeout: number - seconds, default 30",
            [](AutomationCall& call, Engine&) {
                const auto name = call.GetString("name");
                if (name.empty()) {
                    call.Fail("name is required");
                    return;
                }

                const bool value = call.GetBool("value", true);
                call.Wait([name, value](AutomationCall& waiting, Engine&) {
                    if (Automation::Instance().HasFlag(name) == value) {
                        waiting.Succeed();
                    }
                }, AUTOMATION_DEFAULT_WAIT_TIMEOUT);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "wait.log",
            "Completes when a log line containing the text appears after the sequence number",
            "contains: string; since: int - default 0 (whole history); level: string - errors|warnings|all; timeout: number - seconds, default 30",
            [](AutomationCall& call, Engine&) {
                const auto contains = call.GetString("contains");
                if (contains.empty()) {
                    call.Fail("contains is required");
                    return;
                }

                const auto level = call.GetString("level", "all");
                uint64_t since = static_cast<uint64_t>(SR_MAX(call.GetInt("since", 0), 0));

                call.Wait([contains, level, since](AutomationCall& waiting, Engine&) mutable {
                    for (auto&& line : Automation::Instance().GetLogHistory()) {
                        if (line.sequence <= since) {
                            continue;
                        }

                        since = line.sequence;

                        const bool isError = SR_UTILS_NS::IsErrorLogType(line.type);
                        const bool isWarning = SR_UTILS_NS::IsWarningLogType(line.type);
                        if ((level == "errors" && !isError) || (level == "warnings" && !isError && !isWarning)) {
                            continue;
                        }

                        if (line.text.find(contains) == SR_UTILS_NS::String::npos) {
                            continue;
                        }

                        auto&& result = AutomationJson::MakeObject();
                        result.Set("sequence", AutomationJson::MakeInt(static_cast<int64_t>(line.sequence)));
                        result.Set("text", AutomationJson::MakeString(line.text));
                        waiting.Succeed(std::move(result));
                        return;
                    }
                }, AUTOMATION_DEFAULT_WAIT_TIMEOUT);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "wait.idle",
            "Completes when no asynchronous loading tasks (textures, fonts, meshes, sounds) ran for the given number of frames",
            "frames: int - default 5; timeout: number - seconds, default 30",
            [](AutomationCall& call, Engine&) {
                const uint64_t frames = static_cast<uint64_t>(SR_MAX(call.GetInt("frames", AUTOMATION_DEFAULT_IDLE_FRAMES), static_cast<int64_t>(1)));
                uint64_t idleFrames = 0;

                call.Wait([frames, idleFrames](AutomationCall& waiting, Engine&) mutable {
                    idleFrames = SR_UTILS_NS::TaskManager::Instance().GetActiveTasksCount() == 0 ? idleFrames + 1 : 0;
                    if (idleFrames >= frames) {
                        waiting.Succeed();
                    }
                }, AUTOMATION_DEFAULT_WAIT_TIMEOUT);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "flags.list",
            "Flags currently set by the game",
            "",
            [](AutomationCall& call, Engine&) {
                auto&& flags = AutomationJson::MakeArray();
                for (auto&& flag : Automation::Instance().GetFlags()) {
                    flags.Append(AutomationJson::MakeString(flag));
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("flags", flags);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "flags.clear",
            "Clears one flag or all flags",
            "name: string - omit to clear all",
            [](AutomationCall& call, Engine&) {
                auto&& automation = Automation::Instance();
                if (call.HasParam("name")) {
                    automation.ClearFlag(call.GetString("name"));
                }
                else {
                    automation.ClearFlags();
                }
                call.Succeed();
            }
        });
    }
}
