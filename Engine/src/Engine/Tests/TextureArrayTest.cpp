//
// Created by Monika on 12.12.2026.
//

#include <Engine/Tests/TextureArrayTest.h>

#include <Graphics/Types/Texture.h>
#include <Graphics/Loaders/TextureLoader.h>

#include <Utils/Debug.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Resources/ResourceManager.h>

#include <Codegen/TextureArrayTest.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult TextureArrayTest::Run() {
        SR_TRACY_ZONE;

        auto&& resourceManager = SR_UTILS_NS::ResourceManager::Instance();
        const SR_UTILS_NS::Path folder = resourceManager.GetCachePath().Concat("Tests/TextureArray");
        const SR_UTILS_NS::Path resourceFolder = folder.RemoveSubPath(resourceManager.GetResPathRef());
        if (resourceFolder == folder) {
            SR_WARN("TextureArrayTest::Run() : the cache folder is outside of the resources, layers can not be loaded as resources");
            return SR_UTILS_NS::TestExecutionResult::Skipped;
        }

        const SR_UTILS_NS::StringView validFile =
            "sra format\n"
            "use tabs: true\n"
            "use numeric depth: false\n"
            "-r:Root\n"
            "\t-a:layers\n"
            "\t\t-k:i\n"
            "\t\t\t-o:d\n"
            "\t\t\t\t-v:path\n"
            "\t\t\t\t\t-s:Engine/Textures/grid_prototype.png\n"
            "\t\t\t\t-o:color\n"
            "\t\t\t\t\t-v:x\n"
            "\t\t\t\t\t\t-f:0.5\n"
            "\t\t\t\t\t-v:y\n"
            "\t\t\t\t\t\t-f:0.5\n"
            "\t\t\t\t\t-v:z\n"
            "\t\t\t\t\t\t-f:0.5\n"
            "\t\t-k:i\n"
            "\t\t\t-o:d\n"
            "\t\t\t\t-v:path\n"
            "\t\t\t\t\t-s:Engine/Textures/noise.png\n";

        const SR_UTILS_NS::StringView mismatchFile =
            "sra format\n"
            "use tabs: true\n"
            "use numeric depth: false\n"
            "-r:Root\n"
            "\t-a:layers\n"
            "\t\t-k:i\n"
            "\t\t\t-o:d\n"
            "\t\t\t\t-v:path\n"
            "\t\t\t\t\t-s:Engine/Textures/grid_prototype.png\n"
            "\t\t-k:i\n"
            "\t\t\t-o:d\n"
            "\t\t\t\t-v:path\n"
            "\t\t\t\t\t-s:Engine/Textures/uv.png\n";

        if (!folder.CreateDirectories() || !SR_UTILS_NS::FileSystem::WriteToFile(folder.Concat("Valid.srtexarray").View(), validFile)
            || !SR_UTILS_NS::FileSystem::WriteToFile(folder.Concat("Mismatch.srtexarray").View(), mismatchFile)) {
            SR_ERROR("TextureArrayTest::Run() : failed to write test files to \"{}\"", folder);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        SR_GRAPH_NS::TextureLoadInfo info;
        info.format = SR_GRAPH_NS::ImageFormat::RGBA8_UNORM;
        info.channels = 4;
        info.mips = 1;

        uint32_t layers = 0;
        auto&& pArray = SR_GTYPES_NS::Texture::LoadArrayLayers(resourceFolder.Concat("Valid.srtexarray"), info, layers);
        if (!pArray || layers != 2 || pArray->GetWidth() != 512 || pArray->GetHeight() != 512 * 2) {
            SR_ERROR("TextureArrayTest::Run() : expected 2 layers 512x512, got {} layers {}x{}",
                layers, pArray ? pArray->GetWidth() : 0, pArray ? pArray->GetHeight() : 0);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        auto&& pSecond = SR_GRAPH_NS::TextureLoader::Load("Engine/Textures/noise.png", info);
        const uint64_t layerSize = static_cast<uint64_t>(pArray->GetWidth()) * (pArray->GetHeight() / 2) * info.channels;
        if (!pSecond || pSecond->GetWidth() != 512 || pSecond->GetHeight() != 512
            || std::memcmp(pArray->GetData() + layerSize, pSecond->GetData(), layerSize) != 0) {
            SR_ERROR("TextureArrayTest::Run() : the second layer does not match its source image");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        auto&& pFirst = SR_GRAPH_NS::TextureLoader::Load("Engine/Textures/grid_prototype.png", info);
        if (!pFirst) {
            SR_ERROR("TextureArrayTest::Run() : failed to load the first layer source image");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        for (uint64_t i = 0; i < layerSize; ++i) {
            const int32_t expected = (i % info.channels) < 3 ? (pFirst->GetData()[i] + 1) / 2 : pFirst->GetData()[i];
            if (std::abs(static_cast<int32_t>(pArray->GetData()[i]) - expected) > 1) {
                SR_ERROR("TextureArrayTest::Run() : the layer color is not applied: byte {} is {}, expected {}", i, pArray->GetData()[i], expected);
                return SR_UTILS_NS::TestExecutionResult::Error;
            }
        }

        {
            SR_UTILS_NS::DebugExpectedErrorsScope expectedErrors;
            if (SR_GTYPES_NS::Texture::LoadArrayLayers(resourceFolder.Concat("Mismatch.srtexarray"), info, layers) || layers != 0) {
                SR_ERROR("TextureArrayTest::Run() : layers of different sizes must be rejected");
                return SR_UTILS_NS::TestExecutionResult::Error;
            }
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }
}
