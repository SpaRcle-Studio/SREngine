//
// Created by Monika on 31.03.2025.
//

#include <Scripting/Cpp/CppCompiler.h>

#include <Utils/Types/Time.h>
#include <Utils/Platform/Platform.h>
#include <Utils/Platform/MessageBox.h>
#include <Utils/FileSystem/FileDialog.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/Serialization/SRASerialization.h>
#include <Utils/FileSystem/PathDataAccessor.h>
#include <Utils/Common/CLIManager.h>
#include <Utils/Common/StoreUtils.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/FileSystem/DirectoryVFSBackend.h>

#include <Enum/CppCompilerType.hpp>

#include <cstdlib>

#include <Codegen/CppCompiler.generated.hpp>

namespace SR_SCRIPTING_NS {
    CppCompiler::~CppCompiler() = default;

    void CppCompiler::SaveSettings() {
        auto&& settingsPath = SR_PLATFORM_NS::GetApplicationUserDataDirectory()
            .Concat("User")
            .Concat(SR_PLATFORM_NS::GetApplicationInfo().project)
        #ifdef SR_DEBUG
            .Concat("CppCompilerSettings.Debug.sra");
        #else
            .Concat("CppCompilerSettings.Release.sra");
        #endif

        SR_LOG("CppCompiler::SaveSettings() : save settings to file: {}", settingsPath);
        SR_UTILS_NS::SRASerializer serializer;
        serializer.SetUseTabs(true);
        m_settings.Save(serializer);
        if (!serializer.SaveToFile(settingsPath)) {
            SR_WARN("CppCompiler::SaveSettings() : failed to save settings file: {}", settingsPath);
        }
    }

    bool CppCompiler::FindWindowsSDK() {
        if (SR_PLATFORM_NS::GetType() != SR_UTILS_NS::PlatformType::Windows) {
            return true;
        }

    #ifdef SR_WINDOWS_SDK_DIR
        m_windowsSDKPath = SR_WINDOWS_SDK_DIR;
        m_windowsSDKVersion = SR_WINDOWS_SDK_VERSION;
    #endif

        SR_LOG("CppCompiler::Init() : builtin windows sdk version: {}", m_windowsSDKPath);
        SR_LOG("CppCompiler::Init() : builtin windows sdk dir: {}", m_windowsSDKVersion);

        if (!SR_UTILS_NS::VFS::Instance().HaveMount(m_windowsSDKPath)) {
            SR_UTILS_NS::VFS::Instance().Mount(m_windowsSDKPath, new SR_UTILS_NS::ReadOnlyDirectoryVFSBackend(m_windowsSDKPath), 0, true);
        }

        if (!m_windowsSDKPath.IsDir()) {
            SR_ERROR("CppCompiler::Init() : builtin windows sdk dir is not a directory: {}", m_windowsSDKPath);
            return false;
        }

        SR_UTILS_NS::Vector<SR_UTILS_NS::Path> folders;
        m_windowsSDKPath.Concat("Lib").GetFolders(folders);
        if (folders.empty()) {
            SR_ERROR("CppCompiler::Init() : builtin windows sdk dir is empty: {}", m_windowsSDKPath);
            return false;
        }

        m_windowsSDKLibPath = m_windowsSDKPath.Concat("Lib").Concat(m_windowsSDKVersion);

        /// проверяем есть ли в папке um/x64 файл synchronization.lib
        bool isChanged = false;
        while (!SR_PLATFORM_NS::IsFileExists(m_windowsSDKLibPath.Concat("um/x64/synchronization.lib"))) {
            if (folders.empty()) {
                SR_ERROR("CppCompiler::Init() : you have no valid windows sdk installed! It's not contains synchronization.lib file!");
                return false;
            }
            m_windowsSDKLibPath = folders.back();
            folders.pop_back();
            isChanged = true;
        }

        if (isChanged) {
            m_windowsSDKVersion = m_windowsSDKLibPath.GetBaseNameView();
            SR_LOG("CppCompiler::Init() : windows sdk version changed to: {}", m_windowsSDKVersion);
        }

        return true;
    }

