//
// Created by Monika on 12.07.2025.
//

#include <Engine/Tests/SRSLTest.h>

#include <Graphics/SRSL/PreProcessor.h>

#include <Utils/Debug.h>
#include <Utils/Lexer/Lexer.h>
#include <Utils/Common/LexicalCast.h>
#include <Utils/FileSystem/IVFSBackend.h>

#include <Codegen/SRSLTest.generated.hpp>

namespace SR_CORE_NS::Tests {
    void SRSLTest::AddUsedVertexAttributes(SR_SRSL_NS::SRSLShader* pShader) {
        if (pShader->GetType() == SR_SRSL_NS::ShaderType::Compute) {
            return;
        }

        auto&& pUseStack = pShader->GetUseStack();
        SR_UTILS_NS::VertexLayoutDescription* pLayout = nullptr;

        const auto first = static_cast<uint8_t>(SR_UTILS_NS::VertexAttribute::Position);
        const auto last = static_cast<uint8_t>(SR_UTILS_NS::VertexAttribute::Custom7);

        for (uint8_t index = first; index <= last; ++index) {
            const auto attribute = static_cast<SR_UTILS_NS::VertexAttribute>(index);
            const auto name = SR_UTILS_NS::VertexAttributeToName(attribute);
            if (!pUseStack->IsVariableUsedInEntryPoints(name)) {
                continue;
            }

            bool isShared = false;
            for (auto&& [sharedName, pVariable] : pShader->GetShared()) {
                if (sharedName == name) {
                    isShared = true;
                    break;
                }
            }

            if (isShared) {
                continue;
            }

            auto format = SR_UTILS_NS::VertexAttributeFormat::Float32;
            uint8_t count = 4;

            switch (attribute) {
                case SR_UTILS_NS::VertexAttribute::Position:
                case SR_UTILS_NS::VertexAttribute::Normal:
                    count = 3;
                    break;
                case SR_UTILS_NS::VertexAttribute::Position0:
                case SR_UTILS_NS::VertexAttribute::Position1:
                    count = pShader->GetType() == SR_SRSL_NS::ShaderType::Canvas ? 2 : 3;
                    break;
                case SR_UTILS_NS::VertexAttribute::UV0:
                case SR_UTILS_NS::VertexAttribute::UV1:
                case SR_UTILS_NS::VertexAttribute::UV2:
                case SR_UTILS_NS::VertexAttribute::UV3:
                case SR_UTILS_NS::VertexAttribute::UV4:
                case SR_UTILS_NS::VertexAttribute::UV5:
                case SR_UTILS_NS::VertexAttribute::UV6:
                case SR_UTILS_NS::VertexAttribute::UV7:
                    count = 2;
                    break;
                case SR_UTILS_NS::VertexAttribute::BlendIndices:
                case SR_UTILS_NS::VertexAttribute::BlendIndices2:
                    format = SR_UTILS_NS::VertexAttributeFormat::UInt32;
                    break;
                case SR_UTILS_NS::VertexAttribute::MaterialID0:
                case SR_UTILS_NS::VertexAttribute::MaterialID1:
                case SR_UTILS_NS::VertexAttribute::MaterialID2:
                case SR_UTILS_NS::VertexAttribute::MaterialID3:
                case SR_UTILS_NS::VertexAttribute::MaterialID4:
                case SR_UTILS_NS::VertexAttribute::MaterialID5:
                case SR_UTILS_NS::VertexAttribute::MaterialID6:
                case SR_UTILS_NS::VertexAttribute::MaterialID7:
                    format = SR_UTILS_NS::VertexAttributeFormat::UInt32;
                    count = 1;
                    break;
                case SR_UTILS_NS::VertexAttribute::BlendFactor:
                    count = 1;
                    break;
                default:
                    break;
            }

            if (!pLayout) {
                pLayout = &pShader->GetCreateInfo().vertexLayoutDescriptions.AddLayout();
            }

            pLayout->AddAttribute(attribute, format, count);
        }
    }

