//
// Created by Monika on 21.12.2026.
//

#include <Engine/Export/ReferenceExporter.h>
#include <Engine/Application.h>

#include <Scripting/AngelScript/AngelScriptPredefined.h>

#include <Utils/TypeTraits/Factory.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Method.h>
#include <Utils/Serialization/JsonValue.h>
#include <Utils/Common/EnumReflector.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/FileSystem/DirectoryVFSBackend.h>
#include <Utils/Tests/TestManager.h>
#include <Utils/Platform/Platform.h>
#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Serialization/JsonSerialization.h>

namespace SR_CORE_NS::ReferenceExporter {
    /// Версия формата файла: генератор страниц документации проверяет её
    static constexpr int64_t REFERENCE_FORMAT_VERSION = 1;

    static SR_UTILS_NS::JsonValue MakeString(SR_UTILS_NS::StringView value) {
        SR_UTILS_NS::JsonValue json;
        json.SetString(value);
        return json;
    }

    static SR_UTILS_NS::JsonValue MakeBool(bool value) {
        SR_UTILS_NS::JsonValue json;
        json.SetBool(value);
        return json;
    }

    static SR_UTILS_NS::JsonValue MakeInt(int64_t value) {
        SR_UTILS_NS::JsonValue json;
        json.SetInt(value);
        return json;
    }

    static SR_UTILS_NS::JsonValue MakeArray() {
        SR_UTILS_NS::JsonValue json;
        json.MakeArray();
        return json;
    }

    static SR_UTILS_NS::JsonValue MakeObject() {
        SR_UTILS_NS::JsonValue json;
        json.MakeObject();
        return json;
    }

    static SR_UTILS_NS::JsonValue MakeTypeName(const SR_UTILS_NS::Reflection::TypeInfo* pTypeInfo) {
        return MakeString(pTypeInfo ? pTypeInfo->name.ToStringView() : SR_UTILS_NS::StringView("void"));
    }

    /// Сериализация поддерживает не все виды типов (например, Optional): значение по умолчанию выгружается только
    /// у простых, которые к тому же читаются в таблице свойств
    static bool IsSimpleValueType(const SR_UTILS_NS::Reflection::TypeInfo& type) {
        return type.kind == SR_UTILS_NS::Reflection::TypeKind::Bool
            || type.kind == SR_UTILS_NS::Reflection::TypeKind::Enum
            || type.IsArithmetic()
            || type.IsString()
            || type.IsMath();
    }

    /// Формат сериализации значения без корня "Root", как его пишут сцены
    static SR_UTILS_NS::JsonValue MakeValue(const SR_UTILS_NS::Reflection::Value& value) {
        if (!value.IsValid() || !IsSimpleValueType(value.GetTypeInfo())) {
            return SR_UTILS_NS::JsonValue();
        }

        SR_UTILS_NS::JsonSerializer serializer;
        serializer.SetPrettyPrint(false);
        SR_UTILS_NS::Reflection::SerializeValue(value, serializer);

        SR_UTILS_NS::JsonValue document;
        SR_UTILS_NS::String error;
        if (!document.TryParse(serializer.ToStringBase(), error)) {
            return SR_UTILS_NS::JsonValue();
        }

        auto&& root = document.View().Get("Root");
        return root.IsValid() ? root.Clone() : document.View().Clone();
    }