    bool CppCompiler::Init() {
        m_cachePath = SR_UTILS_NS::ResourceManager::Instance().GetCachePath();
        m_resourcesPath = SR_UTILS_NS::ResourceManager::Instance().GetResPath();

        SR_UTILS_NS::VFS::Instance().ResolvePath(m_cachePath, SR_UTILS_NS::FileMode::Write);
        SR_UTILS_NS::VFS::Instance().ResolvePath(m_resourcesPath, SR_UTILS_NS::FileMode::Read);

        if (!FindWindowsSDK()) {
            SR_ERROR("CppCompiler::Init() : failed to find windows sdk!");
            return false;
        }

        auto&& settingsPath = SR_PLATFORM_NS::GetApplicationUserDataDirectory()
            .Concat("User")
            .Concat(SR_PLATFORM_NS::GetApplicationInfo().project)
        #ifdef SR_DEBUG
            .Concat("CppCompilerSettings.Debug.sra");
        #else
            .Concat("CppCompilerSettings.Release.sra");
        #endif

        if (SR_UTILS_NS::VFS::Instance().IsFileExists(settingsPath)) {
            SR_LOG("CppCompiler::Init() : loading settings from file: {}", settingsPath);
            SR_UTILS_NS::SRADeserializer deserializer;
            if (!deserializer.LoadFromFile(settingsPath)) {
                SR_WARN("CppCompiler::Init() : failed to load settings file: {}", settingsPath);
            }
            m_settings.Load(deserializer);
        }
        else {
            SR_LOG("CppCompiler::Init() : settings file not found at path: {}. Using default settings.", settingsPath);
        }

        if (!IsCompilerAvailable()) {
            if (SR_PLATFORM_NS::GetType() == SR_UTILS_NS::PlatformType::Windows) {
                if (!FindWindowsCompiler()) {
                    if (SR_UTILS_NS::StoreUtils::User::GetBool("CompilerUserCanceled", false)) {
                        return false;
                    }
                    SR_ERROR("CppCompiler::Init() : failed to find windows compiler!");
                    return false;
                }
            }
            else if (SR_PLATFORM_NS::GetType() == SR_UTILS_NS::PlatformType::Linux) {
                m_settings.compilerType = CppCompilerType::GCC;
                m_settings.compilerPath = "/usr/bin/g++";

                if (!IsCompilerAvailable()) {
                    SR_ERROR("CppCompiler::Init() : g++ compiler not found by path {}! Please install g++ by command: sudo apt install g++", m_settings.compilerPath);
                    return false;
                }
            }
        }

        if (!FindEngineLibs()) {
            SR_ERROR("CppCompiler::Init() : failed to find engine libs!");
            return false;
        }

        if (!ValidateCompilerAndOS()) {
            SR_ERROR("CppCompiler::Init() : compiler or OS are not compatible!");
            SaveSettings();
            return false;
        }

        SaveSettings();

        SR_LOG("CppCompiler::Init() : compiler path: " + m_settings.compilerPath.ToString());
        SR_LOG("CppCompiler::Init() : compiler version: \n" + GetCompilerVersion());

        m_isInitialized = true;

        return true;
    }

    bool CppCompiler::IsCompilerAvailable() const {
        return SR_PLATFORM_NS::IsFileExists(m_settings.compilerPath);
    }

    bool CppCompiler::InstallMinGW() {
        SR_UTILS_NS::String url = "https://github.com/brechtsanders/winlibs_mingw/releases/download/14.2.0posix-19.1.7-12.0.0-msvcrt-r3/winlibs-x86_64-posix-seh-gcc-14.2.0-mingw-w64msvcrt-12.0.0-r3.zip";

        auto&& cache = SR_UTILS_NS::ResourceManager::Instance().GetCachePath();
        auto&& zipFile = cache.Concat("mingw.zip");
        auto&& installDir = cache.Concat("mingw");

        if (!SR_PLATFORM_NS::IsFileExists(zipFile)) {
            if (!SR_PLATFORM_NS::DownloadFile(url, zipFile)) {
                SR_ERROR("CppCompiler::InstallMinGW() : failed to download file from url: " + url);
                return false;
            }
        }

        SR_PLATFORM_NS::Unzip(zipFile, installDir, true);

        if (!IsCompilerAvailable()) {
            SR_ERROR("CppCompiler::InstallMinGW() : failed to unzip file: " + zipFile.ToString());
            return false;
        }

        if (zipFile.IsFile()) {
            SR_UTILS_NS::VFS::Instance().Delete(zipFile);
        }
        else {
            SRHalt("Zip file is not a file!");
        }

        return true;
    }