    bool SRSLTest::IsEntryShader(const SR_UTILS_NS::Path& path) {
        SR_UTILS_NS::MonotonicAllocator allocator;

        SR_SRSL_NS::SRSLPreProcessor::Includes includes;
        auto&& mainFile = includes.emplace_back();
        mainFile.name = path.RemoveSubPath(CoreResLoader::GetResPath()).ToStringView();

        auto&& lexems = SR_UTILS_NS::Lexer::Instance().Parse(&allocator, 512, path, mainFile.buffer, 0);
        if (lexems.empty()) {
            return false;
        }

        SR_SRSL_NS::ShaderParams params = SR_SRSL_NS::ShaderParams::GetDefault();
        auto&& [processedLexems, result] = SR_SRSL_NS::SRSLPreProcessor::Instance().Process(&allocator, std::move(lexems), includes, params);
        if (result.HasErrors()) {
            return false;
        }

        bool hasShaderType = false;
        bool hasEntryPoint = false;

        for (SR_UTILS_NS::SizeType i = 0; i < processedLexems.size(); ++i) {
            auto&& lexem = processedLexems[i];
            if (lexem.kind != SR_UTILS_NS::LexerDetails::LexemKind::Identifier) {
                continue;
            }

            if (lexem.value == "ShaderType") {
                hasShaderType = true;
                continue;
            }

            const bool isEntryName = lexem.value == "vertex" || lexem.value == "fragment" || lexem.value == "compute";
            if (isEntryName && i + 1 < processedLexems.size() && processedLexems[i + 1].kind == SR_UTILS_NS::LexerDetails::LexemKind::OpeningBracket) {
                hasEntryPoint = true;
            }
        }

        return hasShaderType && hasEntryPoint;
    }

    void SRSLTest::ParseGLSLInterface(SR_UTILS_NS::StringView code, SR_UTILS_NS::StringView direction, SR_UTILS_NS::Vector<InterfaceVariable>& variables) {
        constexpr SR_UTILS_NS::StringView prefix = "layout (location = ";

        SR_UTILS_NS::SizeType lineStart = 0;
        while (lineStart < code.size()) {
            auto lineEnd = code.find("\n", lineStart);
            if (lineEnd == SR_UTILS_NS::StringView::npos) {
                lineEnd = code.size();
            }

            SR_UTILS_NS::StringView line = code.substr(lineStart, lineEnd - lineStart);
            lineStart = lineEnd + 1;

            if (line.find(prefix) != 0) {
                continue;
            }

            const auto locationEnd = line.find(")");
            if (locationEnd == SR_UTILS_NS::StringView::npos) {
                continue;
            }

            InterfaceVariable variable;
            variable.location = SR_UTILS_NS::LexicalCast<uint32_t>(SR_UTILS_NS::String(line.substr(prefix.size(), locationEnd - prefix.size())));

            SR_UTILS_NS::StringView rest = line.substr(locationEnd + 2);
            if (rest.find("flat ") == 0) {
                rest = rest.substr(5);
            }

            if (rest.find(direction) != 0 || rest.size() <= direction.size() || rest[direction.size()] != ' ') {
                continue;
            }

            rest = rest.substr(direction.size() + 1);

            const auto typeEnd = rest.find(" ");
            const auto nameEnd = rest.find(";");
            if (typeEnd == SR_UTILS_NS::StringView::npos || nameEnd == SR_UTILS_NS::StringView::npos || nameEnd < typeEnd) {
                continue;
            }

            variable.type = SR_UTILS_NS::String(rest.substr(0, typeEnd));
            variable.name = SR_UTILS_NS::String(rest.substr(typeEnd + 1, nameEnd - typeEnd - 1));
            variables.emplace_back(variable);
        }
    }

    bool SRSLTest::CheckGLSLStageInterface(const SR_SRSL_NS::ISRSLCodeGenerator::SRSLCodeGenRes& result, const SR_UTILS_NS::Path& file) {
        auto&& vertexIt = result.second.find(SR_GRAPH_NS::ShaderStage::Vertex);
        auto&& fragmentIt = result.second.find(SR_GRAPH_NS::ShaderStage::Fragment);
        if (vertexIt == result.second.end() || fragmentIt == result.second.end()) {
            return true;
        }

        SR_UTILS_NS::Vector<InterfaceVariable> outputs;
        SR_UTILS_NS::Vector<InterfaceVariable> inputs;
        ParseGLSLInterface(vertexIt->second, "out", outputs);
        ParseGLSLInterface(fragmentIt->second, "in", inputs);

        bool isValid = true;

        for (auto&& input : inputs) {
            bool isFound = false;
            for (auto&& output : outputs) {
                if (output.name != input.name) {
                    continue;
                }

                isFound = true;
                if (output.location != input.location || output.type != input.type) {
                    SR_ERROR("SRSLTest::CheckGLSLStageInterface() : \"{}\" is \"{}\" at location {} in vertex, but \"{}\" at location {} in fragment\n\tShader: {}",
                        input.name, output.type, output.location, input.type, input.location, file);
                    isValid = false;
                }
            }

            if (!isFound) {
                SR_ERROR("SRSLTest::CheckGLSLStageInterface() : fragment input \"{}\" is not written by vertex stage\n\tShader: {}", input.name, file);
                isValid = false;
            }
        }

        return isValid;
    }