    static SR_UTILS_NS::JsonValue MakeProperty(const SR_UTILS_NS::Reflection::Property& property) {
        auto&& params = property.GetEditorParams();
        const auto publicity = property.GetPublicity();

        auto&& json = MakeObject();
        json.Set("name", MakeString(property.GetName().ToStringView()));
        json.Set("displayName", MakeString(property.GetDisplayName().ToStringView()));
        json.Set("type", MakeTypeName(&property.GetTypeInfo()));
        json.Set("tooltip", MakeString(params.GetTooltip().ToStringView()));
        json.Set("group", MakeString(params.GetGroup().ToStringView()));
        json.Set("readOnly", MakeBool(property.IsReadOnly()));
        json.Set("hidden", MakeBool(publicity == SR_UTILS_NS::PropertyPublicity::Hidden || publicity == SR_UTILS_NS::PropertyPublicity::HiddenReadOnly));
        json.Set("private", MakeBool(publicity == SR_UTILS_NS::PropertyPublicity::Private));
        json.Set("debugOnly", MakeBool(params.IsDebugOnly()));
        json.Set("script", MakeBool(!property.IsDontScript()));

        auto&& tags = MakeArray();
        for (auto&& tag : property.GetTags()) {
            auto&& tagJson = MakeObject();
            tagJson.Set("name", MakeString(tag.name.ToStringView()));
            tagJson.Set("argument", MakeString(tag.argument));
            tags.Append(tagJson);
        }
        json.Set("tags", tags);
        json.Set("default", MakeValue(property.GetDefaultValue()));

        return json;
    }

    static SR_UTILS_NS::JsonValue MakeMethod(const SR_UTILS_NS::Reflection::Method& method) {
        auto&& json = MakeObject();
        json.Set("name", MakeString(method.GetName().ToStringView()));
        json.Set("displayName", MakeString(method.GetDisplayName().ToStringView()));
        json.Set("returns", MakeTypeName(method.HasReturn() ? method.GetReturnType() : nullptr));
        json.Set("const", MakeBool(method.IsConst()));
        json.Set("editorButton", MakeBool(method.IsEditorButton()));
        json.Set("evaluate", MakeBool(method.IsEvaluate()));

        auto&& params = MakeArray();
        for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
            auto&& param = method.GetParam(i);
            auto&& paramJson = MakeObject();
            paramJson.Set("name", MakeString(param.name.ToStringView()));
            paramJson.Set("type", MakeTypeName(param.pTypeInfo));
            paramJson.Set("output", MakeBool(param.IsOutput()));
            params.Append(paramJson);
        }
        json.Set("params", params);

