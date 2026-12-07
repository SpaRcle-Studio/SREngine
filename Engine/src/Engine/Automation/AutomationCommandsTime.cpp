//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Utils/Types/GameClock.h>
#include <Utils/Types/Time.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr double_t AUTOMATION_STEP_TIMEOUT = 30.0;
    /// Кадров без единого выполненного шага, после которых считается, что сцена не симулируется (headless, загрузка)
    static constexpr uint64_t AUTOMATION_STEP_STALL_FRAMES = 300;

    void RegisterTime(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "time.info",
            "Pause state, game clock and frame times",
            "",
            [](AutomationCall& call, Engine& engine) {
                auto&& clock = SR_HTYPES_NS::GameClock::Instance();
                auto&& time = SR_HTYPES_NS::Time::Instance();

                auto&& result = AutomationJson::MakeObject();
                result.Set("frame", AutomationJson::MakeInt(static_cast<int64_t>(Automation::Instance().GetFrame())));
                result.Set("active", AutomationJson::MakeBool(engine.IsActive()));
                result.Set("paused", AutomationJson::MakeBool(engine.IsPauseRequested()));
                result.Set("pendingSteps", AutomationJson::MakeInt(engine.GetPausedFixedSteps()));
                result.Set("speed", AutomationJson::MakeNumber(engine.GetSpeed()));
                result.Set("gameTime", AutomationJson::MakeNumber(clock.GetTime()));
                result.Set("timeScale", AutomationJson::MakeNumber(clock.GetTimeScale()));
                result.Set("deltaTime", AutomationJson::MakeNumber(time.DeltaTime()));
                result.Set("fixedDeltaTime", AutomationJson::MakeNumber(time.FixedDeltaTime()));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "time.pause",
            "Pauses the scene update (frames and rendering continue); lifted when the last connection that paused closes",
            "",
            [](AutomationCall& call, Engine& engine) {
                Automation::Instance().TakePause(call.GetClient(), engine);
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "time.resume",
            "Resumes the scene update and drops pending steps",
            "",
            [](AutomationCall& call, Engine& engine) {
                Automation::Instance().Resume(engine);
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "time.step",
            "Pauses and runs exactly the given number of fixed simulation steps, one per frame with the fixed delta time; "
            "completes when they ran or the pause was lifted, fails if the scene does not simulate",
            "steps: int - default 1; timeout: number - seconds, default 30 + steps / 10",
            [](AutomationCall& call, Engine& engine) {
                if (!engine.IsActive()) {
                    call.Fail("the scene is not running (editor without Play?)");
                    return;
                }

                const auto steps = static_cast<uint32_t>(SR_CLAMP(call.GetInt("steps", 1), static_cast<int64_t>(1), static_cast<int64_t>(SR_UINT32_MAX)));

                Automation::Instance().TakePause(call.GetClient(), engine);
                engine.AddPausedFixedSteps(steps);

                uint32_t lastPending = engine.GetPausedFixedSteps();
                uint64_t lastProgressFrame = Automation::Instance().GetFrame();

                call.Wait([steps, lastPending, lastProgressFrame](AutomationCall& waiting, Engine& waitingEngine) mutable {
                    const uint32_t pending = waitingEngine.GetPausedFixedSteps();
                    const uint64_t frame = Automation::Instance().GetFrame();

                    if (pending == 0) {
                        auto&& result = AutomationJson::MakeObject();
                        result.Set("steps", AutomationJson::MakeInt(steps));
                        result.Set("interrupted", AutomationJson::MakeBool(!waitingEngine.IsPauseRequested()));
                        waiting.Succeed(std::move(result));
                        return;
                    }

                    if (pending != lastPending) {
                        lastPending = pending;
                        lastProgressFrame = frame;
                        return;
                    }

                    if (!waitingEngine.IsActive() || frame - lastProgressFrame > AUTOMATION_STEP_STALL_FRAMES) {
                        waitingEngine.ClearPausedFixedSteps();
                        waiting.Fail("the scene does not simulate (stopped, headless or loading), {} of {} steps left"_format(pending, steps));
                    }
                }, AUTOMATION_STEP_TIMEOUT + static_cast<double_t>(steps) / 10.0, [&engine]() {
                    engine.ClearPausedFixedSteps();
                });
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "time.speed",
            "Simulation speed multiplier of the engine; the value before Automation returns when the last connection that changed it closes",
            "value: number",
            [](AutomationCall& call, Engine& engine) {
                if (!call.HasParam("value")) {
                    call.Fail("value is required");
                    return;
                }

                Automation::Instance().ChangeSpeed(call.GetClient(), engine, static_cast<float_t>(SR_MAX(call.GetNumber("value", 1.0), 0.0)));
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "time.timescale",
            "Game clock time scale (GameClock), local to this process; the value before Automation returns when the last "
            "connection that changed it closes",
            "value: number",
            [](AutomationCall& call, Engine&) {
                if (!call.HasParam("value")) {
                    call.Fail("value is required");
                    return;
                }

                Automation::Instance().ChangeTimeScale(call.GetClient(), static_cast<float_t>(SR_MAX(call.GetNumber("value", 1.0), 0.0)));
                call.Succeed();
            }
        });
    }
}
