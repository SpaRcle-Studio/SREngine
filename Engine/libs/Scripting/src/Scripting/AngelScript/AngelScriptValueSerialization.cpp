//
// Created by Codex on 13.11.2026.
//

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptValueSerialization.h>
#include <Scripting/AngelScript/AngelScriptObjectGraph.h>
#include <Scripting/AngelScript/AngelScriptBindings.h>
#include <Scripting/AngelScript/AngelScriptTypeReflection.h>
#include <Scripting/AngelScript/AngelScriptBindingHelpers.h>

#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Common/EnumReflector.h>
#include <Utils/FileSystem/Path.h>
#include <Utils/Serialization/Serializable.h>
#include <Utils/Serialization/JsonSerialization.h>
#include <Utils/Serialization/BinarySerialization.h>
#include <Utils/Serialization/SerializedValue.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Types/Optional.h>
#include <Utils/Profile/TracyContext.h>

namespace SR_SCRIPTING_NS {
    namespace AngelScriptSerializationHelpers {
        SR_UTILS_NS::Reflection::Value Argument(asIScriptGeneric* pCall, uint32_t index, void*& pScriptObject) {
            auto&& pBindings = static_cast<AngelScriptBindings*>(pCall->GetAuxiliary());
            asDWORD flags = 0;
            const auto typeId = pCall->GetArgTypeId(index, &flags);
            auto&& pType = AngelScriptTypeReflection::Resolve(pBindings, pCall->GetEngine(), typeId);
            void* pAddress = pCall->GetArgAddress(index);
            if (!pType || !pAddress) {
                return {};
            }
            const bool isConst = (flags & asTM_CONST) != 0;
            if (pType->kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject) {
                pScriptObject = pAddress;
                return SR_UTILS_NS::Reflection::ValueRef(pType, &pScriptObject, isConst).ToValue();
            }
            if (auto&& pNativeType = pBindings->FindType(typeId); pNativeType && !pNativeType->IsValue() &&
                !AngelScriptBindingHelpers::Primitive(*pType)) {
                auto&& pObject = (typeId & asTYPEID_OBJHANDLE) ? *static_cast<AngelScriptNativeObject**>(pAddress) :
                    static_cast<AngelScriptNativeObject*>(pAddress);
                return pObject && pObject->IsAlive() ? SR_UTILS_NS::Reflection::ValueRef(&pObject->value.GetTypeInfo(),
                    pObject->value.Data(), isConst || pObject->value.IsConst()).ToValue() : SR_UTILS_NS::Reflection::Value();
            }
            return SR_UTILS_NS::Reflection::ValueRef(pType, pAddress, isConst).ToValue();
        }

        void Serialize(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;
            void* pScriptObject = nullptr;
            auto value = Argument(pCall, 0, pScriptObject);
            SR_UTILS_NS::String result;
            if (value && CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                SR_UTILS_NS::JsonSerializer serializer;
                serializer.SetPrettyPrint(false);
                SaveAngelScriptValue(value, serializer);
                result = serializer.ToStringBase();
            }
            else {
                AngelScriptBindingHelpers::Exception("SerializeScriptValue: unsupported value type");
            }
            new(pCall->GetAddressOfReturnLocation()) SR_UTILS_NS::String(std::move(result));
        }

        void Deserialize(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;
            void* pScriptObject = nullptr;
            auto value = Argument(pCall, 1, pScriptObject);
            auto&& pText = static_cast<SR_UTILS_NS::String*>(pCall->GetArgObject(0));
            SR_UTILS_NS::JsonDeserializer deserializer;
            pCall->SetReturnByte(value && !value.IsConst() && pText && CanSerializeAngelScriptValue(value.GetTypeInfo()) &&
                deserializer.LoadFromStringView(*pText) && LoadAngelScriptValue(value, deserializer));
        }

        const auto storedTypeId = SR_UTILS_NS::SerializationId::Create("type");
        const auto storedPayloadId = SR_UTILS_NS::SerializationId::Create("payload");