    SR_UTILS_NS::String CppCompiler::GetCompilerVersion() const {
        SR_UTILS_NS::String version;

        if (m_settings.compilerType == CppCompilerType::MSVC) {
            SR_UTILS_NS::String command = m_settings.compilerPath.ToString();
            version = SR_PLATFORM_NS::ExecuteCommand(command);
        }
        else {
            SR_UTILS_NS::String command = m_settings.compilerPath.ToString() + " --version";
            version = SR_PLATFORM_NS::ExecuteCommand(command);
        }

        if (version.empty()) {
            SR_ERROR("CppCompiler::GetCompilerVersion() : failed to get compiler version!");
            return "";
        }

        return version;
    }

    bool CppCompiler::Compile(const CppCompilerContext& context) {
        if (!m_isInitialized) {
            SRHalt("CppCompiler::Compile() : compiler is not initialized!");
            return false;
        }

        SR_UTILS_NS::String outModulePath = context.outFolder.Concat(context.moduleName).ToString();
        SR_UTILS_NS::String outPdbPath = context.outFolder.Concat(context.moduleName).ToString() + ".pdb";

        SR_UTILS_NS::String customArgs;

        if (m_settings.compilerType == CppCompilerType::MSVC) {
            customArgs += "-nologo /std:c++20 /EHsc ";
            customArgs += "/utf-8 ";
            customArgs += "/DFMT_HEADER_ONLY ";

        #ifdef SR_THREADS_ALLOWED
            customArgs += "/DSR_THREADS_ALLOWED ";
        #endif
        #ifdef SR_TRACY_ENABLE
            customArgs += "/DSR_TRACY_ENABLE ";
            customArgs += "/DTRACY_ON_DEMAND ";
            customArgs += "/DTRACY_ENABLE ";
        #endif
        #ifdef SR_COMMON_STATIC_LIBRARY
            customArgs += "/DSR_COMMON_STATIC_LIBRARY ";
        #endif
        #ifdef SR_ENGINE_STATIC_LIBRARY
            customArgs += "/DSR_ENGINE_STATIC_LIBRARY ";
        #endif
        #ifdef SR_SCRIPTING_STATIC_LIBRARY
            customArgs += "/DSR_SCRIPTING_STATIC_LIBRARY ";
        #endif
        #ifdef SR_PHYSICS_STATIC_LIBRARY
            customArgs += "/DSR_PHYSICS_STATIC_LIBRARY ";
        #endif
        #ifdef SR_GRAPHICS_STATIC_LIBRARY
            customArgs += "/DSR_GRAPHICS_STATIC_LIBRARY ";
        #endif
        #ifdef SR_IMMEDIATE_GUI_STATIC_LIBRARY
            customArgs += "/DSR_IMMEDIATE_GUI_STATIC_LIBRARY ";
        #endif
        #ifdef SR_ENGINE_USE_MODULAR_BUILD
            customArgs += "/DSR_ENGINE_USE_MODULAR_BUILD ";
        #endif
        #ifdef TRACY_DELAYED_INIT
            customArgs += "/DTRACY_DELAYED_INIT ";
        #endif
        #ifdef TRACY_MANUAL_LIFETIME
            customArgs += "/DTRACY_MANUAL_LIFETIME ";
        #endif
        }
        else {
        #ifdef SR_THREADS_ALLOWED
            customArgs += "-DSR_THREADS_ALLOWED ";
        #endif
        #ifdef SR_TRACY_ENABLE
            customArgs += "-DSR_TRACY_ENABLE ";
            customArgs += "-DTRACY_ON_DEMAND ";
            customArgs += "-DTRACY_ENABLE ";
        #endif
        #ifdef SR_COMMON_STATIC_LIBRARY
            customArgs += "-DSR_COMMON_STATIC_LIBRARY ";
        #endif
        #ifdef SR_ENGINE_STATIC_LIBRARY
            customArgs += "-DSR_ENGINE_STATIC_LIBRARY ";
        #endif
        #ifdef SR_SCRIPTING_STATIC_LIBRARY
            customArgs += "-DSR_SCRIPTING_STATIC_LIBRARY ";
        #endif
        #ifdef SR_PHYSICS_STATIC_LIBRARY
            customArgs += "-DSR_PHYSICS_STATIC_LIBRARY ";
        #endif
        #ifdef SR_GRAPHICS_STATIC_LIBRARY
            customArgs += "-DSR_GRAPHICS_STATIC_LIBRARY ";
        #endif
        #ifdef SR_IMMEDIATE_GUI_STATIC_LIBRARY
            customArgs += "-DSR_IMMEDIATE_GUI_STATIC_LIBRARY ";
        #endif
        #ifdef SR_ENGINE_USE_MODULAR_BUILD
            customArgs += "-DSR_ENGINE_USE_MODULAR_BUILD ";
        #endif
        #ifdef TRACY_DELAYED_INIT
            customArgs += "-DTRACY_DELAYED_INIT ";
        #endif
        #ifdef TRACY_MANUAL_LIFETIME
            customArgs += "-DTRACY_MANUAL_LIFETIME ";
        #endif

            customArgs += "-DFMT_HEADER_ONLY ";
            customArgs += "-std=c++20 ";
            customArgs += "-Wno-deprecated -Wno-unused-variable -Wno-parentheses -Wno-deprecated-declarations -Wno-reorder -Wno-unused-function -Wno-attributes -Wno-delete-incomplete -Wno-sign-compare -Wno-unused-function -Wno-overloaded-virtual -Wno-comment ";

            /// -Wno-template-body существует только в clang, gcc о нем предупреждает
            if (m_settings.compilerType == CppCompilerType::Clang) {
                customArgs += "-Wno-template-body ";
            }
        }

        const SR_UTILS_NS::PlatformType platform = SR_PLATFORM_NS::GetType();

        switch (platform) {
            case SR_UTILS_NS::PlatformType::Windows:
                outModulePath += context.isShared ? ".dll" : ".lib";

                if (m_settings.compilerType == CppCompilerType::MSVC) {
                    customArgs += "/DWIN32 ";
                    if (context.isShared) {
                        customArgs += context.isDebug ? "/LDd " : "/LD ";
                    }
                #ifdef SR_ENGINE_USE_MODULAR_BUILD
                    customArgs += context.isDebug ? "/MTd " : "/MT ";
                #else
                    customArgs += context.isDebug ? "/MDd " : "/MD ";
                #endif
                }
                else {
                    customArgs += "-DWIN32 ";
                    customArgs += "-shared ";
                }
                break;
            case SR_UTILS_NS::PlatformType::Linux:
            case SR_UTILS_NS::PlatformType::Android:
                outModulePath += context.isShared ? ".so" : ".a";
                customArgs += context.isShared ? "-shared -fPIC " : "";
                break;
            default:
                SRHalt("CppCompiler::Compile() : unknown platform!");
                return false;
        }

        if (context.isDebug) {
            if (m_settings.compilerType == CppCompilerType::MSVC) {
                customArgs += "/Zi /Od ";
            }
            else {
                customArgs += "-g -O0 -Wall ";

                if (platform == SR_UTILS_NS::PlatformType::Windows) {
                    customArgs += "-gdwarf-4 ";
                }
            }
        }
        else {
            if (m_settings.compilerType == CppCompilerType::MSVC) {
                customArgs += "/O2 ";
            }
            else {
                customArgs += "-O3 ";
            }
        }

        if (!SR_UTILS_NS::Path(outModulePath).CreateDirectories()) {
            SR_ERROR("CppCompiler::Compile() : failed to create output folder: {}", outModulePath);
            return false;
        }

        SR_UTILS_NS::String sourceFiles;
        if (m_settings.compilerType == CppCompilerType::GCC) {
            sourceFiles = m_cachePath.Concat("Scripts/Codegen/{}.cxx"_format(context.moduleName)).ToString() + " ";
        }
        else {
            sourceFiles = "\"" + m_cachePath.Concat("Scripts/Codegen/{}.cxx"_format(context.moduleName)).ToString() + "\" ";
        }

        /// MSVC gets a single command line and the OS strips quotes. Linux/Android use fork+exec with
        /// naive tokenization (whitespace only), so `-I"/path"` must not be used: g++ would see literal quotes in the path.
        SR_UTILS_NS::String includePaths;
        for (auto&& includePath : context.includePaths) {
            if (m_settings.compilerType == CppCompilerType::GCC) {
                includePaths += "-I" + includePath.ToStringRef() + " ";
            }
            else {
                includePaths += "-I\"{}\" "_format(includePath);
            }
        }

        SR_UTILS_NS::String outArgs;

        if (m_settings.compilerType == CppCompilerType::MSVC) {
            outArgs += "/Fe\"" + outModulePath + "\" ";
            outArgs += "/Fo\"" + context.outFolder.Concat(context.moduleName).ToString() + "\" ";

            SR_UTILS_NS::String compilerPdbPath = context.outFolder.Concat(context.moduleName).ToString() + "_compiler.pdb";
            outArgs += "/Fd\"" + compilerPdbPath + "\" ";

            SR_UTILS_NS::String msvcInclude = m_settings.compilerPath.GetPrevious().GetPrevious().GetPrevious().GetPrevious().Concat("include").ToString();
            includePaths += "/I\"" + msvcInclude + "\" ";

            SR_UTILS_NS::String windowsKitsUmLibs;
            SR_UTILS_NS::String windowsKitsUcrtLibs;

            if (!m_windowsSDKVersion.empty()) {
                includePaths += "/I\"" + m_windowsSDKPath.Concat("Include").Concat(m_windowsSDKVersion).Concat("ucrt").ToString() + "\" ";
                includePaths += "/I\"" + m_windowsSDKPath.Concat("Include").Concat(m_windowsSDKVersion).Concat("shared").ToString() + "\" ";

                windowsKitsUmLibs = m_windowsSDKLibPath.Concat("um/x64").ToString();
                windowsKitsUcrtLibs = m_windowsSDKLibPath.Concat("ucrt/x64").ToString();
            }

            SR_UTILS_NS::String msvcLibs = m_settings.compilerPath.GetPrevious().GetPrevious().GetPrevious().GetPrevious().Concat("lib/x64").ToString();

            sourceFiles += " \"{}/OLDNAMES.lib\" "_format(msvcLibs);
            sourceFiles += " \"{}/kernel32.lib\" "_format(windowsKitsUmLibs);
            sourceFiles += " \"{}/uuid.lib\" "_format(windowsKitsUmLibs);

            if (context.isDebug) {
            #ifdef SR_ENGINE_USE_MODULAR_BUILD
                sourceFiles += " \"{}/libcpmtd.lib\" "_format(msvcLibs);

                sourceFiles += " \"{}/libucrtd.lib\" "_format(windowsKitsUcrtLibs);
            #else
                sourceFiles += " \"{}/VCOMPD.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/msvcprtd.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/MSVCRTD.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/vcruntimed.lib\" "_format(msvcLibs);
            #endif

                sourceFiles += " \"{}/libconcrtd.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/LIBCMTD.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/libvcruntimed.lib\" "_format(msvcLibs);

            }
            else {
            #ifdef SR_ENGINE_USE_MODULAR_BUILD
                sourceFiles += " \"{}/libcpmt.lib\" "_format(msvcLibs);

                sourceFiles += " \"{}/libucrt.lib\" "_format(windowsKitsUcrtLibs);
            #else
                sourceFiles += " \"{}/VCOMP.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/msvcprt.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/MSVCRT.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/vcruntime.lib\" "_format(msvcLibs);
            #endif

                sourceFiles += " \"{}/libconcrt.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/LIBCMT.lib\" "_format(msvcLibs);
                sourceFiles += " \"{}/libvcruntime.lib\" "_format(msvcLibs);
            }
        }
        else {
            outArgs += "-o " + outModulePath + " ";
        }

        for (auto&& lib : m_engineLibs) {
            if (m_settings.compilerType == CppCompilerType::GCC) {
                outArgs += " " + lib.ToString() + " ";
            }
            else {
                outArgs += " \"{}\" "_format(lib.ToString());
            }
        }

        SR_UTILS_NS::String command = "{} {} {} {} {}"_format(
            m_settings.compilerPath, customArgs, outArgs, sourceFiles, includePaths
        );

        if (m_settings.compilerType == CppCompilerType::MSVC) {
            command += " /link ";
            if (context.isDebug) {
                command += " /DEBUG /PDB:\"" + outPdbPath + "\"";
            }
            command += " /LIBPATH:\"" + SR_UTILS_NS::StringUtils::ReplaceAll(m_windowsSDKLibPath.Concat("ucrt/x64").ToString(), SR_UTILS_NS::StringView("/"), SR_UTILS_NS::StringView("\\")) + "\" ";
            command += " /LIBPATH:\"" + SR_UTILS_NS::StringUtils::ReplaceAll(m_windowsSDKLibPath.Concat("um/x64").ToString(), SR_UTILS_NS::StringView("/"), SR_UTILS_NS::StringView("\\")) + "\" ";
        }

        SR_LOG("CppCompiler::Compile() : command: " + command);

        const SR_UTILS_NS::TimePointType startTime = SR_HTYPES_NS::Time::Instance().Now();

        const SR_UTILS_NS::String result = SR_PLATFORM_NS::ExecuteCommand(command);
        const bool hasErrors =
                result.find("compilation terminated") != SR_UTILS_NS::String::npos ||
                result.find("fatal error") != SR_UTILS_NS::String::npos ||
                result.find("error") != SR_UTILS_NS::String::npos;

        const SR_UTILS_NS::TimePointType endTime = SR_HTYPES_NS::Time::Instance().Now();
        const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
        SR_LOG("CppCompiler::Compile() : compilation time: {} ms", duration);

        if (hasErrors) {
            SR_ERROR("CppCompiler::Compile() : \"{}\" module compilation failed!\n{}", context.moduleName, result);
        }
        else if (!result.empty()) {
            SR_LOG("CppCompiler::Compile() : \"{}\" module compilation succeeded!\n{}", context.moduleName, result);
        }
        else {
            SR_LOG("CppCompiler::Compile() : \"{}\" module compilation succeeded!", context.moduleName);
        }

        if (m_settings.compilerType == CppCompilerType::MSVC) {
            if (SR_PLATFORM_NS::IsFileExists(outPdbPath)) {
                if (!SR_UTILS_NS::VFS::Instance().Copy(outPdbPath, outPdbPath + ".protected")) {
                    SR_ERROR("CppCompiler::Compile() : failed to copy PDB file!");
                }
                SR_UTILS_NS::VFS::Instance().Delete(outPdbPath);
            }
        }

        return !hasErrors;
    }

