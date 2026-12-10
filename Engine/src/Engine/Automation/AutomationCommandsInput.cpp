//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>

#include <Utils/Input/InputSystem.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr int64_t AUTOMATION_DEFAULT_PRESS_FRAMES = 2;
    static constexpr double_t AUTOMATION_INPUT_TIMEOUT = 30.0;

    static bool ParseKey(const SR_UTILS_NS::String& name, SR_UTILS_NS::KeyCode& key) {
        if (name == "left") {
            key = SR_UTILS_NS::KeyCode::MouseLeft;
            return true;
        }

        if (name == "right") {
            key = SR_UTILS_NS::KeyCode::MouseRight;
            return true;
        }

        if (name == "middle") {
            key = SR_UTILS_NS::KeyCode::MouseMiddle;
            return true;
        }

        return !name.empty() && SR_UTILS_NS::EnumReflector::FromString<SR_UTILS_NS::KeyCode>(SR_UTILS_NS::StringAtom(name), key);
    }

    /// down держит клавишу за соединением (отпускается при его закрытии); press отпускает сам, отмена тоже отпускает
    static void PressKey(AutomationCall& call, SR_UTILS_NS::KeyCode key) {
        auto&& input = SR_UTILS_NS::Input::Instance();
        auto&& pClient = Automation::Instance().FindClient(call.GetClient());
        const auto action = call.GetString("action", "press");

        if (action == "down") {
            input.SetVirtualKey(key, true);
            if (pClient) {
                pClient->heldKeys.emplace_back(key);
            }
            call.Succeed();
            return;
        }

        if (action == "up") {
            if (pClient) {
                for (uint64_t i = 0; i < pClient->heldKeys.size(); ++i) {
                    if (pClient->heldKeys[i] == key) {
                        pClient->heldKeys.erase(pClient->heldKeys.begin() + static_cast<int64_t>(i));
                        input.SetVirtualKey(key, false);
                        break;
                    }
                }
            }
            call.Succeed();
            return;
        }

        if (action != "press") {
            call.Fail("action must be down, up or press");
            return;
        }

        input.SetVirtualKey(key, true);

        const auto release = [key]() {
            SR_UTILS_NS::Input::Instance().SetVirtualKey(key, false);
        };

        if (call.HasParam("seconds")) {
            const double_t seconds = SR_MAX(call.GetNumber("seconds", 0.0), 0.0);
            const auto duration = std::chrono::duration<double_t>(seconds);
            const auto releaseTime = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(duration);

            call.Wait([release, releaseTime](AutomationCall& waiting, Engine&) {
                if (std::chrono::steady_clock::now() < releaseTime) {
                    return;
                }

                release();
                waiting.Succeed();
            }, seconds + AUTOMATION_INPUT_TIMEOUT, release);
            return;
        }

        const auto frames = static_cast<uint64_t>(SR_MAX(call.GetInt("frames", AUTOMATION_DEFAULT_PRESS_FRAMES), static_cast<int64_t>(1)));
        const uint64_t releaseFrame = Automation::Instance().GetFrame() + frames;

        call.Wait([release, releaseFrame](AutomationCall& waiting, Engine&) {
            if (Automation::Instance().GetFrame() < releaseFrame) {
                return;
            }

            release();
            waiting.Succeed();
        }, AUTOMATION_INPUT_TIMEOUT + static_cast<double_t>(frames) / 10.0, release);
    }

    void RegisterInput(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "input.key",
            "Virtual key: works without window focus and adds to the real keyboard",
            "key: string - KeyCode name (W, Space, LShift, Escape...); action: string - press (default)|down|up; "
            "frames: int - press length, default 2; seconds: number - press length instead of frames",
            [](AutomationCall& call, Engine&) {
                SR_UTILS_NS::KeyCode key;
                if (!ParseKey(call.GetString("key"), key)) {
                    call.Fail("unknown key '{}'"_format(call.GetString("key")));
                    return;
                }
                PressKey(call, key);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.mouse",
            "Virtual mouse button",
            "button: string - left (default)|right|middle|MouseButton4|MouseButton5; action, frames, seconds - as input.key",
            [](AutomationCall& call, Engine&) {
                SR_UTILS_NS::KeyCode key;
                if (!ParseKey(call.GetString("button", "left"), key) || static_cast<uint8_t>(key) > static_cast<uint8_t>(SR_UTILS_NS::KeyCode::MouseButton5)) {
                    call.Fail("unknown mouse button '{}'"_format(call.GetString("button")));
                    return;
                }
                PressKey(call, key);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.drag",
            "Mouse movement in pixels (camera look), spread evenly over frames",
            "dx: number; dy: number; frames: int - default 1",
            [](AutomationCall& call, Engine&) {
                const auto frames = static_cast<uint64_t>(SR_MAX(call.GetInt("frames", 1), static_cast<int64_t>(1)));
                const SR_MATH_NS::FVector2 step(
                    static_cast<float_t>(call.GetNumber("dx", 0.0) / static_cast<double_t>(frames)),
                    static_cast<float_t>(call.GetNumber("dy", 0.0) / static_cast<double_t>(frames))
                );

                uint64_t remaining = frames;
                call.Wait([step, remaining](AutomationCall& waiting, Engine&) mutable {
                    SR_UTILS_NS::Input::Instance().AddVirtualMouseDrag(step);
                    if (--remaining == 0) {
                        waiting.Succeed();
                    }
                }, AUTOMATION_INPUT_TIMEOUT + static_cast<double_t>(frames) / 10.0);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.scroll",
            "Mouse wheel for the next frame",
            "dy: number - wheel steps; dx: number",
            [](AutomationCall& call, Engine&) {
                SR_UTILS_NS::Input::Instance().AddVirtualMouseScroll(SR_MATH_NS::FVector2(
                    static_cast<float_t>(call.GetNumber("dx", 0.0)),
                    static_cast<float_t>(call.GetNumber("dy", 0.0))
                ));
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.text",
            "Typed text (UTF-8) for the next frame, as from the keyboard layout",
            "text: string - up to 255 bytes",
            [](AutomationCall& call, Engine&) {
                const auto text = call.GetString("text");
                if (text.empty() || text.size() > 255) {
                    call.Fail("text must be 1..255 bytes");
                    return;
                }

                SR_UTILS_NS::InputTextEvent event;
                event.SetText(text);
                SR_UTILS_NS::Input::Instance().AddTextEvent(std::move(event));
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.system",
            "Keyboard and mouse of the OS (off with --no-system-input): on - the user drives the window after clicking it, "
            "virtual input still adds to it",
            "enabled: bool - default true",
            [](AutomationCall& call, Engine&) {
                auto&& input = SR_UTILS_NS::Input::Instance();
                const bool wasEnabled = input.IsSystemInputEnabled();
                input.SetSystemInputEnabled(call.GetBool("enabled", true));

                auto&& result = AutomationJson::MakeObject();
                result.Set("enabled", AutomationJson::MakeBool(input.IsSystemInputEnabled()));
                result.Set("was", AutomationJson::MakeBool(wasEnabled));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "input.release",
            "Releases all virtual keys and buttons of all connections",
            "",
            [](AutomationCall& call, Engine&) {
                SR_UTILS_NS::Input::Instance().ReleaseVirtualKeys();
                for (auto&& client : Automation::Instance().GetClients()) {
                    client.heldKeys.clear();
                }
                call.Succeed();
            }
        });
    }
}