        SR_UTILS_NS::SerializedValue* SerializedValueSelf(asIScriptGeneric* pCall, bool isMutable) {
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            if (!pObject || !pObject->IsAlive()) {
                AngelScriptBindingHelpers::Exception("Engine object has been destroyed");
                return nullptr;
            }

            if (isMutable && pObject->value.IsConst()) {
                AngelScriptBindingHelpers::Exception("Cannot modify a const native view");
                return nullptr;
            }

            if (&pObject->value.GetTypeInfo() != SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::SerializedValue>()) {
                AngelScriptBindingHelpers::Exception("SerializedValue: unexpected native storage");
                return nullptr;
            }

            return pObject->value.Cast<SR_UTILS_NS::SerializedValue>();
        }

        SR_UTILS_NS::String ArgumentDeclaration(asIScriptGeneric* pCall) {
            const auto typeId = pCall->GetArgTypeId(0) & ~asTYPEID_HANDLETOCONST;
            return SR_UTILS_NS::String(pCall->GetEngine()->GetTypeDeclaration(typeId, true));
        }

        /// Скриптовый класс восстанавливается и в переменную базового класса, остальные типы - только в такой же
        bool IsScriptClass(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            return info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle;
        }

        void StoreSerializedValue(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;
            pCall->SetReturnByte(false);

            auto&& pTarget = SerializedValueSelf(pCall, true);
            if (!pTarget) {
                return;
            }

            void* pScriptObject = nullptr;
            auto value = Argument(pCall, 0, pScriptObject);
            if (!value || !CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                AngelScriptBindingHelpers::Exception("SerializedValue.Store: unsupported value type");
                return;
            }

            SR_UTILS_NS::BinarySerializer serializer;
            serializer.WriteString(ArgumentDeclaration(pCall).ToStringView(), storedTypeId);
            serializer.BeginObject(storedPayloadId);
            SaveAngelScriptValue(value, serializer);
            serializer.EndObject();
            serializer.ToBytes(pTarget->GetData());

            pCall->SetReturnByte(true);
        }

        void RestoreSerializedValue(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;
            pCall->SetReturnByte(false);

            auto&& pSource = SerializedValueSelf(pCall, false);
            if (!pSource || pSource->IsEmpty()) {
                return;
            }

            void* pScriptObject = nullptr;
            auto value = Argument(pCall, 0, pScriptObject);
            if (!value || value.IsConst() || !CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                AngelScriptBindingHelpers::Exception("SerializedValue.Restore: unsupported value type");
                return;
            }

            /// Сохраненный класс ищется в модуле ожидаемого типа, а у зарегистрированного движком типа модуля нет
            if (IsScriptClass(value.GetTypeInfo())) {
                auto&& pExpected = static_cast<asITypeInfo*>(value.GetTypeInfo().vtable.pRuntimeData);
                if (!pExpected || !pExpected->GetModule()) {
                    AngelScriptBindingHelpers::Exception("SerializedValue.Restore: expected a script class");
                    return;
                }
            }

            /// Испорченные или чужие данные - обычный отказ, а не исключение: они могут прийти по сети
            auto&& data = pSource->GetData();
            SR_UTILS_NS::BinaryDeserializer deserializer;
            if (!deserializer.LoadFromBytes(data.data(), data.size())) {
                return;
            }

            SR_UTILS_NS::String declaration;
            deserializer.ReadString(declaration, storedTypeId);
            if (!IsScriptClass(value.GetTypeInfo()) && declaration != ArgumentDeclaration(pCall)) {
                return;
            }

            if (!deserializer.BeginObject(storedPayloadId)) {
                return;
            }

            const bool success = LoadAngelScriptValue(value, deserializer);
            deserializer.EndObject();

            pCall->SetReturnByte(success);
        }

        const auto valueId = SR_UTILS_NS::SerializationId::Create("value");
        const auto itemsId = SR_UTILS_NS::SerializationId::Create("items");
        const auto itemId = SR_UTILS_NS::SerializationId::Create("item");
        const auto keyId = SR_UTILS_NS::SerializationId::Create("key");
        const auto mappedId = SR_UTILS_NS::SerializationId::Create("mapped");

