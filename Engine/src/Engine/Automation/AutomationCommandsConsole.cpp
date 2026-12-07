//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr double_t AUTOMATION_CONSOLE_TIMEOUT = 10.0;

    void RegisterConsole(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "console.execute",
            "Runs a line in the game console. The game takes requests with Automation::TakeConsoleRequest "
            "and answers with RespondConsole; without such a handler the call times out",
            "line: string; timeout: number - seconds, default 10",
            [](AutomationCall& call, Engine&) {
                const auto line = call.GetString("line");
                if (line.empty()) {
                    call.Fail("line is required");
                    return;
                }

                const uint64_t request = Automation::Instance().AddConsoleRequest(line);

                call.Wait([request](AutomationCall& waiting, Engine&) {
                    SR_UTILS_NS::String output;
                    if (!Automation::Instance().TakeConsoleResponse(request, output)) {
                        return;
                    }

                    auto&& result = AutomationJson::MakeObject();
                    result.Set("output", AutomationJson::MakeString(output));
                    waiting.Succeed(std::move(result));
                }, AUTOMATION_CONSOLE_TIMEOUT, [request]() {
                    Automation::Instance().RemoveConsoleRequest(request);
                });
            }
        });
    }
}
