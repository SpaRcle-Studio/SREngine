//
// Created by Monika on 07.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/Hierarchy.h>

#include <Utils/ECS/Component.h>
#include <Utils/ECS/EntityController.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/SceneObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/Reflection/Method.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Serialization/JsonSerialization.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/World/Scene.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr int64_t AUTOMATION_DEFAULT_TREE_DEPTH = 2;
    static constexpr int64_t AUTOMATION_DEFAULT_FIND_LIMIT = 50;

    static SR_UTILS_NS::String GetTypeName(const SR_UTILS_NS::Reflection::TypeInfo* pTypeInfo) {
        SR_UTILS_NS::String type;
        if (pTypeInfo) {
            SR_UTILS_NS::Reflection::SaveTypeInfo(type, pTypeInfo);
        }
        return type;
    }

    /// Ключ, которым Reflection::SerializeValue оборачивает скаляр этого типа; пусто - не скаляр
    static SR_UTILS_NS::StringView GetScalarKey(const SR_UTILS_NS::Reflection::TypeInfo& type) {
        if (type.fieldsCount > 0) {
            return {};
        }

        if (type.IsArithmetic()) {
            switch (type.kind) {
                case SR_UTILS_NS::Reflection::TypeKind::Bool: return "bool";
                case SR_UTILS_NS::Reflection::TypeKind::Float: return "float";
                case SR_UTILS_NS::Reflection::TypeKind::Double: return "double";
                default: return "int";
            }
        }

        switch (type.kind) {
            case SR_UTILS_NS::Reflection::TypeKind::Enum: return "enum";
            case SR_UTILS_NS::Reflection::TypeKind::Path: return "path";
            case SR_UTILS_NS::Reflection::TypeKind::StringView: return "view";
            case SR_UTILS_NS::Reflection::TypeKind::StringAtom: return "atom";
            case SR_UTILS_NS::Reflection::TypeKind::UnicodeString: return "unicode";
            case SR_UTILS_NS::Reflection::TypeKind::String: return "string";
            default: return {};
        }
    }

    static SR_UTILS_NS::StringView GetContainerKey(const SR_UTILS_NS::Reflection::TypeInfo& type) {
        switch (type.kind) {
            case SR_UTILS_NS::Reflection::TypeKind::Vector: return "vector";
            case SR_UTILS_NS::Reflection::TypeKind::Set:
            case SR_UTILS_NS::Reflection::TypeKind::FlatHashSet: return "set";
            case SR_UTILS_NS::Reflection::TypeKind::Map:
            case SR_UTILS_NS::Reflection::TypeKind::FlatHashMap: return "map";
            default: return {};
        }
    }

    /// "raw" - формат Reflection::SerializeValue без корня "Root": то, что принимает DeserializeValue
    static bool ValueToRaw(const SR_UTILS_NS::Reflection::Value& value, SR_UTILS_NS::JsonValue& raw) {
        if (!value.IsValid()) {
            raw.SetNull();
            return true;
        }

        SR_UTILS_NS::JsonSerializer serializer;
        serializer.SetPrettyPrint(false);
        SR_UTILS_NS::Reflection::SerializeValue(value, serializer);

        SR_UTILS_NS::JsonValue document;
        SR_UTILS_NS::String error;
        if (!document.TryParse(serializer.ToStringBase(), error)) {
            return false;
        }

        auto&& root = AutomationJson::Find(document.View(), "Root");
        raw = root.IsValid() ? root.Clone() : document.View().Clone();
        return true;
    }

    static bool RawToValue(const SR_UTILS_NS::JsonValueView& raw, SR_UTILS_NS::Reflection::Value& value) {
        auto&& document = AutomationJson::MakeObject();
        document.Set("Root", raw.Clone());

        SR_UTILS_NS::JsonDeserializer deserializer;
        if (!deserializer.LoadFromStringView(document.View().ToCompactJson())) {
            return false;
        }
        return SR_UTILS_NS::Reflection::DeserializeValue(value, deserializer);
    }

    /// Простой вид по типу: обертки сняты, структура - объект полей, Vector/Set - массив, Map - массив {key, value}.
    /// Value, ссылки на сущности и ресурсы и объекты остаются в своем формате сохранения
    static SR_UTILS_NS::JsonValue ToPlain(const SR_UTILS_NS::JsonValueView& raw, const SR_UTILS_NS::Reflection::TypeInfo* pType) { /// NOLINT(misc-no-recursion)
        if (!raw.IsValid()) {
            return SR_UTILS_NS::JsonValue();
        }

        if (!pType) {
            return raw.Clone();
        }

        if (pType->fieldsCount > 0) {
            auto&& fields = AutomationJson::Find(raw, "fields");
            auto&& object = AutomationJson::MakeObject();
            for (uint32_t i = 0; i < pType->fieldsCount; ++i) {
                auto&& field = pType->pFields[i];
                auto&& value = AutomationJson::Find(fields, field.name.ToStringView());
                if (value.IsValid()) {
                    object.Set(field.name.ToStringView(), ToPlain(value, field.pType));
                }
            }
            return object;
        }

        if (const auto key = GetScalarKey(*pType); !key.empty()) {
            auto&& value = AutomationJson::Find(raw, key);
            return value.IsValid() ? value.Clone() : raw.Clone();
        }

        const auto containerKey = GetContainerKey(*pType);
        if (containerKey.empty()) {
            return raw.Clone();
        }

        auto&& items = AutomationJson::Find(raw, containerKey);
        auto&& array = AutomationJson::MakeArray();
        const uint32_t count = items.IsValid() && items.IsArray() ? items.GetCount() : 0;
        for (uint32_t i = 0; i < count; ++i) {
            if (containerKey == "map") {
                auto&& entry = AutomationJson::MakeObject();
                entry.Set("key", ToPlain(AutomationJson::Find(items.At(i), "key"), pType->GetArgument(0)));
                entry.Set("value", ToPlain(AutomationJson::Find(items.At(i), "value"), pType->GetArgument(1)));
                array.Append(entry);
            }
            else {
                array.Append(ToPlain(items.At(i), pType->GetArgument(0)));
            }
        }
        return array;
    }

    /// Десериализатор пропускает значение не того вида молча: вид проверяется здесь
    static bool ToScalar(const SR_UTILS_NS::JsonValueView& plain, const SR_UTILS_NS::Reflection::TypeInfo& type,
        SR_UTILS_NS::JsonValue& scalar, SR_UTILS_NS::String& error)
    {
        const auto kind = plain.IsValid() ? plain.GetKind() : SR_UTILS_NS::JsonValueKind::Null;

        if (type.kind == SR_UTILS_NS::Reflection::TypeKind::Bool) {
            if (kind == SR_UTILS_NS::JsonValueKind::Boolean) {
                scalar = plain.Clone();
                return true;
            }
            error = "{} expects true or false"_format(GetTypeName(&type));
            return false;
        }

        if (type.IsFloatingPoint()) {
            if (kind == SR_UTILS_NS::JsonValueKind::Number || kind == SR_UTILS_NS::JsonValueKind::Integer) {
                scalar = AutomationJson::MakeNumber(kind == SR_UTILS_NS::JsonValueKind::Number ? plain.GetNumber() : static_cast<double_t>(plain.GetInt()));
                return true;
            }
            error = "{} expects a number"_format(GetTypeName(&type));
            return false;
        }

        if (type.IsArithmetic()) {
            if (kind == SR_UTILS_NS::JsonValueKind::Integer) {
                scalar = plain.Clone();
                return true;
            }
            if (kind == SR_UTILS_NS::JsonValueKind::Number && SR_EQUALS(std::trunc(plain.GetNumber()), plain.GetNumber())) {
                scalar = AutomationJson::MakeInt(static_cast<int64_t>(plain.GetNumber()));
                return true;
            }
            error = "{} expects an integer"_format(GetTypeName(&type));
            return false;
        }

        if (kind == SR_UTILS_NS::JsonValueKind::String) {
            scalar = plain.Clone();
            return true;
        }

        error = "{} expects a string"_format(GetTypeName(&type));
        return false;
    }

    /// Простое значение в raw-формат по типу поверх текущего raw: у структуры можно передать часть полей, остальные
    /// берутся из current (у элементов контейнеров current нет - непереданные поля получают значения по умолчанию)
    static bool FromPlain(const SR_UTILS_NS::JsonValueView& plain, const SR_UTILS_NS::JsonValueView& current,
        const SR_UTILS_NS::Reflection::TypeInfo* pType, SR_UTILS_NS::JsonValue& raw, SR_UTILS_NS::String& error) /// NOLINT(misc-no-recursion)
    {
        if (!pType) {
            raw = plain.Clone();
            return true;
        }

        if (pType->fieldsCount > 0) {
            if (plain.GetKind() != SR_UTILS_NS::JsonValueKind::Object) {
                error = "{} expects an object of fields"_format(GetTypeName(pType));
                return false;
            }

            for (uint32_t i = 0; i < plain.GetCount(); ++i) {
                const auto name = plain.GetKey(i);
                bool isKnown = false;
                for (uint32_t j = 0; j < pType->fieldsCount && !isKnown; ++j) {
                    isKnown = pType->pFields[j].name.ToStringView() == SR_UTILS_NS::StringView(name);
                }
                if (!isKnown) {
                    error = "{} has no field '{}'"_format(GetTypeName(pType), name);
                    return false;
                }
            }

            auto&& currentFields = AutomationJson::Find(current, "fields");
            auto&& fields = AutomationJson::MakeObject();
            for (uint32_t i = 0; i < pType->fieldsCount; ++i) {
                auto&& field = pType->pFields[i];
                auto&& plainField = AutomationJson::Find(plain, field.name.ToStringView());
                auto&& currentField = AutomationJson::Find(currentFields, field.name.ToStringView());

                if (plainField.IsValid()) {
                    SR_UTILS_NS::JsonValue rawField;
                    if (!FromPlain(plainField, currentField, field.pType, rawField, error)) {
                        return false;
                    }
                    fields.Set(field.name.ToStringView(), rawField);
                }
                else if (currentField.IsValid()) {
                    fields.Set(field.name.ToStringView(), currentField.Clone());
                }
            }

            raw = AutomationJson::MakeObject();
            raw.Set("fields", fields);
            return true;
        }

        if (const auto key = GetScalarKey(*pType); !key.empty()) {
            SR_UTILS_NS::JsonValue scalar;
            if (!ToScalar(plain, *pType, scalar, error)) {
                return false;
            }
            raw = AutomationJson::MakeObject();
            raw.Set(key, scalar);
            return true;
        }

        const auto containerKey = GetContainerKey(*pType);
        if (containerKey.empty()) {
            raw = plain.Clone();
            return true;
        }

        if (!plain.IsArray()) {
            error = "{} expects an array"_format(GetTypeName(pType));
            return false;
        }

        auto&& items = AutomationJson::MakeArray();
        for (uint32_t i = 0; i < plain.GetCount(); ++i) {
            SR_UTILS_NS::JsonValue item;
            if (containerKey == "map") {
                SR_UTILS_NS::JsonValue key;
                SR_UTILS_NS::JsonValue value;
                if (!FromPlain(AutomationJson::Find(plain.At(i), "key"), SR_UTILS_NS::JsonValueView(), pType->GetArgument(0), key, error)
                    || !FromPlain(AutomationJson::Find(plain.At(i), "value"), SR_UTILS_NS::JsonValueView(), pType->GetArgument(1), value, error))
                {
                    return false;
                }
                item = AutomationJson::MakeObject();
                item.Set("key", key);
                item.Set("value", value);
            }
            else if (!FromPlain(plain.At(i), SR_UTILS_NS::JsonValueView(), pType->GetArgument(0), item, error)) {
                return false;
            }
            items.Append(item);
        }

        raw = AutomationJson::MakeObject();
        raw.Set(containerKey, items);
        return true;
    }

    static void SetValueJson(SR_UTILS_NS::JsonValue& target, const SR_UTILS_NS::Reflection::Value& value) {
        SR_UTILS_NS::JsonValue raw;
        if (ValueToRaw(value, raw)) {
            target.Set("value", ToPlain(raw.View(), value.IsValid() ? &value.GetTypeInfo() : nullptr));
            target.Set("raw", raw);
        }
    }

    /// plain (простой вид) или raw (формат сериализации) записывается в value; пустая строка - успех
    static SR_UTILS_NS::String ApplyJson(const SR_UTILS_NS::JsonValueView& plain, const SR_UTILS_NS::JsonValueView& raw, SR_UTILS_NS::Reflection::Value& value) {
        if (raw.IsValid()) {
            return RawToValue(raw, value) ? SR_UTILS_NS::String() : "raw value does not match type {}"_format(GetTypeName(&value.GetTypeInfo()));
        }

        SR_UTILS_NS::JsonValue current;
        if (!ValueToRaw(value, current)) {
            return "the current value cannot be serialized";
        }

        SR_UTILS_NS::JsonValue merged;
        SR_UTILS_NS::String error;
        if (!FromPlain(plain, current.View(), &value.GetTypeInfo(), merged, error)) {
            return error;
        }

        return RawToValue(merged.View(), value) ? SR_UTILS_NS::String() : "value does not match type {}"_format(GetTypeName(&value.GetTypeInfo()));
    }

    static SR_UTILS_NS::String GetObjectPath(const SR_UTILS_NS::SceneObject* pObject) {
        SR_UTILS_NS::String path(pObject->GetName().ToStringView());
        for (const SR_UTILS_NS::SceneObject* pParent = pObject->GetParent().Get(); pParent; pParent = pParent->GetParent().Get()) {
            path = SR_UTILS_NS::String(pParent->GetName().ToStringView()) + "/" + path;
        }
        return path;
    }

    static SR_UTILS_NS::SceneObject::Ptr FindByPath(SR_WORLD_NS::Scene& scene, SR_UTILS_NS::StringView path) {
        SR_UTILS_NS::SceneObject::Ptr pCurrent;
        uint64_t start = 0;

        while (start <= path.size()) {
            auto end = path.find('/', start);
            if (end == SR_UTILS_NS::StringView::npos) {
                end = path.size();
            }

            const SR_UTILS_NS::StringView name = path.substr(start, end - start);
            SR_UTILS_NS::SceneObject::Ptr pNext;

            if (!pCurrent) {
                for (auto&& pRoot : scene.GetRootSceneObjects()) {
                    if (pRoot && pRoot->GetName().ToStringView() == name) {
                        pNext = pRoot;
                        break;
                    }
                }
            }
            else {
                for (auto&& pChild : pCurrent->GetChildrenRef()) {
                    if (pChild && pChild->GetName().ToStringView() == name) {
                        pNext = pChild;
                        break;
                    }
                }
            }

            if (!pNext) {
                return SR_UTILS_NS::SceneObject::Ptr();
            }

            pCurrent = pNext;
            start = end + 1;
        }

        return pCurrent;
    }

    static SR_UTILS_NS::SceneObject::Ptr FindTargetObject(AutomationCall& call, Engine& engine) {
        auto&& pScene = engine.GetScene();
        if (!pScene) {
            call.Fail("no scene");
            return SR_UTILS_NS::SceneObject::Ptr();
        }

        if (call.HasParam("id")) {
            /// id сущностей больше 2^53: строкой, иначе клиенты с числами double их округляют
            SR_UTILS_NS::EntityId id = 0;
            auto&& idParam = call.GetParam("id");
            if (idParam.GetKind() == SR_UTILS_NS::JsonValueKind::String) {
                const auto text = idParam.GetString();
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), id);
                if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size()) {
                    call.Fail("id '{}' is not a number"_format(text));
                    return SR_UTILS_NS::SceneObject::Ptr();
                }
            }
            else {
                id = static_cast<SR_UTILS_NS::EntityId>(call.GetInt("id", 0));
            }

            auto&& pEntity = pScene->GetEntityController()->FindById(id);
            auto pObject = pEntity ? pEntity.DynamicCast<SR_UTILS_NS::SceneObject>() : SR_UTILS_NS::SceneObject::Ptr();
            if (!pObject) {
                call.Fail("no scene object with id {}"_format(id));
            }
            return pObject;
        }

        if (call.HasParam("path")) {
            const auto path = call.GetString("path");
            auto pObject = FindByPath(*pScene, path);
            if (!pObject) {
                call.Fail("no scene object at path '{}'"_format(path));
            }
            return pObject;
        }

        call.Fail("pass id or path of the scene object");
        return SR_UTILS_NS::SceneObject::Ptr();
    }

    /// Компонент-поведение находится и по имени класса скрипта: тогда это объект его полей
    static SR_UTILS_NS::SRClass* FindTargetClass(AutomationCall& call, SR_UTILS_NS::SceneObject::Ptr pObject) {
        const auto component = call.GetString("component");
        if (component.empty()) {
            return pObject.Get();
        }

        const SR_UTILS_NS::StringAtom name(component);

        if (name == "Transform") {
            if (auto&& pGameObject = dynamic_cast<SR_UTILS_NS::GameObject*>(pObject.Get())) {
                if (auto&& pTransform = pGameObject->TryGetTransform()) {
                    return &*pTransform;
                }
            }
        }

        for (auto&& pComponent : pObject->GetComponents()) {
            if (!pComponent) {
                continue;
            }

            if (pComponent->GetMeta()->IsSameOrInherited(name)) {
                return &*pComponent;
            }

            auto&& pProperties = pComponent->GetPropertiesObject();
            if (pProperties && pProperties != pComponent.Get() && pProperties->GetMeta()->IsSameOrInherited(name)) {
                return pProperties;
            }
        }

        call.Fail("object '{}' has no component '{}'"_format(pObject->GetName().ToStringView(), component));
        return nullptr;
    }

    static bool GetVector3Param(AutomationCall& call, SR_UTILS_NS::StringView name, SR_MATH_NS::FVector3& vector) {
        if (!call.HasParam(name)) {
            return true;
        }

        auto&& param = call.GetParam(name);
        if (!param.IsArray() || param.GetCount() != 3) {
            call.Fail("{} expects an array [x, y, z]"_format(name));
            return false;
        }

        float_t values[3] = { 0.f, 0.f, 0.f };
        for (uint32_t i = 0; i < 3; ++i) {
            auto&& item = param.At(i);
            if (item.GetKind() == SR_UTILS_NS::JsonValueKind::Number) {
                values[i] = static_cast<float_t>(item.GetNumber());
            }
            else if (item.GetKind() == SR_UTILS_NS::JsonValueKind::Integer) {
                values[i] = static_cast<float_t>(item.GetInt());
            }
            else {
                call.Fail("{} expects numbers"_format(name));
                return false;
            }
        }

        vector = SR_MATH_NS::FVector3(values[0], values[1], values[2]);
        return true;
    }

    static SR_UTILS_NS::Component::Ptr FindComponent(const SR_UTILS_NS::SceneObject::Ptr& pObject, SR_UTILS_NS::StringAtom name) {
        for (auto&& pComponent : pObject->GetComponents()) {
            if (pComponent && pComponent->GetMeta()->IsSameOrInherited(name)) {
                return pComponent;
            }
        }
        return SR_UTILS_NS::Component::Ptr();
    }

    static bool AddComponentByName(AutomationCall& call, const SR_UTILS_NS::SceneObject::Ptr& pObject, SR_UTILS_NS::StringView name) {
        auto&& pComponent = SR_UTILS_NS::Factory::Instance().Create<SR_UTILS_NS::Component>(SR_UTILS_NS::StringAtom(name));
        if (!pComponent) {
            call.Fail("unknown component '{}'"_format(name));
            return false;
        }

        if (!pObject->AddComponent(pComponent)) {
            call.Fail("failed to add component '{}' to '{}'"_format(name, pObject->GetName().ToStringView()));
            return false;
        }

        return true;
    }

    static SR_UTILS_NS::JsonValue DescribeObject(const SR_UTILS_NS::SceneObject::Ptr& pObject, int64_t depth, bool withComponents) {
        auto&& node = AutomationJson::MakeObject();
        node.Set("id", AutomationJson::MakeString("{}"_format(pObject->GetEntityId())));
        node.Set("name", AutomationJson::MakeString(pObject->GetName().ToStringView()));
        node.Set("enabled", AutomationJson::MakeBool(pObject->IsEnabled()));
        node.Set("active", AutomationJson::MakeBool(pObject->IsActive()));

        if (withComponents) {
            auto&& components = AutomationJson::MakeArray();
            for (auto&& pComponent : pObject->GetComponents()) {
                if (!pComponent) {
                    continue;
                }

                SR_UTILS_NS::String type(pComponent->GetMeta()->GetFactoryName().ToStringView());
                auto&& pProperties = pComponent->GetPropertiesObject();
                if (pProperties && pProperties != pComponent.Get()) {
                    type += ":";
                    type += pProperties->GetMeta()->GetFactoryName().ToStringView();
                }
                components.Append(AutomationJson::MakeString(type));
            }
            node.Set("components", components);
        }

        auto&& children = pObject->GetChildrenRef();
        if (depth > 0) {
            auto&& childNodes = AutomationJson::MakeArray();
            for (auto&& pChild : children) {
                if (pChild) {
                    childNodes.Append(DescribeObject(pChild, depth - 1, withComponents));
                }
            }
            node.Set("children", childNodes);
        }
        else {
            node.Set("childrenCount", AutomationJson::MakeInt(static_cast<int64_t>(children.size())));
        }

        return node;
    }

    static void FindObjects(const SR_UTILS_NS::SceneObject::Ptr& pObject, const SR_UTILS_NS::String& name, SR_UTILS_NS::StringAtom component,
        uint64_t limit, SR_UTILS_NS::JsonValue& result, uint64_t& count)
    {
        if (!pObject || count >= limit) {
            return;
        }

        bool isMatch = name.empty() || pObject->GetName().ToStringView() == SR_UTILS_NS::StringView(name);
        if (isMatch && !component.Empty()) {
            isMatch = false;
            for (auto&& pComponent : pObject->GetComponents()) {
                if (!pComponent) {
                    continue;
                }

                auto&& pProperties = pComponent->GetPropertiesObject();
                if (pComponent->GetMeta()->IsSameOrInherited(component)
                    || (pProperties && pProperties != pComponent.Get() && pProperties->GetMeta()->IsSameOrInherited(component)))
                {
                    isMatch = true;
                    break;
                }
            }
        }

        if (isMatch) {
            auto&& entry = AutomationJson::MakeObject();
            entry.Set("id", AutomationJson::MakeString("{}"_format(pObject->GetEntityId())));
            entry.Set("path", AutomationJson::MakeString(GetObjectPath(pObject.Get())));
            result.Append(entry);
            ++count;
        }

        for (auto&& pChild : pObject->GetChildrenRef()) {
            FindObjects(pChild, name, component, limit, result, count);
        }
    }

    static void RegisterSceneQueries(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "scene.tree",
            "Scene objects with ids, components (Behaviour:ScriptClass) and children",
            "id|path: root object, default all roots; depth: int - default 2; components: bool - default true",
            [](AutomationCall& call, Engine& engine) {
                auto&& pScene = engine.GetScene();
                if (!pScene) {
                    call.Fail("no scene");
                    return;
                }

                const int64_t depth = SR_MAX(call.GetInt("depth", AUTOMATION_DEFAULT_TREE_DEPTH), static_cast<int64_t>(0));
                const bool withComponents = call.GetBool("components", true);

                auto&& objects = AutomationJson::MakeArray();
                if (call.HasParam("id") || call.HasParam("path")) {
                    auto pObject = FindTargetObject(call, engine);
                    if (!pObject) {
                        return;
                    }
                    objects.Append(DescribeObject(pObject, depth, withComponents));
                }
                else {
                    for (auto&& pRoot : pScene->GetRootSceneObjects()) {
                        if (pRoot) {
                            objects.Append(DescribeObject(pRoot, depth, withComponents));
                        }
                    }
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("scene", AutomationJson::MakeString(pScene->GetPath().ToStringView()));
                result.Set("objects", objects);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "scene.find",
            "Scene objects by exact name and/or component type (or script class)",
            "name: string; component: string; limit: int - default 50",
            [](AutomationCall& call, Engine& engine) {
                auto&& pScene = engine.GetScene();
                if (!pScene) {
                    call.Fail("no scene");
                    return;
                }

                const auto name = call.GetString("name");
                const auto component = call.GetString("component");
                if (name.empty() && component.empty()) {
                    call.Fail("pass name and/or component");
                    return;
                }

                const auto limit = static_cast<uint64_t>(SR_MAX(call.GetInt("limit", AUTOMATION_DEFAULT_FIND_LIMIT), static_cast<int64_t>(1)));
                const SR_UTILS_NS::StringAtom componentName = component.empty() ? SR_UTILS_NS::StringAtom() : SR_UTILS_NS::StringAtom(component);

                auto&& objects = AutomationJson::MakeArray();
                uint64_t count = 0;
                for (auto&& pRoot : pScene->GetRootSceneObjects()) {
                    FindObjects(pRoot, name, componentName, limit, objects, count);
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("objects", objects);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "object.get",
            "Scene object state: path, flags, global transform, components",
            "id|path",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                if (!pObject) {
                    return;
                }

                auto&& result = DescribeObject(pObject, 0, true);
                result.Set("path", AutomationJson::MakeString(GetObjectPath(pObject.Get())));

                if (auto&& pGameObject = dynamic_cast<SR_UTILS_NS::GameObject*>(pObject.Get())) {
                    if (auto&& pTransform = pGameObject->TryGetTransform()) {
                        const auto position = pTransform->GetGlobalTranslation();
                        const auto rotation = pTransform->GetGlobalRotation();

                        auto&& translation = AutomationJson::MakeArray();
                        translation.Append(AutomationJson::MakeNumber(position.x));
                        translation.Append(AutomationJson::MakeNumber(position.y));
                        translation.Append(AutomationJson::MakeNumber(position.z));
                        result.Set("position", translation);

                        auto&& quaternion = AutomationJson::MakeArray();
                        quaternion.Append(AutomationJson::MakeNumber(rotation.x));
                        quaternion.Append(AutomationJson::MakeNumber(rotation.y));
                        quaternion.Append(AutomationJson::MakeNumber(rotation.z));
                        quaternion.Append(AutomationJson::MakeNumber(rotation.w));
                        result.Set("rotation", quaternion);
                    }
                }

                call.Succeed(std::move(result));
            }
        });
    }

    static void RegisterReflection(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "property.list",
            "Reflected properties of a scene object, its Transform or component with their values",
            "id|path; component: string - type or script class, omit for the object itself",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                auto&& pTarget = pObject ? FindTargetClass(call, pObject) : nullptr;
                if (!pTarget) {
                    return;
                }

                auto&& properties = AutomationJson::MakeArray();
                pTarget->GetMeta()->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                    auto&& entry = AutomationJson::MakeObject();
                    entry.Set("name", AutomationJson::MakeString(property.GetName().ToStringView()));
                    entry.Set("type", AutomationJson::MakeString(GetTypeName(&property.GetTypeInfo())));

                    const auto value = property.Get(pTarget);
                    SR_UTILS_NS::JsonValue raw;
                    if (ValueToRaw(value, raw)) {
                        entry.Set("value", ToPlain(raw.View(), value.IsValid() ? &value.GetTypeInfo() : nullptr));
                    }

                    properties.Append(entry);
                });

                auto&& result = AutomationJson::MakeObject();
                result.Set("class", AutomationJson::MakeString(pTarget->GetMeta()->GetFactoryName().ToStringView()));
                result.Set("properties", properties);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "property.get",
            "Value of a reflected property: value - plain JSON, raw - the engine serialization format",
            "id|path; component: string; property: string",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                auto&& pTarget = pObject ? FindTargetClass(call, pObject) : nullptr;
                if (!pTarget) {
                    return;
                }

                const auto name = call.GetString("property");
                auto&& pProperty = pTarget->GetMeta()->FindProperty(SR_UTILS_NS::StringAtom(name));
                if (!pProperty) {
                    call.Fail("{} has no property '{}'"_format(pTarget->GetMeta()->GetFactoryName().ToStringView(), name));
                    return;
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("type", AutomationJson::MakeString(GetTypeName(&pProperty->GetTypeInfo())));
                SetValueJson(result, pProperty->Get(pTarget));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "property.set",
            "Sets a reflected property: value - plain JSON as property.get returns (a structure may pass only some fields), "
            "or raw - the engine serialization format",
            "id|path; component: string; property: string; value: json | raw: json",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                auto&& pTarget = pObject ? FindTargetClass(call, pObject) : nullptr;
                if (!pTarget) {
                    return;
                }

                const auto name = call.GetString("property");
                auto&& pProperty = pTarget->GetMeta()->FindProperty(SR_UTILS_NS::StringAtom(name));
                if (!pProperty) {
                    call.Fail("{} has no property '{}'"_format(pTarget->GetMeta()->GetFactoryName().ToStringView(), name));
                    return;
                }

                auto&& plain = call.GetParam("value");
                auto&& raw = call.GetParam("raw");
                if (!plain.IsValid() && !raw.IsValid()) {
                    call.Fail("value (plain) or raw (engine serialization format) is required");
                    return;
                }

                SR_UTILS_NS::Reflection::Value value = pProperty->Get(pTarget).Copy();
                if (const auto error = ApplyJson(plain, raw, value); !error.empty()) {
                    call.Fail(error);
                    return;
                }

                pProperty->Set(pTarget, value);
                pProperty->OnChanged(pTarget);
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "method.list",
            "Reflected methods of a scene object, its Transform or component",
            "id|path; component: string",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                auto&& pTarget = pObject ? FindTargetClass(call, pObject) : nullptr;
                if (!pTarget) {
                    return;
                }

                auto&& methods = AutomationJson::MakeArray();
                pTarget->GetMeta()->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                    auto&& params = AutomationJson::MakeArray();
                    for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
                        auto&& param = method.GetParam(i);
                        auto&& entry = AutomationJson::MakeObject();
                        entry.Set("name", AutomationJson::MakeString(param.name.ToStringView()));
                        entry.Set("type", AutomationJson::MakeString(GetTypeName(param.pTypeInfo)));
                        params.Append(entry);
                    }

                    auto&& entry = AutomationJson::MakeObject();
                    entry.Set("name", AutomationJson::MakeString(method.GetName().ToStringView()));
                    entry.Set("params", params);
                    entry.Set("returns", AutomationJson::MakeString(method.HasReturn() ? GetTypeName(method.GetReturnType()) : SR_UTILS_NS::String("void")));
                    methods.Append(entry);
                });

                auto&& result = AutomationJson::MakeObject();
                result.Set("class", AutomationJson::MakeString(pTarget->GetMeta()->GetFactoryName().ToStringView()));
                result.Set("methods", methods);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "method.invoke",
            "Calls a reflected method; args - plain JSON values, omitted trailing args are defaults",
            "id|path; component: string; method: string; args: array",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                auto&& pTarget = pObject ? FindTargetClass(call, pObject) : nullptr;
                if (!pTarget) {
                    return;
                }

                const auto name = call.GetString("method");
                auto&& pMethod = pTarget->GetMeta()->FindMethod(SR_UTILS_NS::StringAtom(name));
                if (!pMethod) {
                    call.Fail("{} has no method '{}'"_format(pTarget->GetMeta()->GetFactoryName().ToStringView(), name));
                    return;
                }

                auto&& args = call.GetParam("args");
                const uint32_t argsCount = args.IsValid() && args.IsArray() ? args.GetCount() : 0;
                if (argsCount > pMethod->GetParamsCount()) {
                    call.Fail("method '{}' takes {} arguments"_format(name, pMethod->GetParamsCount()));
                    return;
                }

                SR_UTILS_NS::Vector<SR_UTILS_NS::Reflection::Value> values;
                values.reserve(pMethod->GetParamsCount());
                for (uint32_t i = 0; i < pMethod->GetParamsCount(); ++i) {
                    values.emplace_back(SR_UTILS_NS::Reflection::Value::CreateDefault(pMethod->GetParam(i).pTypeInfo));
                    if (i >= argsCount) {
                        continue;
                    }

                    if (const auto error = ApplyJson(args.At(i), SR_UTILS_NS::JsonValueView(), values.back()); !error.empty()) {
                        call.Fail("argument {}: {}"_format(i, error));
                        return;
                    }
                }

                SR_UTILS_NS::Vector<SR_UTILS_NS::Reflection::Value*> pointers;
                pointers.reserve(values.size());
                for (auto&& value : values) {
                    pointers.emplace_back(&value);
                }

                const auto returned = pMethod->Invoke(*pTarget, SR_UTILS_NS::Reflection::Method::Params(pointers.data(), pointers.size()));

                auto&& result = AutomationJson::MakeObject();
                if (pMethod->HasReturn()) {
                    SetValueJson(result, returned);
                }

                auto&& outputs = AutomationJson::MakeArray();
                for (uint32_t i = 0; i < pMethod->GetParamsCount(); ++i) {
                    if (!pMethod->IsOutputParam(i)) {
                        continue;
                    }

                    SR_UTILS_NS::JsonValue raw;
                    if (ValueToRaw(values[i], raw)) {
                        outputs.Append(ToPlain(raw.View(), values[i].IsValid() ? &values[i].GetTypeInfo() : nullptr));
                    }
                }
                result.Set("outputs", outputs);

                call.Succeed(std::move(result));
            }
        });
    }

    static void RegisterSceneEditing(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "object.create",
            "Creates a game object or a prefab instance in the current scene; position, rotation (euler degrees) and scale are local to the parent",
            "name: string - default GameObject; prefab: string - prefab path from Resources; parent: string - path of the parent object; "
            "position, rotation, scale: [x, y, z]; components: array of component type names",
            [](AutomationCall& call, Engine& engine) {
                auto&& pScene = engine.GetScene();
                if (!pScene) {
                    call.Fail("no scene");
                    return;
                }

                SR_UTILS_NS::SceneObject::Ptr pParent;
                if (call.HasParam("parent")) {
                    const auto parentPath = call.GetString("parent");
                    pParent = FindByPath(*pScene, parentPath);
                    if (!pParent) {
                        call.Fail("no scene object at path '{}'"_format(parentPath));
                        return;
                    }
                }

                SR_MATH_NS::FVector3 position;
                SR_MATH_NS::FVector3 rotation;
                SR_MATH_NS::FVector3 scale(1.f, 1.f, 1.f);
                if (!GetVector3Param(call, "position", position) || !GetVector3Param(call, "rotation", rotation) || !GetVector3Param(call, "scale", scale)) {
                    return;
                }

                auto&& components = call.GetParam("components");
                if (components.IsValid() && !components.IsArray()) {
                    call.Fail("components expects an array of component type names");
                    return;
                }

                const bool isPrefab = call.HasParam("prefab");

                SR_UTILS_NS::SceneObject::Ptr pObject;
                if (isPrefab) {
                    pObject = pScene->InstanceFromFile(SR_UTILS_NS::Path(call.GetString("prefab")));
                    if (pObject && call.HasParam("name")) {
                        pObject->SetName(SR_UTILS_NS::StringAtom(call.GetString("name")));
                    }
                }
                else {
                    pObject = pScene->InstanceGameObject(SR_UTILS_NS::StringAtom(call.GetString("name", "GameObject"))).DynamicCast<SR_UTILS_NS::SceneObject>();
                }

                if (!pObject) {
                    call.Fail(isPrefab ? "failed to instance prefab '{}'"_format(call.GetString("prefab")) : SR_UTILS_NS::String("failed to create a game object"));
                    return;
                }

                if (pParent && !pParent->AddChild(pObject)) {
                    pObject->Destroy();
                    call.Fail("failed to attach the object to '{}'"_format(pParent->GetName().ToStringView()));
                    return;
                }

                auto&& pGameObject = dynamic_cast<SR_UTILS_NS::GameObject*>(pObject.Get());
                if (auto&& pTransform = pGameObject ? pGameObject->GetTransform() : SR_HTYPES_NS::Ref<SR_UTILS_NS::Transform>()) {
                    if (!isPrefab || call.HasParam("position")) {
                        pTransform->SetTranslation(position);
                    }
                    if (!isPrefab || call.HasParam("rotation")) {
                        pTransform->SetRotation(rotation);
                    }
                    if (!isPrefab || call.HasParam("scale")) {
                        pTransform->SetScale(scale);
                    }
                }

                const uint32_t componentsCount = components.IsValid() ? components.GetCount() : 0;
                for (uint32_t i = 0; i < componentsCount; ++i) {
                    if (components.At(i).GetKind() != SR_UTILS_NS::JsonValueKind::String) {
                        pObject->Destroy();
                        call.Fail("components expects an array of component type names");
                        return;
                    }

                    if (!AddComponentByName(call, pObject, components.At(i).GetString())) {
                        pObject->Destroy();
                        return;
                    }
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("id", AutomationJson::MakeString("{}"_format(pObject->GetEntityId())));
                result.Set("path", AutomationJson::MakeString(GetObjectPath(pObject.Get())));
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "object.destroy",
            "Destroys a scene object with its children",
            "id|path",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                if (!pObject) {
                    return;
                }

                pObject->Destroy();
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "editor.select",
            "Selects a scene object in the editor hierarchy (as a click); without id and path clears the selection",
            "id|path - optional",
            [](AutomationCall& call, Engine& engine) {
                auto&& pEditor = engine.GetEditor();
                auto&& pHierarchy = pEditor ? pEditor->GetWidget<SR_CORE_GUI_NS::Hierarchy>() : nullptr;
                if (!pHierarchy) {
                    call.Fail("no editor in this process");
                    return;
                }

                if (!call.HasParam("id") && !call.HasParam("path")) {
                    pHierarchy->ClearSelected();
                    call.Succeed();
                    return;
                }

                auto pObject = FindTargetObject(call, engine);
                if (!pObject) {
                    return;
                }

                pHierarchy->SelectGameObject(pObject);
                call.Succeed();
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "component.add",
            "Adds a component of the given type to a scene object",
            "id|path; component: string - component type name",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                if (!pObject) {
                    return;
                }

                const auto component = call.GetString("component");
                if (component.empty()) {
                    call.Fail("pass component");
                    return;
                }

                if (AddComponentByName(call, pObject, component)) {
                    call.Succeed();
                }
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "component.remove",
            "Removes the first component of the given type (or its subclass) from a scene object",
            "id|path; component: string - component type name",
            [](AutomationCall& call, Engine& engine) {
                auto pObject = FindTargetObject(call, engine);
                if (!pObject) {
                    return;
                }

                const auto component = call.GetString("component");
                auto&& pComponent = FindComponent(pObject, SR_UTILS_NS::StringAtom(component));
                if (!pComponent) {
                    call.Fail("object '{}' has no component '{}'"_format(pObject->GetName().ToStringView(), component));
                    return;
                }

                if (!pObject->RemoveComponent(pComponent)) {
                    call.Fail("failed to remove component '{}'"_format(component));
                    return;
                }

                call.Succeed();
            }
        });
    }

    void RegisterScene(Automation& automation) {
        RegisterSceneQueries(automation);
        RegisterReflection(automation);
        RegisterSceneEditing(automation);
    }
}