    SR_UTILS_NS::Path CppCompiler::GetBuiltInMSVCCompilerPath() const {
    #ifdef SR_MSVC_COMPILER_PATH
        return SR_MSVC_COMPILER_PATH;
    #else
        SRHalt("MSVC compiler path is not defined!");
        return SR_UTILS_NS::Path();
    #endif
    }

    bool CppCompiler::FindEngineLibs() {
        if (m_settings.compilerType != CppCompilerType::MSVC) {
            /// При сборке .so не создается и не нужен .a
            /// Когда собираем .dll, то .lib нужен
            return true;
        }

        const static SR_UTILS_NS::Vector<SR_UTILS_NS::StringView> libs = {
            "Engine",
            "Utils",
            "Graphics",
            "Scripting",
            "ImmediateGUI",
            "Audio",
            "Physics",
            "Navigation",
        };

        auto&& libDir = SR_PLATFORM_NS::GetApplicationDirectory().GetPrevious().Concat("Lib");

        for (auto&& libName : libs) {
        #ifdef SR_WIN32
            auto&& pathDebug = libDir.Concat("{}d.lib"_format(libName));
            auto&& pathRelease = libDir.Concat("{}.lib"_format(libName));
        #else
            auto&& pathDebug = libDir.Concat("lib{}d.a"_format(libName));
            auto&& pathRelease = libDir.Concat("lib{}.a"_format(libName));
        #endif

            if (SR_PLATFORM_NS::IsFileExists(pathRelease)) {
                m_engineLibs.emplace_back(pathRelease);
                continue;
            }

            if (SR_PLATFORM_NS::IsFileExists(pathDebug)) {
                m_engineLibs.emplace_back(pathDebug);
                continue;
            }

            SR_ERROR("CppCompiler::FindEngineLibs() : failed to find engine lib: {} or {}!", pathDebug, pathRelease);
            return false;
        }

        return true;
    }