        return json;
    }

    static SR_UTILS_NS::JsonValue MakeClass(const SR_UTILS_NS::SRClassMeta& meta) {
        static const SR_UTILS_NS::StringAtom componentClass = "Component";

        auto&& json = MakeObject();
        json.Set("name", MakeString(meta.GetFactoryName().ToStringView()));
        json.Set("displayName", MakeString(meta.GetDisplayName().ToStringView()));

        auto&& category = MakeArray();
        for (auto&& item : meta.GetCategory()) {
            category.Append(MakeString(item.ToStringView()));
        }
        json.Set("category", category);

        auto&& bases = MakeArray();
        for (auto&& pBase : meta.GetBaseMetas()) {
            bases.Append(MakeString(pBase->GetFactoryName().ToStringView()));
        }
        json.Set("bases", bases);

        auto&& extensions = MakeArray();
        for (auto&& extension : meta.GetExtensions()) {
            extensions.Append(MakeString(extension.ToStringView()));
        }
        json.Set("extensions", extensions);

        json.Set("component", MakeBool(meta.IsSameOrInherited(componentClass)));
        json.Set("abstract", MakeBool(meta.IsAbstract()));
        json.Set("hidden", MakeBool(meta.IsHidden()));
        json.Set("editorOnly", MakeBool(meta.IsEditorOnly()));
        json.Set("singleton", MakeBool(meta.IsSingleton()));
        json.Set("script", MakeBool(!meta.IsDontScript()));

        auto&& properties = MakeArray();
        for (auto&& property : meta.GetProperties()) {
            properties.Append(MakeProperty(property));
        }
        json.Set("properties", properties);

        auto&& methods = MakeArray();
        for (auto&& method : meta.GetMethods()) {
            methods.Append(MakeMethod(method));
        }
        json.Set("methods", methods);

        return json;
    }

    static SR_UTILS_NS::JsonValue MakeEnums() {
        SR_UTILS_NS::Vector<SR_UTILS_NS::EnumReflector*> reflectors;
        for (auto&& [name, pReflector] : SR_UTILS_NS::EnumReflectorManager::Instance().GetReflectors()) {
            reflectors.emplace_back(pReflector);
        }
        std::sort(reflectors.begin(), reflectors.end(), [](const SR_UTILS_NS::EnumReflector* pLeft, const SR_UTILS_NS::EnumReflector* pRight) {
            return pLeft->GetNameInternal().ToStringView() < pRight->GetNameInternal().ToStringView();
        });

        auto&& enums = MakeArray();
        for (auto&& pReflector : reflectors) {
            auto&& json = MakeObject();
            json.Set("name", MakeString(pReflector->GetNameInternal().ToStringView()));
            json.Set("flags", MakeBool(pReflector->GetEnumVariantInternal() == SR_UTILS_NS::EnumVariant::Flags));

            auto&& values = MakeArray();
            for (auto&& valueName : pReflector->GetNamesInternal()) {
                auto&& value = MakeObject();
                value.Set("name", MakeString(valueName.ToStringView()));
                if (auto&& number = pReflector->FromStringInternal(valueName); number.has_value()) {
                    value.Set("value", MakeInt(number.value()));
                }
                values.Append(value);
            }
            json.Set("values", values);
            enums.Append(json);
        }

        return enums;
    }

    static bool WriteReference(const SR_UTILS_NS::Path& path, SR_UTILS_NS::StringView data) {
        const auto folder = path.GetFolder();
        if (!SR_PLATFORM_NS::CreateDirectories(folder.ToStringView())) {
            SR_ERROR("ReferenceExporter::WriteReference() : failed to create the folder {}.", folder);
            return false;
        }

        /// Путь вне смонтированных папок VFS не откроет
        auto&& pBackend = new SR_UTILS_NS::DirectoryVFSBackend(folder.ToStringView());
        SR_UTILS_NS::VFS::Instance().Mount(folder, pBackend, 0);
        const bool written = SR_UTILS_NS::FileSystem::WriteToFile(path.ToStringView(), data);
        SR_UTILS_NS::VFS::Instance().Unmount(pBackend);
        delete pBackend;

        return written;
    }

    bool Export(const SR_UTILS_NS::Path& path) {
        SR_TRACY_ZONE;

        /// Список свойств класса при первом обращении создаёт его экземпляр ради значений по умолчанию
        bool embeddedResources = false;
        if (!SR_UTILS_NS::TestManager::Instance().InitializeEnvironment("srengine-reference.log", embeddedResources)) {
            return false;
        }

        SR_UTILS_NS::Vector<const SR_UTILS_NS::SRClassMeta*> metas;
        SR_UTILS_NS::Factory::Instance().ForEachClass([&metas](const SR_UTILS_NS::SRClassMeta* pMeta) {
            metas.emplace_back(pMeta);
        });
        std::sort(metas.begin(), metas.end(), [](const SR_UTILS_NS::SRClassMeta* pLeft, const SR_UTILS_NS::SRClassMeta* pRight) {
            return pLeft->GetFactoryName().ToStringView() < pRight->GetFactoryName().ToStringView();
        });

        auto&& classes = MakeArray();
        for (auto&& pMeta : metas) {
            classes.Append(MakeClass(*pMeta));
        }

        auto&& root = MakeObject();
        root.Set("format", MakeInt(REFERENCE_FORMAT_VERSION));
        root.Set("engineVersion", MakeString(SR_ENGINE_VERSION));
        root.Set("classes", classes);
        root.Set("enums", MakeEnums());

    #if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)
        root.Set("angelscript", MakeString(SR_SCRIPTING_NS::AngelScriptPredefined::BuildStandalone()));
    #endif

        const bool written = WriteReference(path, root.View().ToJson());
        if (written) {
            SR_LOG("ReferenceExporter::Export() : exported {} classes to {}.", metas.size(), path);
        }

        Application::DestroyGlobalSingletons();

        return written;
    }
}