    SR_UTILS_NS::TestExecutionResult SRSLTest::RunInvalid() {
        SR_TRACY_ZONE;

        auto&& resPath = SR_UTILS_NS::ResourceManager::Instance().GetResPath();

        SR_UTILS_NS::Vector<SR_UTILS_NS::Path> files;
        resPath.Concat("Engine/ModuleTests/SRSL/Invalid").GetFiles(files);

        uint32_t accepted = 0;
        for (auto file : files) {
            if (file.GetExtension() != "srsl") {
                continue;
            }

            file = resPath.Concat(file.RemoveSubPath(resPath));

            m_allocator.ResetMemory();

            bool isLoaded = false;
            {
                SR_UTILS_NS::DebugExpectedErrorsScope expectedErrors;
                isLoaded = static_cast<bool>(SR_SRSL_NS::SRSLShader::Load(&m_allocator, file, SR_SRSL_NS::ShaderParams::GetDefault()));
            }

            if (isLoaded) {
                SR_ERROR("SRSLTest::RunInvalid() : invalid shader was accepted: {}", file);
                ++accepted;
            }
        }

        return accepted == 0 ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
    }

    SR_UTILS_NS::TestExecutionResult SRSLTest::RunPropertyChecks() {
        SR_TRACY_ZONE;

        auto&& file = SR_UTILS_NS::ResourceManager::Instance().GetResPath().Concat("Engine/ModuleTests/SRSL/Regression/negative-defaults.srsl");

        m_allocator.ResetMemory();
        auto&& pShader = SR_SRSL_NS::SRSLShader::Load(&m_allocator, file, SR_SRSL_NS::ShaderParams::GetDefault());
        if (!pShader) {
            SR_ERROR("SRSLTest::RunPropertyChecks() : failed to load {}", file);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        auto&& pBias = pShader->FindField("bias");
        if (!pBias || !pBias->defaultValue.has_value() || !(pBias->defaultValue.value() == SR_GRAPH_NS::ShaderPropertyData(-0.5f))) {
            SR_ERROR("SRSLTest::RunPropertyChecks() : wrong default value of \"bias\"");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        auto&& pDirection = pShader->FindField("direction");
        const SR_GRAPH_NS::ShaderPropertyData expectedDirection(SR_MATH_NS::FVector3(-1.f, 0.f, 2.f));
        if (!pDirection || !pDirection->defaultValue.has_value() || !(pDirection->defaultValue.value() == expectedDirection)) {
            SR_ERROR("SRSLTest::RunPropertyChecks() : wrong default value of \"direction\"");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        /// ivec3 + vec3 + int + int: скаляры ложатся в хвост vec3, CPU округляет конец блока до 16 байт
        auto&& pushConstantsFile = SR_UTILS_NS::ResourceManager::Instance().GetResPath().Concat("Engine/ModuleTests/SRSL/Regression/push-constants-layout.srsl");
        m_allocator.ResetMemory();
        auto&& pPushConstantsShader = SR_SRSL_NS::SRSLShader::Load(&m_allocator, pushConstantsFile, SR_SRSL_NS::ShaderParams::GetDefault());
        if (!pPushConstantsShader) {
            SR_ERROR("SRSLTest::RunPropertyChecks() : failed to load {}", pushConstantsFile);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (pPushConstantsShader->GetPushConstants().size != 48) {
            SR_ERROR("SRSLTest::RunPropertyChecks() : push constants size is {}, expected 48", pPushConstantsShader->GetPushConstants().size);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool SRSLTest::WriteStages(const SR_UTILS_NS::Path& folder, const SR_SRSL_NS::ISRSLCodeGenerator::SRSLCodeGenRes& result, bool isWGSL) {
        for (auto&& [stage, code] : result.second) {
            SR_UTILS_NS::StringView fileName;

            if (isWGSL) {
                fileName = "module.wgsl";
            }
            else if (stage == SR_GRAPH_NS::ShaderStage::Vertex) {
                fileName = "shader.vert";
            }
            else if (stage == SR_GRAPH_NS::ShaderStage::Fragment) {
                fileName = "shader.frag";
            }
            else if (stage == SR_GRAPH_NS::ShaderStage::Compute) {
                fileName = "shader.comp";
            }
            else {
                SR_ERROR("SRSLTest::WriteStages() : unsupported shader stage {}", SR_UTILS_NS::EnumReflector::ToStringAtom(stage));
                return false;
            }

            if (!SR_UTILS_NS::FileSystem::WriteToFile(folder.Concat(fileName), code)) {
                SR_ERROR("SRSLTest::WriteStages() : failed to write {}", folder.Concat(fileName));
                return false;
            }

            if (isWGSL) {
                break;
            }
        }

        return true;
    }

    SR_UTILS_NS::TestExecutionResult SRSLTest::ExportEngineShaders() {
        SR_TRACY_ZONE;

        struct Variant {
            SR_UTILS_NS::StringView name;
            SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> defines;
        };

        /// Векторы движения - с выходами всех слоёв G-buffer, как в Offscreen: иначе слой 4 только эмулируется.
        /// Ветер и скелет задаёт материал, без них их ветки прошлого кадра не проверяются
        const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> motionVectorsDefines = {
            SR_GRAPH_NS::SHADER_MACRO_SR_MOTION_VECTORS,
            "USE_COLOR_INDEX_0", "USE_COLOR_INDEX_1", "USE_COLOR_INDEX_2", "USE_COLOR_INDEX_3", "USE_COLOR_INDEX_4",
            "HAS_WIND", "HAS_SKELETON"
        };

        const Variant variants[] = {
            { "Default", { } },
            { "Lit", { SR_GRAPH_NS::SHADER_MACRO_SR_DEFINE_USE_CASCADED_SHADOW_MAP } },
            { "ShadowPass", { SR_GRAPH_NS::SHADER_MACRO_SR_DEFINE_CASCADED_SHADOW_MAP_PASS } },
            { "ColorPass", { SR_GRAPH_NS::SHADER_MACRO_SR_DEFINE_COLOR_PASS } },
            { "MotionVectors", motionVectorsDefines },
        };

        struct ShaderVariant {
            SR_UTILS_NS::StringView shader;
            Variant variant;
        };

        /// Полноэкранные шейдеры, у которых ветки включают сэмплеры, отданные проходу интеграциями техники
        const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> sceneEffectsDefines = {
            "SR_SSAO", "SR_SSR", "SR_VOLUMETRIC_CLOUDS", "SR_VOLUMETRIC_FOG", "SR_TRANSPARENT_BUFFER"
        };

        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> postProcessEffectsDefines = sceneEffectsDefines;
        postProcessEffectsDefines.emplace_back("SR_BLOOM");
        postProcessEffectsDefines.emplace_back("SR_AUTO_EXPOSURE");
        postProcessEffectsDefines.emplace_back("SR_SRGB");

        const ShaderVariant shaderVariants[] = {
            { "Engine/Shaders/post-process.srsl", { "Effects", postProcessEffectsDefines } },
            { "Engine/Shaders/post-process.srsl", { "SceneColorBuffer", { "SR_SCENE_COLOR_BUFFER", "SR_BLOOM", "SR_AUTO_EXPOSURE", "SR_SRGB" } } },
            { "Engine/Shaders/SceneColor/scene-color.srsl", { "Effects", sceneEffectsDefines } },
            { "Engine/Shaders/TAA/taa.srsl", { "Reactive", { "SR_MOTION_VECTORS_BUFFER", "SR_TRANSPARENT_BUFFER" } } },
            { "Engine/Shaders/TAA/taa.srsl", { "CopyHistory", { "SR_TAA_COPY_HISTORY" } } },
        };

        const SR_UTILS_NS::StringView shaderFolders[] = { "Engine/Shaders", "Editor/Shaders", "Engine/ModuleTests/SRSL/Hooks" };

        /// Требуют функции-хуки от включающего шейдера, проверяются через обёртки из ModuleTests/SRSL/Hooks.
        const SR_UTILS_NS::StringView hookedShaders[] = { "Engine/Shaders/Water/water-surface.srsl" };
        const bool languages[] = { false, true };

        auto&& resPath = SR_UTILS_NS::ResourceManager::Instance().GetResPath();
        auto&& outputFolder = SR_UTILS_NS::ResourceManager::Instance().GetCachePath().Concat("Tests/SRSL/Shaders");
        if (outputFolder.IsExists()) {
            SR_UTILS_NS::VFS::Instance().Delete(outputFolder);
        }

        SR_UTILS_NS::Vector<SR_UTILS_NS::Path> files;
        for (auto&& shaderFolder : shaderFolders) {
            const SR_UTILS_NS::Path folder = resPath.Concat(shaderFolder);
            SR_UTILS_NS::VFS::Instance().Enumerate(folder.View(), [&](const SR_UTILS_NS::VFSEntry& entry) {
                if (entry.type != SR_UTILS_NS::FSItemType::File) {
                    return;
                }

                SR_UTILS_NS::Path file = SR_UTILS_NS::Path(entry.relativePath).RemoveSubPath(resPath);
                if (file.GetExtensionView() == "srsl") {
                    files.emplace_back(resPath.Concat(file));
                }
            }, true);
        }

        SR_UTILS_NS::MonotonicAllocator allocator { 4_MB };
        uint32_t exported = 0;
        uint32_t failed = 0;

        for (auto&& file : files) {
            if (!IsEntryShader(file)) {
                continue;
            }

            const auto relativePath = file.RemoveSubPath(resPath);
            SR_TRACY_ZONE_TEXT_VIEW(relativePath.View());

            bool isHooked = false;
            for (auto&& hookedShader : hookedShaders) {
                if (relativePath.View() == hookedShader) {
                    isHooked = true;
                    break;
                }
            }

            if (isHooked) {
                continue;
            }

            auto&& exportVariant = [&](const Variant& variant, bool isSpatialOnly) {
                for (const bool isWGSL : languages) {
                    SR_SRSL_NS::ShaderParams params = SR_SRSL_NS::ShaderParams::GetDefault();
                    for (auto&& define : variant.defines) {
                        params.AddDefine(define);
                    }
                    if (isWGSL) {
                        params.AddDefine(SR_GRAPH_NS::SHADER_MACRO_SR_WEBGPU);
                    }

                    allocator.ResetMemory();
                    auto&& pShader = SR_SRSL_NS::SRSLShader::Load(&allocator, file, params);
                    if (!pShader) {
                        SR_ERROR("SRSLTest::ExportEngineShaders() : failed to load {} ({})", relativePath, variant.name);
                        ++failed;
                        continue;
                    }

                    const bool isSpatial = pShader->GetType() == SR_SRSL_NS::ShaderType::Spatial || pShader->GetType() == SR_SRSL_NS::ShaderType::Skinned;
                    if (isSpatialOnly && !isSpatial) {
                        continue;
                    }

                    AddUsedVertexAttributes(pShader.Get());

                    auto&& result = isWGSL
                        ? SR_SRSL_NS::WGSLCodeGenerator::Instance().GenerateStages(&allocator, pShader.Get())
                        : SR_SRSL_NS::GLSLCodeGenerator::Instance().GenerateStages(&allocator, pShader.Get());

                    if (result.first.HasErrors() || result.second.empty()) {
                        SR_ERROR("SRSLTest::ExportEngineShaders() : {} generation failed for {} ({})", isWGSL ? "WGSL" : "GLSL", relativePath, variant.name);
                        ++failed;
                        continue;
                    }

                    if (!isWGSL && !CheckGLSLStageInterface(result, relativePath)) {
                        ++failed;
                    }

                    if (!WriteStages(outputFolder.Concat(relativePath).Concat(variant.name), result, isWGSL)) {
                        ++failed;
                        continue;
                    }

                    ++exported;
                }
            };

            for (auto&& variant : variants) {
                exportVariant(variant, !variant.defines.empty());
            }

            for (auto&& shaderVariant : shaderVariants) {
                if (relativePath.View() == shaderVariant.shader) {
                    exportVariant(shaderVariant.variant, false);
                }
            }
        }

        SR_LOG("SRSLTest::ExportEngineShaders() : exported {} shader variants to {}, failed {}", exported, outputFolder, failed);

        return failed == 0 ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
    }
}