    bool CppCompiler::FindWindowsCompiler() {
        if (!SR_PLATFORM_NS::IsCompiledUnderMSVC()) {
            SR_ERROR("CppCompiler::FindWindowsCompiler() : windows application not compiled under MSVC!");
            return false;
        }

        m_settings.compilerType = CppCompilerType::MSVC;
        m_settings.useBuiltInCompiler = false;

        const auto builtInCompilerPath = GetBuiltInMSVCCompilerPath();

        if (SR_UTILS_NS::CLIManager::Instance().IsHeadlessMode()) {
            if (SR_PLATFORM_NS::IsFileExists(builtInCompilerPath)) {
                SR_LOG("CppCompiler::FindWindowsCompiler() : headless mode detected, using built-in MSVC compiler!");
                m_settings.useBuiltInCompiler = true;
                m_settings.compilerPath = builtInCompilerPath;
                return true;
            }
            SR_LOG("CppCompiler::FindWindowsCompiler() : build-time MSVC compiler not found at {}", builtInCompilerPath);
            if (const auto pToolsDirectory = std::getenv("VCToolsInstallDir")) {
                const auto compilerPath = SR_UTILS_NS::Path(pToolsDirectory).Concat("bin/Hostx64/x64/cl.exe");
                if (SR_PLATFORM_NS::IsFileExists(compilerPath)) {
                    m_settings.compilerPath = compilerPath;
                    SR_LOG("CppCompiler::FindWindowsCompiler() : using MSVC compiler from current environment: {}", compilerPath);
                    return true;
                }
                SR_LOG("CppCompiler::FindWindowsCompiler() : environment MSVC compiler not found at {}", compilerPath);
            }
            SR_LOG("CppCompiler::FindWindowsCompiler() : headless mode detected, but no MSVC compiler found. Initialize the x64 MSVC developer environment.");
            return false;
        }

        if (SR_UTILS_NS::StoreUtils::User::GetBool("CompilerUserCanceled", false)) {
            SR_INFO("CppCompiler::FindWindowsCompiler() : cancel compiler asking by previous user answer.");
            return false;
        }

        if (SR_PLATFORM_NS::IsFileExists(builtInCompilerPath)) {
            const auto&& result = SR_PLATFORM_NS::ShowMessageBox(
                "Choose compiler",
                "MSVC built-in compiler is available. Do you want to use it? Use only if you are developer.",
                SR_PLATFORM_NS::MessageBoxType::YesNo,
                SR_PLATFORM_NS::MessageBoxIconType::Question,
                SR_PLATFORM_NS::MessageBoxDefaultButtonType::YesOk
            );
            if (result == SR_PLATFORM_NS::MessageBoxResultType::YesOk) {
                m_settings.useBuiltInCompiler = true;
                m_settings.compilerPath = builtInCompilerPath;
                return true;
            }
        }

        const auto&& result = SR_PLATFORM_NS::ShowMessageBox(
            "MSVC compiler not set",
            "Do you want to select existing compiler? (Yes). Or you want to install it? (No)",
            SR_PLATFORM_NS::MessageBoxType::YesNoCancel,
            SR_PLATFORM_NS::MessageBoxIconType::Question,
            SR_PLATFORM_NS::MessageBoxDefaultButtonType::YesOk
        );

        if (result == SR_PLATFORM_NS::MessageBoxResultType::Cancel) {
            SR_UTILS_NS::StoreUtils::User::SetBool("CompilerUserCanceled", true);
            SR_UTILS_NS::StoreUtils::Storage::Instance().Save();
            SR_INFO("CppCompiler::FindWindowsCompiler() : user canceled compiler selection!");
            return false;
        }

        if (result == SR_PLATFORM_NS::MessageBoxResultType::No) {
            SR_PLATFORM_NS::ShowMessageBox(
                "Compiler installation",
                "After press OK button, compiler installer will be launched, and current application will be closed. Please, restart application after installation.",
                SR_PLATFORM_NS::MessageBoxType::Ok,
                SR_PLATFORM_NS::MessageBoxIconType::Info,
                SR_PLATFORM_NS::MessageBoxDefaultButtonType::YesOk
            );
            auto&& pathToVSBuildToolsInstaller = m_resourcesPath.Concat("Engine/Utilities/vs_BuildTools.exe");
            SR_SYSTEM_LOG("CppCompiler::FindWindowsCompiler() : path to VS Build Tools installer: {}", pathToVSBuildToolsInstaller);
            SR_SYSTEM_LOG("CppCompiler::FindWindowsCompiler() : engine will be terminated after installer launched!");
            SR_PLATFORM_NS::ExecuteCommand(pathToVSBuildToolsInstaller.ToStringRef());
            SR_PLATFORM_NS::Terminate(false);
        }

        if (result == SR_PLATFORM_NS::MessageBoxResultType::YesOk) {
            SR_LOG("CppCompiler::FindWindowsCompiler() : requesting compiler path from user...");
            m_settings.compilerPath = SR_UTILS_NS::FileDialog::Instance().OpenDialog(m_resourcesPath, { { "cl.exe msvc compiler", "exe" } });
            if (!IsCompilerAvailable()) {
                SR_ERROR("CppCompiler::FindWindowsCompiler() : invalid compiler path!");
                SR_PLATFORM_NS::ShowMessageBox(
                    "Invalid compiler",
                    "Please select valid MSVC (cl.exe) compiler!",
                    SR_PLATFORM_NS::MessageBoxType::Ok,
                    SR_PLATFORM_NS::MessageBoxIconType::Error,
                    SR_PLATFORM_NS::MessageBoxDefaultButtonType::YesOk
                );
                return false;
            }
        }

        return true;
    }

