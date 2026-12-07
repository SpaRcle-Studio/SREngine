//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Graphics/Render/RenderScene.h>
#include <Graphics/Types/FrameCapture.h>

#include <Utils/Platform/Platform.h>
#include <Utils/TaskManager/TaskManager.h>
#include <Utils/Types/RefObject.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr double_t AUTOMATION_CAPTURE_TIMEOUT = 30.0;
    static constexpr int64_t AUTOMATION_CAPTURE_IDLE_FRAMES = 5;
    static constexpr double_t AUTOMATION_CAPTURE_IDLE_TIMEOUT = 15.0;

    /// Кодирование и запись в задаче TaskManager: результат читает вызов в потоке движка
    class AutomationCaptureJob final : public SR_HTYPES_NS::RefObject<AutomationCaptureJob> {
    public:
        SR_UTILS_NS::Vector<SR_MATH_NS::FColor> pixels;
        std::atomic<bool> isDone = false;
        std::atomic<bool> isSucceeded = false;
    };

    static bool WritePng(const SR_UTILS_NS::Path& path, const SR_UTILS_NS::String& png) {
        /// Path::CreateDirectories идет через VFS, а он не знает произвольных абсолютных путей
        const auto directory = path.GetFolder();
        if (!SR_PLATFORM_NS::IsDirectoryExists(directory.ToStringView()) && !SR_PLATFORM_NS::CreateDirectories(directory.ToStringView())) {
            return false;
        }

        std::fstream stream;
        if (!SR_PLATFORM_NS::OpenFileStream(stream, path.ToStringView(), std::ios::out | std::ios::trunc | std::ios::binary)) {
            return false;
        }

        stream.write(png.data(), static_cast<std::streamsize>(png.size()));
        return stream.good();
    }

    void RegisterCapture(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "capture.screenshot",
            "Saves a presented frame of the main camera (editor: the scene view) to a PNG file. First waits until "
            "asynchronous loading (textures, fonts, meshes) is idle for idleFrames frames, at most idleTimeout seconds",
            "path: string - absolute path of the PNG; waitIdle: bool - default true; idleFrames: int - default 5; "
            "idleTimeout: number - seconds, default 15; timeout: number - seconds, default 30",
            [](AutomationCall& call, Engine&) {
                const SR_UTILS_NS::Path path(call.GetString("path"));
                if (path.empty() || !SR_PLATFORM_NS::IsAbsolutePath(path.ToStringView())) {
                    call.Fail("path must be an absolute path");
                    return;
                }

                const bool waitIdle = call.GetBool("waitIdle", true);
                const uint64_t idleFrames = static_cast<uint64_t>(SR_MAX(call.GetInt("idleFrames", AUTOMATION_CAPTURE_IDLE_FRAMES), static_cast<int64_t>(1)));
                const auto idleDuration = std::chrono::duration<double_t>(SR_MAX(call.GetNumber("idleTimeout", AUTOMATION_CAPTURE_IDLE_TIMEOUT), 0.0));
                const auto idleDeadline = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(idleDuration);

                SR_GTYPES_NS::FrameCaptureTarget target;
                SR_HTYPES_NS::Ref<AutomationCaptureJob> pJob;
                uint64_t idleCount = 0;
                bool isIdle = !waitIdle;

                call.Wait([target, pJob, idleCount, isIdle, idleFrames, idleDeadline, path](AutomationCall& waiting, Engine& engine) mutable {
                    if (pJob) {
                        if (!pJob->isDone) {
                            return;
                        }

                        if (!pJob->isSucceeded) {
                            waiting.Fail("failed to encode or write '{}'"_format(path.ToStringView()));
                            return;
                        }

                        auto&& result = AutomationJson::MakeObject();
                        result.Set("path", AutomationJson::MakeString(path.ToStringView()));
                        result.Set("width", AutomationJson::MakeInt(target.width));
                        result.Set("height", AutomationJson::MakeInt(target.height));
                        /// false - загрузка не закончилась за idleTimeout: на снимке могут быть не все тексты и текстуры
                        result.Set("idle", AutomationJson::MakeBool(isIdle));
                        waiting.Succeed(std::move(result));
                        return;
                    }

                    if (target.request == SR_ID_INVALID) {
                        if (!isIdle) {
                            idleCount = SR_UTILS_NS::TaskManager::Instance().GetActiveTasksCount() == 0 ? idleCount + 1 : 0;
                            if (idleCount < idleFrames && std::chrono::steady_clock::now() < idleDeadline) {
                                return;
                            }
                            isIdle = idleCount >= idleFrames;
                        }

                        auto&& pRenderScene = engine.GetRenderScene();
                        const auto error = SR_GTYPES_NS::FrameCapture::RequestTarget(pRenderScene ? &*pRenderScene : nullptr, target);
                        if (!error.empty()) {
                            waiting.Fail(error);
                            return;
                        }

                        waiting.SetCancel([pPipeline = target.pPipeline, request = target.request]() {
                            SR_GTYPES_NS::FrameCaptureTarget cancelled;
                            cancelled.pPipeline = pPipeline;
                            cancelled.request = request;
                            SR_GTYPES_NS::FrameCapture::ReleaseTarget(cancelled);
                        });
                        return;
                    }

                    if (!SR_GTYPES_NS::FrameCapture::IsTargetReady(target)) {
                        return;
                    }

                    auto pNewJob = AutomationCaptureJob::MakeShared();
                    const bool isRead = SR_GTYPES_NS::FrameCapture::ReadTarget(target, pNewJob->pixels);
                    SR_GTYPES_NS::FrameCapture::ReleaseTarget(target);
                    waiting.SetCancel({});

                    if (!isRead) {
                        waiting.Fail("failed to read the captured frame");
                        return;
                    }

                    pJob = pNewJob;
                    SR_UTILS_NS::TaskManager::Instance().ExecuteAsync([pJob, width = target.width, height = target.height, path](auto&&) {
                        SR_TRACY_ZONE_N("Automation capture encode");
                        const auto png = SR_GTYPES_NS::FrameCapture::EncodePng(pJob->pixels, width, height, width, height);
                        pJob->pixels.clear();
                        pJob->isSucceeded = !png.empty() && WritePng(path, png);
                        pJob->isDone = true;
                    }, SR_UTILS_NS::TaskPriority::Normal);
                }, AUTOMATION_CAPTURE_TIMEOUT);
            }
        });
    }
}
