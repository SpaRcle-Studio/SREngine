//
// Created by Monika on 17.12.2026.
//

#include <Engine/Tests/ModTests.h>

#include <Utils/FileSystem/DirectoryVFSBackend.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/FileSystem/RedirectVFSBackend.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/Mods/ModResolver.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/Serialization/JsonValue.h>

#include <Codegen/ModTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult ModTest::Run() {
        SR_TRACY_ZONE;

        bool isSuccess = TestVersions();
        isSuccess = TestOrder() && isSuccess;
        isSuccess = TestMerge() && isSuccess;
        isSuccess = TestLayers() && isSuccess;
        return isSuccess ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
    }

    bool ModTest::Check(SR_UTILS_NS::StringView name, SR_UTILS_NS::StringView value, SR_UTILS_NS::StringView expected) {
        if (value == expected) {
            return true;
        }
        SR_ERROR("ModTest::Check() : {}: '{}', expected '{}'", name, value, expected);
        return false;
    }

    bool ModTest::TestVersions() const {
        struct Case {
            SR_UTILS_NS::StringView version;
            SR_UTILS_NS::StringView condition;
            bool isSatisfied = false;
        };
        static constexpr Case cases[] = {
            { "1.2.3", "", true }, { "1.2.3", "*", true }, { "1.2.3", "1.2.3", true }, { "1.2.3", "=1.2", false },
            { "1.2.0", ">=1.2 <2.0", true }, { "2.0", ">=1.2 <2.0", false }, { "1.10.0", ">1.9.5", true }, { "0.9", "<=0.9.0", true }
        };

        for (auto&& test : cases) {
            SR_UTILS_NS::ModVersion version;
            bool isValid = false;
            if (!SR_UTILS_NS::ModVersion::Parse(test.version, version) || version.Satisfies(test.condition, isValid) != test.isSatisfied || !isValid) {
                SR_ERROR("ModTest::TestVersions() : wrong result of '{}' for '{}'", test.condition, test.version);
                return false;
            }
        }

        SR_UTILS_NS::ModVersion version;
        bool isValid = true;
        SR_MAYBE_UNUSED_VAR version.Satisfies(">=one", isValid);
        if (isValid || SR_UTILS_NS::ModVersion::Parse("1..2", version) || SR_UTILS_NS::ModVersion::Parse("1.2.3.4", version) || SR_UTILS_NS::ModVersion::Parse("", version)) {
            SR_ERROR("ModTest::TestVersions() : a wrong version is accepted");
            return false;
        }
        return true;
    }

    SR_UTILS_NS::ModInfo ModTest::MakeMod(SR_UTILS_NS::StringView id, SR_UTILS_NS::StringView fields) {
        SR_UTILS_NS::JsonValue manifest;
        SR_UTILS_NS::ModInfo mod;
        SR_UTILS_NS::String error;
        const SR_UTILS_NS::String json = "{{ \"id\": \"{}\", \"version\": \"1.0\"{}{} }}"_format(id, fields.empty() ? "" : ", ", fields);
        if (!manifest.TryParse(json.ToStringView(), error) || !mod.Load(manifest.View())) {
            SR_ERROR("ModTest::MakeMod() : '{}': {}{}", json, error, mod.error);
        }
        return mod;
    }

    SR_UTILS_NS::String ModTest::Describe(const SR_UTILS_NS::Vector<SR_UTILS_NS::ModInfo>& mods) {
        SR_UTILS_NS::String result;
        for (auto&& mod : mods) {
            if (mod.state == SR_UTILS_NS::ModState::Active) {
                result += result.empty() ? "" : " ";
                result += mod.id;
            }
        }
        return result;
    }

    bool ModTest::TestOrder() const {
        SR_UTILS_NS::Vector<SR_UTILS_NS::ModInfo> mods;

        /// зависимость важнее приоритета, приоритет важнее id
        mods = {
            MakeMod("late", R"("priority": 5, "dependencies": { "base": ">=1.0" })"), MakeMod("a", R"("dependencies": { "base": "*" })"),
            MakeMod("base", R"("priority": 100)"), MakeMod("b", R"("priority": -1, "optionalDependencies": { "late": "*", "absent": "*" })")
        };
        SR_UTILS_NS::ModResolver::Resolve(mods);
        bool isSuccess = Check("order", Describe(mods).ToStringView(), "base a late b");

        /// отброшенный мод отбрасывает и тех, кто от него зависит
        mods = {
            MakeMod("base", ""), MakeMod("old", R"("dependencies": { "base": "<1.0" })"), MakeMod("child", R"("dependencies": { "old": "*" })"),
            MakeMod("enemy", R"("conflicts": [ "base" ])"), MakeMod("x", R"("dependencies": { "y": "*" })"), MakeMod("y", R"("dependencies": { "x": "*" })")
        };
        SR_UTILS_NS::ModResolver::Resolve(mods);
        isSuccess = Check("rejected", Describe(mods).ToStringView(), "base") && isSuccess;
        for (auto&& mod : mods) {
            if (mod.state == SR_UTILS_NS::ModState::Failed && mod.error.empty()) {
                SR_ERROR("ModTest::TestOrder() : no error of the rejected mod '{}'", mod.id);
                isSuccess = false;
            }
        }

        mods = { MakeMod("base", ""), MakeMod("child", R"("dependencies": { "base": "*" })") };
        mods[0].state = SR_UTILS_NS::ModState::Disabled;
        SR_UTILS_NS::ModResolver::Resolve(mods);
        return Check("disabled dependency", Describe(mods).ToStringView(), "") && isSuccess;
    }

    bool ModTest::TestMerge() const {
        SR_UTILS_NS::JsonValue target;
        SR_UTILS_NS::JsonValue patch;
        SR_UTILS_NS::String error;

        const bool isParsed = target.TryParse(R"({ "items": [ { "id": "a", "size": { "x": 1, "y": 2 }, "tags": [ 1, 2 ] }, { "id": 7, "n": 1 }, { "id": "c" } ],
            "list": [ 1, 2 ], "old": true })", error)
            && patch.TryParse(R"({ "items": [ { "id": "a", "size": { "y": 5 }, "tags": [ 3 ] }, { "id": 7, "remove": true }, { "id": "d", "n": 4 } ],
            "list": [ 9 ], "old": null, "new": "value" })", error);
        if (!isParsed || !target.Merge(patch)) {
            SR_ERROR("ModTest::TestMerge() : failed to merge: {}", error);
            return false;
        }

        return Check("merge", target.View().ToCompactJson().ToStringView(),
            R"({"items":[{"id":"a","size":{"x":1,"y":5},"tags":[3]},{"id":"c"},{"id":"d","n":4}],"list":[9],"new":"value"})");
    }

    bool ModTest::TestLayers() const {
        auto&& vfs = SR_UTILS_NS::VFS::Instance();
        const SR_UTILS_NS::Path root = CoreResLoader::GetCachePath().Concat("Tests/Mods");
        const SR_UTILS_NS::StringView virtualPath = "ModTestResources";

        auto&& write = [&root](SR_UTILS_NS::StringView path, SR_UTILS_NS::StringView text) {
            return SR_UTILS_NS::FileSystem::WriteToFile(root.Concat(path).ToStringView(), text);
        };
        if (vfs.IsFolderExists(root.ToStringView())) {
            vfs.Delete(root.ToStringView());
        }
        if (!write("Main/Common/shared.txt", "main") || !write("Main/Common/main.txt", "main") ||
            !write("Main/Mods/Raw/raw.txt", "raw") || !write("First/Common/shared.txt", "first") ||
            !write("First/Own/data.txt", "first") || !write("Second/Own/data.txt", "second"))
        {
            SR_ERROR("ModTest::TestLayers() : failed to write the files");
            return false;
        }

        SR_UTILS_NS::Path physicalRoot = root;
        auto&& pSource = vfs.FindBackend(root.ToStringView());
        if (!vfs.ResolvePath(physicalRoot, SR_UTILS_NS::FileMode::Write) || !pSource) {
            return false;
        }

        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::IVFSBackend> pMain = new SR_UTILS_NS::DirectoryVFSBackend(physicalRoot.Concat("Main").ToStringView());
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::IVFSBackend> pFirst = new SR_UTILS_NS::DirectoryVFSBackend(physicalRoot.Concat("First").ToStringView());
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::IVFSBackend> pSecond = new SR_UTILS_NS::RedirectVFSBackend(pSource, root.Concat("Second").ToStringView());
        vfs.Mount(virtualPath, pMain.Get(), 100);
        vfs.MountOverlay(virtualPath, pSecond.Get(), 150);
        vfs.MountOverlay(virtualPath, pFirst.Get(), 150);
        vfs.Hide("ModTestResources/Mods");

        auto&& read = [](SR_UTILS_NS::StringView path) {
            SR_UTILS_NS::String text;
            return SR_UTILS_NS::FileSystem::ReadFile(path, text) ? text : SR_UTILS_NS::String("<none>");
        };
        bool isSuccess = Check("shared", read("ModTestResources/Common/shared.txt").ToStringView(), "first");
        isSuccess = Check("main", read("ModTestResources/Common/main.txt").ToStringView(), "main") && isSuccess;
        isSuccess = Check("redirected", read("ModTestResources/Own/data.txt").ToStringView(), "second") && isSuccess;

        SR_UTILS_NS::Vector<SR_UTILS_NS::VFSLayerFile> layers;
        vfs.ReadLayers("ModTestResources/Own", layers);
        SR_UTILS_NS::String text;
        for (auto&& layer : layers) {
            text += "{}={};"_format(layer.path, layer.data);
        }
        isSuccess = Check("layers", text.ToStringView(), "ModTestResources/Own/data.txt=first;ModTestResources/Own/data.txt=second;") && isSuccess;

        uint32_t filesCount = 0;
        bool isHidden = true;
        vfs.Enumerate(virtualPath, [&filesCount, &isHidden](const SR_UTILS_NS::VFSEntry& entry) {
            filesCount += entry.type == SR_UTILS_NS::FSItemType::File ? 1 : 0;
            isHidden = isHidden && !entry.relativePath.contains("/Mods");
        }, true);
        if (filesCount != 3 || !isHidden || read("ModTestResources/Mods/Raw/raw.txt") != "raw") {
            SR_ERROR("ModTest::TestLayers() : wrong enumeration, {} files", filesCount);
            isSuccess = false;
        }

        /// правка - в своём слое, новый файл - рядом с соседями
        isSuccess = vfs.WriteFileAtomic("ModTestResources/Common/shared.txt", "edited") && isSuccess;
        isSuccess = vfs.WriteFileAtomic("ModTestResources/Own/new.txt", "new") && isSuccess;
        isSuccess = vfs.WriteFileAtomic("ModTestResources/Common/new.txt", "new") && isSuccess;
        isSuccess = Check("edited", read(root.Concat("First/Common/shared.txt").ToStringView()).ToStringView(), "edited") && isSuccess;
        isSuccess = Check("not edited", read(root.Concat("Main/Common/shared.txt").ToStringView()).ToStringView(), "main") && isSuccess;
        isSuccess = Check("new in the mod", read(root.Concat("First/Own/new.txt").ToStringView()).ToStringView(), "new") && isSuccess;
        isSuccess = Check("new in the main", read(root.Concat("Main/Common/new.txt").ToStringView()).ToStringView(), "new") && isSuccess;

        vfs.Unmount(pFirst.Get());
        vfs.Unmount(pSecond.Get());
        vfs.Unmount(pMain.Get());
        vfs.Delete(root.ToStringView());
        return isSuccess;
    }
}