    bool CppCompiler::ValidateCompilerAndOS() {
        if (m_settings.compilerType == CppCompilerType::MSVC) {
            if (SR_PLATFORM_NS::GetType() != SR_UTILS_NS::PlatformType::Windows) {
                SR_ERROR("CppCompiler::ValidateCompilerAndOS() : MSVC compiler is not available on this platform!");
                return false;
            }

            if (!SR_PLATFORM_NS::IsCompiledUnderMSVC()) {
                SR_ERROR("CppCompiler::ValidateCompilerAndOS() : application is not compiled under MSVC, but MSVC compiler is selected!");
                return false;
            }

            if (m_settings.compilerPath.GetBaseNameAndExt() != "cl.exe") {
                SR_ERROR("CppCompiler::ValidateCompilerAndOS() : invalid MSVC compiler path! Path: {}", m_settings.compilerPath);
                return false;
            }

            const SR_UTILS_NS::String buildInCompilerVersion = GetBuiltInMSVCCompilerPath().GetPrevious().GetPrevious().GetPrevious().GetPrevious().GetBaseNameAndExt();
            const SR_UTILS_NS::String currentCompilerVersion = m_settings.compilerPath.GetPrevious().GetPrevious().GetPrevious().GetPrevious().GetBaseNameAndExt();

            if (buildInCompilerVersion != currentCompilerVersion) {
                const SR_UTILS_NS::String mismatchCompilerLogMessage =
                    "CppCompiler::ValidateCompilerAndOS() : built-in compiler version is not equal to current compiler version! "
                    "Undefined behaviour possible!\n\tBuilt-in: {}\n\tCurrent: {}"_format(buildInCompilerVersion, currentCompilerVersion);

                if (!m_settings.ignoreCompilerVersion) {
                    SR_WARN(mismatchCompilerLogMessage);

                    if (SR_UTILS_NS::CLIManager::Instance().IsHeadlessMode()) {
                        SR_LOG("CppCompiler::ValidateCompilerAndOS() : cancel compiler by headless mode.");
                        return false;
                    }

                    const SR_UTILS_NS::String message = "Do you want to continue? Continuing may cause undefined behaviour. Use on your own risk. Built-in version: {}, current version: {}"_format(
                        buildInCompilerVersion, currentCompilerVersion
                    );

                    const auto&& result = SR_PLATFORM_NS::ShowMessageBox(
                        "MSVC compiler version mismatch",
                        message,
                        SR_PLATFORM_NS::MessageBoxType::YesNo,
                        SR_PLATFORM_NS::MessageBoxIconType::Warning,
                        SR_PLATFORM_NS::MessageBoxDefaultButtonType::No
                    );

                    if (result == SR_PLATFORM_NS::MessageBoxResultType::No) {
                        return false;
                    }
                    m_settings.ignoreCompilerVersion = true;
                }
                else {
                    SR_INFO(mismatchCompilerLogMessage);
                }

                SR_INFO("CppCompiler::ValidateCompilerAndOS() : user accepted to continue with different compiler version!");
            }
        }
        else if (m_settings.compilerType == CppCompilerType::GCC) {
            if (SR_PLATFORM_NS::GetType() != SR_UTILS_NS::PlatformType::Linux) {
                SR_ERROR("CppCompiler::ValidateCompilerAndOS() : GCC compiler is not available on this platform!");
                return false;
            }
        }
        else {
            SR_ERROR("CppCompiler::ValidateCompilerAndOS() : unsupported compiler type! Type: {}", m_settings.compilerType);
            return false;
        }

        return true;
    }
}
