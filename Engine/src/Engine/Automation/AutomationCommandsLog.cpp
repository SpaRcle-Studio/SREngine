//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>

namespace SR_CORE_NS::AutomationCommands {
    void RegisterLog(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "log.read",
            "Log lines after a sequence number (the history keeps the last lines since the engine creation)",
            "since: int - last seen sequence, 0 - from the start; level: string - errors|warnings|all; contains: string; limit: int",
            [](AutomationCall& call, Engine&) {
                auto&& automation = Automation::Instance();
                const auto since = static_cast<uint64_t>(SR_MAX(call.GetInt("since", 0), 0));
                const auto level = call.GetString("level", "all");
                const auto contains = call.GetString("contains");
                const auto limit = static_cast<uint64_t>(SR_CLAMP(call.GetInt("limit", 200), static_cast<int64_t>(1), static_cast<int64_t>(4096)));

                auto&& lines = AutomationJson::MakeArray();
                uint64_t count = 0;
                uint64_t last = since;

                for (auto&& line : automation.GetLogHistory()) {
                    if (line.sequence <= since) {
                        continue;
                    }

                    if (count >= limit) {
                        break;
                    }

                    last = line.sequence;

                    const bool isError = SR_UTILS_NS::IsErrorLogType(line.type);
                    const bool isWarning = SR_UTILS_NS::IsWarningLogType(line.type);
                    if ((level == "errors" && !isError) || (level == "warnings" && !isError && !isWarning)) {
                        continue;
                    }

                    if (!contains.empty() && line.text.find(contains) == SR_UTILS_NS::String::npos) {
                        continue;
                    }

                    auto&& entry = AutomationJson::MakeObject();
                    entry.Set("sequence", AutomationJson::MakeInt(static_cast<int64_t>(line.sequence)));
                    entry.Set("level", AutomationJson::MakeString(SR_UTILS_NS::EnumReflector::ToStringAtom(line.type).ToStringView()));
                    entry.Set("text", AutomationJson::MakeString(line.text));
                    lines.Append(entry);
                    ++count;
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("lines", lines);
                result.Set("last", AutomationJson::MakeInt(static_cast<int64_t>(last)));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "log.stats",
            "Errors (asserts included), asserts, script errors and warnings since the process start, last log sequence",
            "",
            [](AutomationCall& call, Engine&) {
                auto&& debug = SR_UTILS_NS::Debug::Instance();

                auto&& result = AutomationJson::MakeObject();
                result.Set("errors", AutomationJson::MakeInt(static_cast<int64_t>(debug.GetErrorsCount())));
                result.Set("asserts", AutomationJson::MakeInt(static_cast<int64_t>(debug.GetAssertsCount())));
                result.Set("scriptErrors", AutomationJson::MakeInt(static_cast<int64_t>(debug.GetScriptErrorsCount())));
                result.Set("warnings", AutomationJson::MakeInt(static_cast<int64_t>(debug.GetWarningsCount())));
                result.Set("last", AutomationJson::MakeInt(static_cast<int64_t>(Automation::Instance().GetLogSequence())));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "log.mark",
            "Writes a line to the log; returns the sequence to read or wait from",
            "text: string",
            [](AutomationCall& call, Engine&) {
                const auto since = Automation::Instance().GetLogSequence();

                SR_LOG("AutomationCommands::RegisterLog() : mark '{}'", call.GetString("text"));

                auto&& result = AutomationJson::MakeObject();
                result.Set("since", AutomationJson::MakeInt(static_cast<int64_t>(since)));
                call.Succeed(std::move(result));
            }
        });
    }
}