        bool IsSerializableReference(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            return info.kind == SR_UTILS_NS::Reflection::TypeKind::Object ||
                info.kind == SR_UTILS_NS::Reflection::TypeKind::EntityRef ||
                info.kind == SR_UTILS_NS::Reflection::TypeKind::ResourceRef;
        }

        void CollectLegacyComponents(const SR_UTILS_NS::Reflection::ValueRef& value,
            SR_UTILS_NS::Vector<SR_UTILS_NS::Reflection::ValueRef>& components) { /// NOLINT(misc-no-recursion)
            auto&& info = value.GetTypeInfo();
            if (info.fieldsCount == 0) {
                if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                    components.emplace_back(SR_UTILS_NS::Reflection::TypeOf<uint8_t>(), value.Data(), value.IsConst());
                }
                else {
                    components.emplace_back(value);
                }
                return;
            }
            for (uint32_t i = 0; i < info.fieldsCount; ++i) {
                auto&& field = info.pFields[i];
                CollectLegacyComponents(SR_UTILS_NS::Reflection::ValueRef(field.pType,
                    static_cast<uint8_t*>(value.Data()) + field.offset, value.IsConst()), components);
            }
        }
    }

    bool CanSerializeAngelScriptValue(const SR_UTILS_NS::Reflection::TypeInfo& info) {
        if (&info == SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::Reflection::Value>()) {
            return true;
        }
        if (info.IsArithmetic()) {
            return true;
        }

        if (info.fieldsCount > 0) {
            for (uint32_t i = 0; i < info.fieldsCount; ++i) {
                if (!CanSerializeAngelScriptValue(*info.pFields[i].pType)) {
                    return false;
                }
            }
            return true;
        }

        switch (info.kind) {
            case SR_UTILS_NS::Reflection::TypeKind::NativeHandle:
                return !info.detailedSize && CanSerializeAngelScriptValue(*info.pNext[0]);
            case SR_UTILS_NS::Reflection::TypeKind::ScriptObject:
            case SR_UTILS_NS::Reflection::TypeKind::ScriptHandle:
                return true;
            case SR_UTILS_NS::Reflection::TypeKind::Enum:
            case SR_UTILS_NS::Reflection::TypeKind::EntityRef:
            case SR_UTILS_NS::Reflection::TypeKind::ResourceRef:
            case SR_UTILS_NS::Reflection::TypeKind::String:
            case SR_UTILS_NS::Reflection::TypeKind::StringAtom:
            case SR_UTILS_NS::Reflection::TypeKind::Path:
                return true;
            case SR_UTILS_NS::Reflection::TypeKind::Object: {
                auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(info.name);
                return pMeta && pMeta->IsSameOrInherited("Serializable");
            }
            case SR_UTILS_NS::Reflection::TypeKind::Optional:
            case SR_UTILS_NS::Reflection::TypeKind::Vector:
            case SR_UTILS_NS::Reflection::TypeKind::Set:
            case SR_UTILS_NS::Reflection::TypeKind::FlatHashSet:
                return info.pNext[0] && CanSerializeAngelScriptValue(*info.pNext[0]);
            case SR_UTILS_NS::Reflection::TypeKind::Map:
            case SR_UTILS_NS::Reflection::TypeKind::FlatHashMap:
                return info.GetArgument(0) && info.GetArgument(1) &&
                    CanSerializeAngelScriptValue(*info.GetArgument(0)) && CanSerializeAngelScriptValue(*info.GetArgument(1));
            default:
                return false;
        }
    }

    void SaveAngelScriptValue(const SR_UTILS_NS::Reflection::Value& value, SR_UTILS_NS::ISerializer& serializer) {
        SR_TRACY_ZONE;
        AngelScriptObjectGraph graph;

        auto&& info = value.GetTypeInfo();
        if (&info == SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::Reflection::Value>()) {
            auto&& payload = *value.Cast<SR_UTILS_NS::Reflection::Value>();
            serializer.WriteString(payload ? payload.GetTypeInfo().name.ToStringView() : SR_UTILS_NS::StringView(),
                SR_UTILS_NS::SerializationId::Create("payloadType"));
            if (payload && CanSerializeAngelScriptValue(payload.GetTypeInfo())) {
                SaveAngelScriptValue(payload, serializer);
            }
            return;
        }
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            auto&& pObject = *static_cast<AngelScriptNativeObject* const*>(value.Data());
            if (pObject && pObject->IsAlive()) {
                SaveAngelScriptValue(pObject->value, serializer);
            }
            return;
        }
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle) {
            SaveAngelScriptObject(value, serializer);
            return;
        }

        if (AngelScriptSerializationHelpers::IsSerializableReference(info)) {
            auto&& pSerializable = dynamic_cast<SR_UTILS_NS::Serializable*>(value.GetSRClass());
            if (pSerializable) {
                pSerializable->Save(serializer);
            }
            return;
        }

        if (auto&& pOptional = value.GetOptionalBase()) {
            serializer.WriteBool(pOptional->HasValue(), SR_UTILS_NS::SerializationId::Create("hasValue"));
            if (pOptional->HasValue()) {
                SaveAngelScriptValue(pOptional->GetReflectionValue(), serializer);
            }
            return;
        }

        if (info.IsContainer()) {
            if (const auto array = value.AsArray()) {
                const auto size = array.Size();
                serializer.BeginArray(size, AngelScriptSerializationHelpers::itemsId);

                for (SR_UTILS_NS::SizeType i = 0; i < size; ++i) {
                    serializer.BeginItem(AngelScriptSerializationHelpers::itemId);
                    serializer.BeginObject(AngelScriptSerializationHelpers::keyId);
                    SaveAngelScriptValue(array.At(i).ToValue(), serializer);
                    serializer.EndObject();
                    serializer.EndItem();
                }

                serializer.EndArray();
                return;
            }

            const auto map = value.AsMap();
            serializer.BeginArray(map.Size(), AngelScriptSerializationHelpers::itemsId);

            map.ForEach([&serializer, &map](const SR_UTILS_NS::Reflection::ValueRef& key, const SR_UTILS_NS::Reflection::ValueRef& mapped) {
                serializer.BeginItem(AngelScriptSerializationHelpers::itemId);
                serializer.BeginObject(AngelScriptSerializationHelpers::keyId);
                SaveAngelScriptValue(key.ToValue(), serializer);
                serializer.EndObject();

                if (!map.IsSet()) {
                    serializer.BeginObject(AngelScriptSerializationHelpers::mappedId);
                    SaveAngelScriptValue(mapped.ToValue(), serializer);
                    serializer.EndObject();
                }

                serializer.EndItem();
            });

            serializer.EndArray();
            return;
        }

        if (info.fieldsCount > 0) {
            SR_UTILS_NS::Reflection::SerializeValue(value, serializer);
            return;
        }

        if (info.IsString()) {
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
                serializer.WriteString(value.Cast<SR_UTILS_NS::StringAtom>()->ToStringView(), AngelScriptSerializationHelpers::valueId);
            }
            else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Path) {
                serializer.WriteString(value.Cast<SR_UTILS_NS::Path>()->ToStringView(), AngelScriptSerializationHelpers::valueId);
            }
            else {
                serializer.WriteString(*value.Cast<SR_UTILS_NS::String>(), AngelScriptSerializationHelpers::valueId);
            }
            return;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(info.name);
            serializer.WriteInt(pReflector->ReadEnumValueFromPointerInternal(value.Data()), AngelScriptSerializationHelpers::valueId);
            return;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Bool) {
            serializer.WriteBool(*value.Cast<bool>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Float) {
            serializer.WriteFloat(*value.Cast<float_t>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Double) {
            serializer.WriteDouble(*value.Cast<double_t>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (value.IsSigned()) {
            const auto size = info.GetScalarSize();
            int64_t number = 0;

            if (size == 1) {
                number = *value.Cast<int8_t>();
            }
            else if (size == 2) {
                number = *value.Cast<int16_t>();
            }
            else if (size == 4) {
                number = *value.Cast<int32_t>();
            }
            else {
                number = *value.Cast<int64_t>();
            }

            serializer.WriteInt(number, AngelScriptSerializationHelpers::valueId);
        }
        else {
            uint64_t number = 0;
            memcpy(&number, value.Data(), info.GetScalarSize());
            serializer.WriteUInt(number, AngelScriptSerializationHelpers::valueId);
        }
    }

    bool LoadAngelScriptValue(SR_UTILS_NS::Reflection::Value& value, SR_UTILS_NS::IDeserializer& deserializer) {
        SR_TRACY_ZONE;
        AngelScriptObjectGraph graph;

        auto&& info = value.GetTypeInfo();
        if (&info == SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::Reflection::Value>()) {
            SR_UTILS_NS::String name;
            deserializer.ReadString(name, SR_UTILS_NS::SerializationId::Create("payloadType"));
            auto&& payload = *value.Cast<SR_UTILS_NS::Reflection::Value>();
            payload = {};
            if (name.empty()) {
                return true;
            }
            auto&& pType = SR_UTILS_NS::Reflection::FindTypeInfoByName(name);
            if (!pType || pType == &info || !CanSerializeAngelScriptValue(*pType)) {
                return false;
            }
            payload = SR_UTILS_NS::Reflection::Value::CreateDefault(pType);
            return payload && LoadAngelScriptValue(payload, deserializer);
        }
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            auto&& pObject = *static_cast<AngelScriptNativeObject**>(value.Data());
            return pObject && pObject->IsAlive() && LoadAngelScriptValue(pObject->value, deserializer);
        }
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle) {
            return LoadAngelScriptObject(value, deserializer);
        }

        if (AngelScriptSerializationHelpers::IsSerializableReference(info)) {
            auto&& pSerializable = dynamic_cast<SR_UTILS_NS::Serializable*>(value.GetSRClass());
            return pSerializable && pSerializable->Load(deserializer);
        }

        if (auto&& pOptional = value.GetOptionalBase()) {
            bool hasValue = false;
            deserializer.ReadBool(hasValue, SR_UTILS_NS::SerializationId::Create("hasValue"));
            pOptional->Reset();
            if (!hasValue) {
                return true;
            }
            auto element = SR_UTILS_NS::Reflection::Value::CreateDefault(info.pNext[0]);
            if (!element || !LoadAngelScriptValue(element, deserializer)) {
                return false;
            }
            pOptional->SetValue(element);
            return true;
        }

        if (info.IsContainer()) {
            const auto array = value.AsArray();
            const auto map = value.AsMap();
            const auto count = deserializer.BeginArray(AngelScriptSerializationHelpers::itemsId);
            array.Clear();
            map.Clear();
            if (count == 0) {
                return true;
            }
            array.Reserve(count);
            if (array) {
                if (info.pNext[0]->kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject) {
                    void* pObject = nullptr;
                    const SR_UTILS_NS::Reflection::ValueRef empty(info.pNext[0], &pObject, true);
                    for (uint32_t i = 0; i < count; ++i) {
                        if (!array.PushBack(empty)) {
                            deserializer.EndArray();
                            return false;
                        }
                    }
                }
                else {
                    array.Resize(count);
                }
            }
            bool success = true;
            auto&& pKeyType = info.GetArgument(0);

            for (uint32_t i = 0; i < count; ++i) {
                if (!deserializer.BeginItem(AngelScriptSerializationHelpers::itemId, i)) {
                    success = false;
                    break;
                }

                auto key = array ? array.At(i).ToValue() : SR_UTILS_NS::Reflection::Value::CreateDefault(pKeyType);

                if (deserializer.BeginObject(AngelScriptSerializationHelpers::keyId)) {
                    success &= LoadAngelScriptValue(key, deserializer);
                    deserializer.EndObject();
                }
                else {
                    success = false;
                }

                SR_UTILS_NS::Reflection::Value mapped;

                if (info.IsMapLike()) {
                    mapped = SR_UTILS_NS::Reflection::Value::CreateDefault(info.GetArgument(1));

                    if (deserializer.BeginObject(AngelScriptSerializationHelpers::mappedId)) {
                        success &= LoadAngelScriptValue(mapped, deserializer);
                        deserializer.EndObject();
                    }
                    else {
                        success = false;
                    }
                }

                if (success) {
                    if (!array) {
                        map.InsertOrAssign(key.AsRef(), mapped.AsRef());
                    }
                }

                deserializer.EndItem();
            }

            deserializer.EndArray();

            return success;
        }

        if (info.fieldsCount > 0) {
            if (deserializer.HasKey(SR_UTILS_NS::SerializationId::Create("fields"))) {
                return SR_UTILS_NS::Reflection::DeserializeValue(value, deserializer);
            }
            SR_UTILS_NS::Vector<SR_UTILS_NS::Reflection::ValueRef> components;
            AngelScriptSerializationHelpers::CollectLegacyComponents(value.AsRef(), components);
            const auto count = deserializer.BeginArray(AngelScriptSerializationHelpers::itemsId);
            bool success = count == components.size();

            for (uint32_t i = 0; i < count; ++i) {
                if (!deserializer.BeginItem(AngelScriptSerializationHelpers::itemId, i)) {
                    success = false;
                    break;
                }

                if (i < components.size()) {
                    auto component = components[i].ToValue();

                    success &= LoadAngelScriptValue(component, deserializer);
                }

                deserializer.EndItem();
            }

            if (count > 0) {
                deserializer.EndArray();
            }

            return success;
        }

        if (info.IsString()) {
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
                deserializer.ReadString(*value.Cast<SR_UTILS_NS::StringAtom>(), AngelScriptSerializationHelpers::valueId);
            }
            else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Path) {
                deserializer.ReadString(*value.Cast<SR_UTILS_NS::Path>(), AngelScriptSerializationHelpers::valueId);
            }
            else {
                deserializer.ReadString(*value.Cast<SR_UTILS_NS::String>(), AngelScriptSerializationHelpers::valueId);
            }

            return true;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            int64_t number = 0;
            deserializer.ReadInt(number, AngelScriptSerializationHelpers::valueId);
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(info.name);
            pReflector->WriteEnumValueToPointerInternal(value.Data(), number);

            return true;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Bool) {
            deserializer.ReadBool(*value.Cast<bool>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Float) {
            deserializer.ReadFloat(*value.Cast<float_t>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Double) {
            deserializer.ReadDouble(*value.Cast<double_t>(), AngelScriptSerializationHelpers::valueId);
        }
        else if (value.IsSigned()) {
            int64_t number = 0;
            deserializer.ReadInt(number, AngelScriptSerializationHelpers::valueId);
            memcpy(value.Data(), &number, info.GetScalarSize());
        }
        else {
            uint64_t number = 0;
            deserializer.ReadUInt(number, AngelScriptSerializationHelpers::valueId);
            memcpy(value.Data(), &number, info.GetScalarSize());
        }

        return true;
    }

    bool RegisterAngelScriptValueSerialization(AngelScriptBindings* pBindings, asIScriptEngine* pEngine) {
        if (pEngine->RegisterGlobalFunction("String SerializeScriptValue(const ?&in)",
                asFUNCTION(AngelScriptSerializationHelpers::Serialize), asCALL_GENERIC, pBindings) < 0 ||
            pEngine->RegisterGlobalFunction("bool DeserializeScriptValue(const String&in, ?&inout)",
                asFUNCTION(AngelScriptSerializationHelpers::Deserialize), asCALL_GENERIC, pBindings) < 0) {
            return false;
        }

        auto&& pSerializedValue = pBindings->FindType(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::SerializedValue>());
        if (!pSerializedValue) {
            SR_ERROR("RegisterAngelScriptValueSerialization() : SerializedValue is not registered in scripts!");
            return false;
        }

        /// Методы с "?" нельзя описать через @method, поэтому их добавляет скриптовая система
        return pEngine->RegisterObjectMethod(pSerializedValue->name.c_str(), "bool Store(const ?&in value)",
                asFUNCTION(AngelScriptSerializationHelpers::StoreSerializedValue), asCALL_GENERIC, pBindings) >= 0 &&
            pEngine->RegisterObjectMethod(pSerializedValue->name.c_str(), "bool Restore(?&out value) const",
                asFUNCTION(AngelScriptSerializationHelpers::RestoreSerializedValue), asCALL_GENERIC, pBindings) >= 0;
    }
}

#endif // SR_ENGINE_ANGELSCRIPT_SUPPORT
