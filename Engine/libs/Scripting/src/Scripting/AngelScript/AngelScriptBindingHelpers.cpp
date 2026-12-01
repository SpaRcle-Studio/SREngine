//
// Created by Codex on 13.11.2026.
//

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBindingHelpers.h>
#include <Scripting/AngelScript/AngelScriptBindings.h>
#include <Scripting/AngelScript/AngelScriptNativeStorage.h>
#include <Scripting/Base/ScriptSystem.h>

#include <Utils/TypeTraits/Factory.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Common/EnumReflector.h>
#include <Utils/Memory/Allocator.h>
#include <Utils/FileSystem/Path.h>
#include <Utils/Types/Optional.h>
#include <Utils/ECS/EntityRef.h>
#include <Utils/Resources/ResourceRef.h>
#include <Utils/Common/Singleton.h>
#include <Utils/Localization/Grapheme.h>

namespace SR_SCRIPTING_NS {
    namespace AngelScriptBindingHelpers {
        void Exception(const char* pMessage) {
            if (auto&& pContext = asGetActiveContext()) {
                pContext->SetException(pMessage);
            }
        }

        void RejectTemplate(asIScriptGeneric* pCall) {
            pCall->SetReturnByte(false);
        }

        void ValidateReference(asIScriptGeneric* pCall) {
            auto&& pBindings = static_cast<AngelScriptBindings*>(pCall->GetAuxiliary());
            auto&& pType = static_cast<asITypeInfo*>(pCall->GetArgAddress(0));
            *static_cast<bool*>(pCall->GetArgAddress(1)) = true;
            pCall->SetReturnByte(pBindings->ResolveContainerType(pType) != nullptr);
        }

        void ConstructReference(asIScriptGeneric* pCall) {
            auto&& pBindings = static_cast<AngelScriptBindings*>(pCall->GetAuxiliary());
            auto&& pType = pBindings->ResolveContainerType(static_cast<asITypeInfo*>(pCall->GetArgAddress(0)));
            if (!pType) {
                Exception("Unsupported reference target type");
                return;
            }
            pCall->SetReturnAddress(pBindings->Wrap(SR_UTILS_NS::Reflection::Value::CreateDefault(pType->pTypeInfo)));
        }

        bool Primitive(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            return info.IsArithmetic() || info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum;
        }

        bool ContainsScriptType(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            return info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptEnum ||
                (info.pNext[0] && ContainsScriptType(*info.pNext[0])) || (info.pNext[1] && ContainsScriptType(*info.pNext[1]));
        }

        bool ContainsRuntimeStorage(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            return ContainsScriptType(info) || info.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle || AngelScriptNativeStorage::IsPackedEnum(info) ||
                (info.pNext[0] && ContainsRuntimeStorage(*info.pNext[0])) || (info.pNext[1] && ContainsRuntimeStorage(*info.pNext[1]));
        }

        asQWORD MathScalarFlags(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            if (info.fieldsCount == 0) {
                return info.IsFloatingPoint() ? asOBJ_APP_CLASS_ALLFLOATS : asOBJ_APP_CLASS_ALLINTS;
            }
            asQWORD flags = 0;
            for (uint32_t i = 0; i < info.fieldsCount; ++i) {
                flags |= MathScalarFlags(*info.pFields[i].pType);
            }
            return flags;
        }

        SR_UTILS_NS::String PrimitiveName(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptEnum) {
                auto&& pType = static_cast<asITypeInfo*>(info.vtable.pRuntimeData);
                return SR_UTILS_NS::String(pType->GetEngine()->GetTypeDeclaration(pType->GetTypeId(), true));
            }
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Int32) {
                return "int";
            }

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::UInt32) {
                return "uint";
            }

            return SR_UTILS_NS::String(info.name.ToStringView());
        }

        SR_UTILS_NS::String StorageIdentifier(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            if (info.IsString() && info.kind != SR_UTILS_NS::Reflection::TypeKind::String) {
                return SR_UTILS_NS::String(info.name.ToStringView());
            }

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && info.pNext[0]) {
                return Identifier(*info.pNext[0]) + "@";
            }

            return Identifier(info);
        }

        bool HasBorrowedView(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringView) {
                return true;
            }

            return (info.pNext[0] && HasBorrowedView(*info.pNext[0])) || (info.pNext[1] && HasBorrowedView(*info.pNext[1]));
        }

        SR_UTILS_NS::String Identifier(const SR_UTILS_NS::Reflection::TypeInfo& info) {
            SR_TRACY_ZONE;
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
                return Identifier(*info.pNext[0]) + (info.detailedSize ? "@" : "");
            }
            if (AngelScriptNativeStorage::IsPackedEnum(info)) {
                return Identifier(*info.pNext[0]);
            }
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject || info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle) {
                auto&& pType = static_cast<asITypeInfo*>(info.vtable.pRuntimeData);
                return SR_UTILS_NS::String(info.detailedSize ? "const " : "") + pType->GetEngine()->GetTypeDeclaration(pType->GetTypeId(), true) +
                    (info.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle ? "@" : "");
            }
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
                return "Value";
            }
            if (Primitive(info)) {
                return PrimitiveName(info);
            }

            if (info.IsString()) {
                if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Path || info.kind == SR_UTILS_NS::Reflection::TypeKind::StringView) {
                    return SR_UTILS_NS::String(info.name.ToStringView());
                }
                return "String";
            }

            /// канонические имена математических типов совпадают с именами в скриптах: FVector3, IRect, FSize2, FColor
            if (info.IsMath() || info.kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
                return SR_UTILS_NS::String(info.name.ToStringView());
            }

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && info.pNext[0]) {
                return Identifier(*info.pNext[0]);
            }

            if (info.IsContainer() && info.GetArgument(0)) {
                const SR_UTILS_NS::String templateName(SR_UTILS_NS::Reflection::GetTypeKindTemplateName(info.kind).ToStringView());

                if (info.IsMapLike() && info.GetArgument(1)) {
                    return templateName + "<" + StorageIdentifier(*info.GetArgument(0)) + ", " + StorageIdentifier(*info.GetArgument(1)) + ">";
                }

                return templateName + "<" + StorageIdentifier(*info.GetArgument(0)) + ">";
            }

            SR_UTILS_NS::String result;
            SR_UTILS_NS::Reflection::SaveTypeInfo(result, &info);

            for (auto&& ch : result) {
                if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) {
                    ch = '_';
                }
            }

            return result;
        }

        const SR_UTILS_NS::Reflection::TypeInfo* GetPrimitiveTypeInfo(const int32_t typeId) {
            switch (typeId) {
                case asTYPEID_BOOL: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Bool);
                case asTYPEID_INT8: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Int8);
                case asTYPEID_INT16: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Int16);
                case asTYPEID_INT32: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Int32);
                case asTYPEID_INT64: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Int64);
                case asTYPEID_UINT8: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::UInt8);
                case asTYPEID_UINT16: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::UInt16);
                case asTYPEID_UINT32: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::UInt32);
                case asTYPEID_UINT64: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::UInt64);
                case asTYPEID_FLOAT: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Float);
                case asTYPEID_DOUBLE: return SR_UTILS_NS::Reflection::GetScalarTypeInfo(SR_UTILS_NS::Reflection::TypeKind::Double);
                default: return nullptr;
            }
        }

        bool ReadEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, const void* pScript, void* pNative) {
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(info.name);
            if (!pReflector) {
                return false;
            }

            if (info.vtable.lifecycle.size == sizeof(int64_t)) {
                memcpy(pNative, pScript, sizeof(int64_t));
                return true;
            }

            int32_t number = 0;
            memcpy(&number, pScript, sizeof(number));
            pReflector->WriteEnumValueToPointerInternal(pNative, number);
            return true;
        }

        bool WriteEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, const void* pNative, void* pScript) {
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(info.name);
            if (!pReflector) {
                return false;
            }

            if (info.vtable.lifecycle.size == sizeof(int64_t)) {
                memcpy(pScript, pNative, sizeof(int64_t));
                return true;
            }

            const auto number = static_cast<int32_t>(pReflector->ReadEnumValueFromPointerInternal(pNative));
            memcpy(pScript, &number, sizeof(number));
            return true;
        }

        void AddRef(asIScriptGeneric* pCall) {
            static_cast<AngelScriptNativeObject*>(pCall->GetObject())->AddRef();
        }

        void Release(asIScriptGeneric* pCall) {
            static_cast<AngelScriptNativeObject*>(pCall->GetObject())->Release();
        }

        SR_UTILS_NS::Reflection::Value ShareObject(SR_UTILS_NS::SRClass* pObject) {
            auto&& pRefObject = dynamic_cast<SR_HTYPES_NS::RefObjectBase*>(pObject);

            if (!pRefObject || !pRefObject->GetRefControlBlock()->IsAlive()) {
                return {};
            }

            auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(pObject->GetMeta()->GetFactoryName());

            if (!pMeta) {
                return {};
            }

            SR_UTILS_NS::Reflection::TypeInfoKey objectKey;
            objectKey.kind = SR_UTILS_NS::Reflection::TypeKind::Object;
            objectKey.name = pMeta->GetFactoryName();

            auto&& pPointerType = SR_UTILS_NS::Reflection::ResolveTemplateTypeInfo(SR_UTILS_NS::Reflection::TypeKind::SharedPtr,
                SR_UTILS_NS::Reflection::ResolveTypeInfo(objectKey));
            if (!pPointerType->IsResolved()) {
                return {};
            }

            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(pPointerType);
            auto&& destination = result.GetRefAccessor();

            if (!destination || !destination.AssignSRClass(pObject)) {
                return {};
            }

            return result;
        }

        void Construct(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            SR_UTILS_NS::Reflection::Value value;
            SR_UTILS_NS::SRClass* pAllocation = nullptr;

            if (pBinding->pOwner->pMeta) {
                pAllocation = SR_UTILS_NS::Factory::Instance().CreateBase(pBinding->pOwner->pMeta->GetFactoryName());

                if (pAllocation) {
                    if (dynamic_cast<SR_HTYPES_NS::RefObjectBase*>(pAllocation)) {
                        value = ShareObject(pAllocation);

                        if (value) {
                            pAllocation = nullptr;
                        }
                    }
                    else {
                        value = pBinding->pOwner->pMeta->Cast(SR_UTILS_NS::Reflection::Value::CreateRef(*pAllocation));
                    }
                }
            }
            else {
                value = SR_UTILS_NS::Reflection::Value::CreateDefault(pBinding->pOwner->pTypeInfo);
            }

            auto&& pObject = pBinding->pBindings->Wrap(std::move(value));

            if (pObject) {
                pObject->pAllocation = pAllocation;
            }
            else {
                if (auto&& pRefObject = dynamic_cast<SR_HTYPES_NS::RefObjectBase*>(pAllocation)) {
                    pRefObject->GetRefControlBlock()->DestroyObject();
                }
                else {
                    delete pAllocation;
                }
            }

            pCall->SetReturnAddress(pObject);
        }

        void ConstructValue(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            pBinding->pOwner->pTypeInfo->ConstructAt(pCall->GetObject());
        }

        void CopyConstructValue(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            pBinding->pOwner->pTypeInfo->CopyConstructAt(pCall->GetObject(), pCall->GetArgObject(0));
        }

        void DestructValue(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            pBinding->pOwner->pTypeInfo->DestructAt(pCall->GetObject());
        }

        void ConstructStringValue(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pSourceType = pBinding->pBindings->FindType(pCall->GetArgTypeId(0));
            SR_UTILS_NS::StringView text;
            switch (pSourceType->pTypeInfo->kind) {
                case SR_UTILS_NS::Reflection::TypeKind::String:
                    text = *static_cast<const SR_UTILS_NS::String*>(pCall->GetArgObject(0));
                    break;
                case SR_UTILS_NS::Reflection::TypeKind::Path:
                    text = static_cast<const SR_UTILS_NS::Path*>(pCall->GetArgObject(0))->ToStringView();
                    break;
                case SR_UTILS_NS::Reflection::TypeKind::StringView:
                    text = *static_cast<const SR_UTILS_NS::StringView*>(pCall->GetArgObject(0));
                    break;
                default:
                    Exception("Unsupported string conversion");
                    return;
            }

            switch (pBinding->pOwner->pTypeInfo->kind) {
                case SR_UTILS_NS::Reflection::TypeKind::String:
                    new(pCall->GetObject()) SR_UTILS_NS::String(text);
                    break;
                case SR_UTILS_NS::Reflection::TypeKind::Path:
                    new(pCall->GetObject()) SR_UTILS_NS::Path(text);
                    break;
                case SR_UTILS_NS::Reflection::TypeKind::StringView:
                    new(pCall->GetObject()) SR_UTILS_NS::StringView(text);
                    break;
                default:
                    Exception("Unsupported string conversion");
                    break;
            }
        }

        void ConvertToStringView(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            const SR_UTILS_NS::StringView text = pBinding->pOwner->pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Path ?
                static_cast<const SR_UTILS_NS::Path*>(pCall->GetObject())->ToStringView() :
                static_cast<const SR_UTILS_NS::String*>(pCall->GetObject())->ToStringView();
            new(pCall->GetAddressOfReturnLocation()) SR_UTILS_NS::StringView(text);
        }

        void AddPath(asIScriptGeneric* pCall) {
            auto&& pPath = static_cast<const SR_UTILS_NS::Path*>(pCall->GetObject());
            auto&& pSuffix = static_cast<const SR_UTILS_NS::String*>(pCall->GetArgObject(0));
            new(pCall->GetAddressOfReturnLocation()) SR_UTILS_NS::Path(pPath->ToStringRef() + *pSuffix);
        }

        void AssignValue(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            pBinding->pOwner->pTypeInfo->CopyAssign(pCall->GetObject(), pCall->GetArgObject(0));
            pCall->SetReturnAddress(pCall->GetObject());
        }

        void Assign(asIScriptGeneric* pCall) {
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            auto&& pOther = static_cast<AngelScriptNativeObject*>(pCall->GetArgObject(0));

            if (!pObject->IsAlive() || (pOther && !pOther->IsAlive())) {
                Exception("Engine object has been destroyed");
                return;
            }

            if (!pOther || !pObject->pBindings->CopyTo(pOther->value, pObject->value)) {
                Exception("Native value cannot be assigned");
            }

            pCall->SetReturnAddress(pObject);
        }

        void Cast(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());

            if (!pObject->GetObject()) {
                pCall->SetReturnAddress(nullptr);
                return;
            }

            auto value = pBinding->pOwner->pMeta->Cast(pObject->value);
            if (!value) {
                pCall->SetReturnAddress(nullptr);
                return;
            }
            pBinding->pBindings->Return(pCall, std::move(value), pObject);
        }

        void SingletonInstance(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pSingleton = SR_UTILS_NS::GetSingletonManager()->GetSingletonMeta(pBinding->singletonHash);

            if (!pSingleton) {
                Exception("Singleton instance is unavailable");
                return;
            }

            auto value = pBinding->pOwner->pMeta->Cast(SR_UTILS_NS::Reflection::Value::CreateRef(*pSingleton));
            pBinding->pBindings->Return(pCall, std::move(value));
        }

        void MathComponent(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = pBinding->pOwner->IsValue() ? nullptr : static_cast<AngelScriptNativeObject*>(pCall->GetObject());

            if (pObject && !pObject->IsAlive()) {
                Exception("Engine object has been destroyed");
                return;
            }

            auto&& pAddress = static_cast<char*>(pObject ? pObject->value.Data() : pCall->GetObject()) + pBinding->component;
            auto field = SR_UTILS_NS::Reflection::ValueRef(pBinding->pPropertyType, pAddress, pObject && pObject->value.IsConst()).ToValue();

            if (pCall->GetArgCount() == 0) {
                pBinding->pBindings->Return(pCall, std::move(field), pObject);
            }
            else {
                if (field.IsConst()) {
                    Exception("Cannot change a const mathematical object");

                    return;
                }

                auto source = pBinding->pBindings->Read(pCall, 0, *pBinding->pPropertyType);
                if (!source || !pBinding->pBindings->CopyTo(source, field)) {
                    Exception("Native field cannot be assigned");
                }
            }
        }

        void Invoke(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;

            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            auto&& pOwner = pObject->GetObject();

            if (!pOwner) {
                Exception("Engine object has been destroyed");
                return;
            }

            if (pObject->value.IsConst() && !pBinding->method.IsConst()) {
                Exception("Cannot invoke a mutable method on a const native view");
                return;
            }

            auto&& pFrame = pBinding->activeFrames < pBinding->frames.size() ?
                pBinding->frames[pBinding->activeFrames] : pBinding->AddFrame();

            ++pBinding->activeFrames;

            struct FrameScope {
                AngelScriptBindings::Call* pBinding = nullptr;
                AngelScriptBindings::Call::Frame* pFrame = nullptr;

                ~FrameScope() {
                    for (auto&& argument : pFrame->arguments) {
                        if (argument && !Primitive(argument.GetTypeInfo())) {
                            argument = {};
                        }
                    }
                    --pBinding->activeFrames;
                }
            };

            FrameScope scope {
                pBinding, pFrame
            };
            auto&& arguments = pFrame->arguments;
            auto&& pointers = pFrame->pointers;

            for (uint32_t i = 0; i < pBinding->method.GetParamsCount(); ++i) {
                auto&& param = pBinding->method.GetParam(i);
                if (pBinding->directArguments[i]) {
                    asDWORD flags = 0;
                    pCall->GetArgTypeId(i, &flags);
                    pointers[i] = (flags & asTM_INOUTREF) ? pCall->GetArgAddress(i) : pCall->GetAddressOfArg(i);
                    continue;
                }
                if (!pBinding->pBindings->ReadInto(pCall, i, *param.pTypeInfo, arguments[i])) {
                    Exception("Incompatible native argument");
                    return;
                }
                if (param.IsOutput() && arguments[i].IsConst()) {
                    Exception("Cannot pass a const native view as an output argument");
                    return;
                }
                if (param.isConst && param.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Value &&
                    arguments[i].GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Value) {
                    // Generated const Value& parameters receive the payload, without an extra reflection box.
                    auto payload = pBinding->pBindings->CopyValue(*arguments[i].Cast<SR_UTILS_NS::Reflection::Value>());
                    arguments[i] = std::move(payload);
                }
                pointers[i] = pBinding->method.GetArgumentData(arguments[i], i);
            }

            if (pBinding->directResult) {
                auto&& info = *pBinding->method.GetReturnType();
                auto&& pDestination = pCall->GetAddressOfReturnLocation();
                if (pBinding->method.IsReturnsReference()) {
                    const void* pSource = nullptr;
                    pBinding->method.InvokeRaw(*pOwner, pointers.data(), &pSource);
                    if (!pSource) {
                        Exception("Native method returned a null value reference");
                        return;
                    }
                    pCall->SetReturnAddress(const_cast<void*>(pSource));
                }
                else {
                    info.ConstructAt(pDestination);
                    pBinding->method.InvokeRaw(*pOwner, pointers.data(), pDestination);
                }
            }
            else if (pBinding->method.HasReturn()) {
                if (!pBinding->method.IsReturnsReference()) {
                    pFrame->result = pBinding->pResultPool->Acquire();
                    if (!pFrame->result) {
                        pFrame->result = SR_UTILS_NS::Reflection::Value::CreateDefault(pBinding->method.GetReturnType());
                    }
                    if (!pFrame->result) {
                        Exception("Native result storage cannot be created");
                        return;
                    }
                }
                pBinding->method.InvokeInto(*pOwner, pointers.data(), pFrame->result);
                auto result = Primitive(*pBinding->method.GetReturnType()) ? pFrame->result.Copy() : std::move(pFrame->result);
                if (pBinding->method.IsDontPack() && result && result.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
                    auto payload = result.IsRef() ?
                        *result.Cast<SR_UTILS_NS::Reflection::Value>() : std::move(*result.Cast<SR_UTILS_NS::Reflection::Value>());
                    result = std::move(payload);
                }
                if (pBinding->method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
                    if (result.GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Value) {
                        result = pBinding->pBindings->CopyValue(result);
                    }
                    else {
                        result = SR_UTILS_NS::Reflection::Value::Create(pBinding->pBindings->CopyValue(result));
                    }
                }
                pBinding->pBindings->Return(pCall, std::move(result), pObject);
            }
            else {
                pBinding->method.InvokeRaw(*pOwner, pointers.data(), nullptr);
            }

            for (uint32_t i = 0; i < arguments.size(); ++i) {
                if (pBinding->directArguments[i]) {
                    continue;
                }
                if (pBinding->method.IsOutputParam(i) && !Primitive(arguments[i].GetTypeInfo())) {
                    if (auto&& pType = pBinding->pBindings->FindType(pCall->GetArgTypeId(i)); pType && pType->IsValue()) {
                        auto destination = SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pCall->GetArgObject(i), false).ToValue();
                        if (!pBinding->pBindings->CopyTo(arguments[i], destination)) {
                            Exception("Cannot write back a native value argument");
                            return;
                        }
                        continue;
                    }
                    auto&& pArgument = static_cast<AngelScriptNativeObject*>(pCall->GetArgObject(i));
                    if (!pArgument || pArgument->value.IsConst() || !pBinding->pBindings->CopyTo(arguments[i], pArgument->value)) {
                        Exception("Cannot write back a native output argument");
                        return;
                    }
                }
                else if (pBinding->method.IsOutputParam(i)) {
                    if (arguments[i].GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Enum) {
                        if (!WriteEnum(arguments[i].GetTypeInfo(), arguments[i].Data(), pCall->GetArgAddress(i))) {
                            Exception("Unregistered engine enum");
                            return;
                        }
                        continue;
                    }

                    memcpy(pCall->GetArgAddress(i), arguments[i].Data(), arguments[i].GetTypeInfo().GetScalarSize());
                }
            }
        }

        void GetProperty(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            auto&& pOwner = pObject->GetObject();

            if (!pOwner) {
                Exception("Engine object has been destroyed");
                return;
            }

            if (pBinding->propertyReference) {
                if (pObject->value.IsConst() && !pBinding->property.IsReadOnly() && !pBinding->property.IsReturnsConstReference() && !pCall->GetFunction()->IsReadOnly()) {
                    Exception("Cannot expose a mutable field of a const native view");
                    return;
                }
                if (pBinding->property.GetByteOffset() != INT32_MIN) {
                    pCall->SetReturnAddress(static_cast<char*>(static_cast<void*>(pOwner)) + pBinding->property.GetByteOffset());
                }
                else {
                    const auto reference = pBinding->property.GetRef(pOwner);
                    if (!reference) {
                        Exception("Native property did not return a reference");
                        return;
                    }
                    pCall->SetReturnAddress(reference.Data());
                }
                return;
            }
            auto reference = pBinding->property.GetRef(pOwner);
            pBinding->pBindings->Return(pCall, reference ? reference.ToValue() : pBinding->property.Get(pOwner), pObject);
        }

        void SetProperty(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            auto&& pOwner = pObject->GetObject();

            if (!pOwner) {
                Exception("Engine object has been destroyed");
                return;
            }

            if (pObject->value.IsConst()) {
                Exception("Cannot modify a const native view");
                return;
            }

            auto value = pBinding->pBindings->Read(pCall, 0, *pBinding->pPropertyType);

            if (!value) {
                Exception("Incompatible native property");
                return;
            }

            pBinding->property.Set(pOwner, value);
            pBinding->property.OnChanged(pOwner);
        }

        void Wrapper(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());
            auto&& pBindings = pObject->pBindings;
            const auto operation = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary())->operation;

            if (!pObject->IsAlive()) {
                Exception("Engine object has been destroyed");
                return;
            }

            auto&& value = pObject->value;
            const bool dynamic = value.GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Value;
            if (value.IsConst() && operation != AngelScriptBindings::Operation::Get && operation != AngelScriptBindings::Operation::HasValue) {
                Exception("Cannot modify a const native view");
                return;
            }

            if (dynamic) {
                auto&& payload = *value.Cast<SR_UTILS_NS::Reflection::Value>();
                if (operation == AngelScriptBindings::Operation::HasValue) {
                    pCall->SetReturnByte(static_cast<bool>(payload));
                    return;
                }
                if (operation == AngelScriptBindings::Operation::Reset) {
                    payload = {};
                    return;
                }

                const auto id = pCall->GetArgTypeId(0);
                auto&& pAddress = pCall->GetArgAddress(0);
                if (operation == AngelScriptBindings::Operation::Set) {
                    if (id & asTYPEID_SCRIPTOBJECT) {
                        Exception("Script objects cannot be stored in a native Value");
                        return;
                    }
                    if (id & asTYPEID_MASK_OBJECT) {
                        if (auto&& pType = pBindings->FindType(id); pType && pType->IsValue()) {
                            if (ContainsScriptType(*pType->pTypeInfo)) {
                                Exception("Script object containers cannot be stored in a native Value");
                                return;
                            }
                            const auto source = SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pAddress, false).ToValue();
                            auto&& pNativeType = AngelScriptNativeStorage::NativeType(*pType->pTypeInfo);
                            payload = SR_UTILS_NS::Reflection::Value::CreateDefault(pNativeType);
                            if (!payload || !pBindings->CopyTo(source, payload)) {
                                payload = {};
                                Exception("Native Value cannot own this script storage type");
                            }
                            return;
                        }
                        auto&& pNative = (id & asTYPEID_OBJHANDLE) ? *static_cast<AngelScriptNativeObject**>(pAddress) : static_cast<AngelScriptNativeObject*>(pAddress);
                        if (!pNative || !pNative->IsAlive()) {
                            payload = {};
                            return;
                        }
                        payload = pBindings->CopyValue(pNative->value);
                        if (!payload) {
                            Exception("Native value cannot be copied");
                        }
                    }
                    else {
                        const SR_UTILS_NS::Reflection::TypeInfo* pInfo = nullptr;
                        if (auto&& pType = pBindings->FindType(id)) {
                            pInfo = pType->pTypeInfo;
                        }
                        else {
                            pInfo = GetPrimitiveTypeInfo(id);
                        }
                        if (!pInfo || !pInfo->IsResolved()) {
                            Exception("Unsupported native Value type");
                            return;
                        }
                        payload = pBindings->Read(pCall, 0, *pInfo);
                    }
                    return;
                }

                pCall->SetReturnByte(false);
                if (!payload || (id & asTYPEID_SCRIPTOBJECT)) {
                    return;
                }
                if (id & asTYPEID_MASK_OBJECT) {
                    auto&& pType = pBindings->FindType(id);
                    if (!pType) {
                        return;
                    }
                    if (pType->IsValue()) {
                        auto destination = SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pAddress, false).ToValue();
                        pCall->SetReturnByte(pBindings->CopyTo(payload, destination));
                        return;
                    }
                    SR_UTILS_NS::Reflection::Value destination;
                    if (payload.IsSharedPtr() && pType->pMeta) {
                        destination = pType->pMeta->Cast(payload);
                    }
                    else {
                        destination = SR_UTILS_NS::Reflection::Value::CreateDefault(pType->pTypeInfo);
                        if (!pBindings->CopyTo(payload, destination)) {
                            return;
                        }
                    }
                    if (!destination) {
                        return;
                    }
                    if (id & asTYPEID_OBJHANDLE) {
                        auto&& pTarget = static_cast<AngelScriptNativeObject**>(pAddress);
                        auto&& pReplacement = pBindings->Wrap(std::move(destination));
                        if (*pTarget) {
                            (*pTarget)->Release();
                        }
                        *pTarget = pReplacement;
                    }
                    else if (!pBindings->CopyTo(destination, static_cast<AngelScriptNativeObject*>(pAddress)->value)) {
                        return;
                    }
                }
                else {
                    const auto declaration = pBindings->Declaration(payload.GetTypeInfo());
                    if (!Primitive(payload.GetTypeInfo()) || pCall->GetEngine()->GetTypeIdByDecl(declaration.c_str()) != id) {
                        return;
                    }
                    if (payload.GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Enum) {
                        if (!WriteEnum(payload.GetTypeInfo(), payload.Data(), pAddress)) {
                            return;
                        }
                    }
                    else {
                        memcpy(pAddress, payload.Data(), payload.SizeOf());
                    }
                }
                pCall->SetReturnByte(true);
                return;
            }

            if (auto&& pOptional = value.GetOptionalBase()) {
                if (operation == AngelScriptBindings::Operation::HasValue) {
                    pCall->SetReturnByte(pOptional->HasValue());
                }
                else if (operation == AngelScriptBindings::Operation::Reset) {
                    pOptional->Reset();
                }
                else if (operation == AngelScriptBindings::Operation::Get) {
                    if (!pOptional->HasValue()) {
                        Exception("Optional has no value");
                        return;
                    }
                    pBindings->Return(pCall, pOptional->GetReflectionValue());
                }
                else {
                    auto source = pBindings->Read(pCall, 0, *value.GetTypeInfo().pNext[0]);
                    if (!source) {
                        Exception("Invalid Optional value");
                        return;
                    }
                    pOptional->SetValue(source);
                }
                return;
            }

            auto&& pEntity = dynamic_cast<SR_UTILS_NS::EntityRefBase*>(value.GetSRClass());
            auto&& pResource = dynamic_cast<SR_UTILS_NS::ResourceRefBase*>(value.GetSRClass());
            if (operation == AngelScriptBindings::Operation::HasValue) {
                pCall->SetReturnByte(pEntity ? pEntity->GetEntity().Valid() : pResource->IsValid());
            }
            else if (operation == AngelScriptBindings::Operation::Reset) {
                if (pEntity) {
                    pEntity->SetEntityId(SR_ID_INVALID);
                }
                else {
                    pResource->ResetResource();
                }
            }
            else if (operation == AngelScriptBindings::Operation::ForceLoad) {
                if (pResource) {
                    pResource->ForceLoad();
                }
            }
            else if (operation == AngelScriptBindings::Operation::SetId) {
                if (pEntity) {
                    pEntity->SetEntityId(pCall->GetArgQWord(0));
                }
                else {
                    auto&& pText = static_cast<SR_UTILS_NS::String*>(pCall->GetArgObject(0));
                    if (!pText) {
                        Exception("Invalid resource identifier");
                        return;
                    }
                    pResource->SetResource(*pText);
                }
            }
            else {
                auto target = pEntity ? ShareObject(pEntity->GetEntity().Get()) : ShareObject(const_cast<SR_UTILS_NS::IResource*>(pResource->GetResourceBase().Get()));
                if (!target) {
                    pCall->SetReturnAddress(nullptr);
                    return;
                }
                auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(value.GetTypeInfo().pNext[0]->name);
                pBindings->Return(pCall, pMeta->Cast(target));
            }
        }

        void Container(asIScriptGeneric* pCall) {
            SR_TRACY_ZONE;

            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            auto&& pObject = static_cast<AngelScriptNativeObject*>(pCall->GetObject());

            if (!pObject->IsAlive()) {
                Exception("Engine object has been destroyed");
                return;
            }

            auto&& value = pObject->value;
            const auto operation = pBinding->operation;
            const bool readOnly = operation == AngelScriptBindings::Operation::Size ||
                operation == AngelScriptBindings::Operation::Contains ||
                operation == AngelScriptBindings::Operation::At;

            if (value.IsConst() && !readOnly) {
                Exception("Cannot modify a const container");
                return;
            }

            if (const auto array = value.AsArray()) {
                if (operation == AngelScriptBindings::Operation::Size) {
                    pCall->SetReturnDWord(static_cast<asDWORD>(array.Size()));
                    return;
                }

                if (operation == AngelScriptBindings::Operation::Clear) {
                    array.Clear();
                    return;
                }

                if (operation == AngelScriptBindings::Operation::Resize) {
                    array.Resize(pCall->GetArgDWord(0));
                    return;
                }

                auto&& pElement = array.GetElementType();

                if (operation == AngelScriptBindings::Operation::PushBack) {
                    auto source = pBinding->pBindings->Read(pCall, 0, *pElement);
                    if (!source) {
                        Exception("Invalid vector element");
                        return;
                    }

                    array.PushBack(source.AsRef());
                    return;
                }

                const auto index = pCall->GetArgDWord(0);

                if (index >= array.Size()) {
                    Exception("Vector index out of range");
                    return;
                }

                if (operation == AngelScriptBindings::Operation::At) {
                    // Return a copy: no script handle may retain a reference invalidated by resize/erase.
                    pBinding->pBindings->Return(pCall, pBinding->pBindings->CopyValue(array.At(index).ToValue()));
                    return;
                }

                if (operation == AngelScriptBindings::Operation::Set) {
                    auto destination = array.At(index).ToValue();
                    auto source = pBinding->pBindings->Read(pCall, 1, *pElement);

                    if (!source || !pBinding->pBindings->CopyTo(source, destination)) {
                        Exception("Invalid vector element");
                    }
                }
                return;
            }

            const auto map = value.AsMap();
            if (!map) {
                Exception("Unsupported container");
                return;
            }

            if (operation == AngelScriptBindings::Operation::Size) {
                pCall->SetReturnDWord(static_cast<asDWORD>(map.Size()));
                return;
            }

            if (operation == AngelScriptBindings::Operation::Clear) {
                map.Clear();
                return;
            }

            auto key = pBinding->pBindings->Read(pCall, 0, *map.GetKeyType());

            if (!key) {
                Exception("Invalid container key");
                return;
            }

            if (operation == AngelScriptBindings::Operation::Contains) {
                pCall->SetReturnByte(map.Contains(key.AsRef()));
                return;
            }

            if (operation == AngelScriptBindings::Operation::Erase) {
                map.Erase(key.AsRef());
                return;
            }

            if (operation == AngelScriptBindings::Operation::At) {
                const auto found = map.Find(key.AsRef());
                if (!found) {
                    Exception("Map key not found");
                    return;
                }

                pBinding->pBindings->Return(pCall, pBinding->pBindings->CopyValue(found.ToValue()));
                return;
            }

            if (map.IsSet()) {
                map.InsertOrAssign(key.AsRef(), SR_UTILS_NS::Reflection::ValueRef());
                return;
            }

            auto source = pBinding->pBindings->Read(pCall, 1, *map.GetValueType());
            if (!source) {
                Exception("Invalid map value");
                return;
            }

            const bool isNewKey = !map.Contains(key.AsRef());
            auto destination = map.FindOrAdd(key.AsRef()).ToValue();
            if (!pBinding->pBindings->CopyTo(source, destination)) {
                if (isNewKey) {
                    map.Erase(key.AsRef());
                }
                Exception("Map value is not assignable");
            }
        }

        void StringOperation(asIScriptGeneric* pCall) {
            auto&& pBinding = static_cast<AngelScriptBindings::Call*>(pCall->GetAuxiliary());
            const SR_UTILS_NS::StringView text = pBinding->pOwner->pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::String ?
                static_cast<const SR_UTILS_NS::String*>(pCall->GetObject())->ToStringView() :
                *static_cast<const SR_UTILS_NS::StringView*>(pCall->GetObject());
            const auto operation = pBinding->operation;

            if (operation == AngelScriptBindings::Operation::Size) {
                pCall->SetReturnDWord(static_cast<asDWORD>(text.size()));
                return;
            }

            if (operation == AngelScriptBindings::Operation::Empty) {
                pCall->SetReturnByte(text.empty());
                return;
            }

            if (operation == AngelScriptBindings::Operation::ByteAt || operation == AngelScriptBindings::Operation::Index) {
                const auto index = pCall->GetArgDWord(0);
                if (index >= text.size()) {
                    Exception("String byte index out of bounds");
                    return;
                }
                pCall->SetReturnDWord(static_cast<uint8_t>(text[index]));
                return;
            }

            if (operation == AngelScriptBindings::Operation::Substring) {
                const auto begin = pCall->GetArgDWord(0);
                const auto requestedCount = pCall->GetArgDWord(1);
                if (begin > text.size()) {
                    Exception("String byte range out of bounds");
                    return;
                }
                const auto count = requestedCount == UINT32_MAX ? text.size() - begin : requestedCount;
                if (count > text.size() - begin) {
                    Exception("String byte range out of bounds");
                    return;
                }
                new (pCall->GetAddressOfReturnLocation()) SR_UTILS_NS::String(text.substr(begin, count));
                return;
            }

            if (operation == AngelScriptBindings::Operation::GraphemeCount) {
                /// буфер переиспользуется: graphemeCount вызывается из покадровых скриптов
                static thread_local SR_UTILS_NS::Vector<SR_UTILS_NS::Localization::GraphemeCodepoint> codepoints;
                uint32_t count = 0;
                if (!SR_UTILS_NS::Localization::DecodeGraphemes(text, codepoints, count)) {
                    Exception("Invalid UTF-8 string");
                    return;
                }
                pCall->SetReturnDWord(count);
                return;
            }

            auto&& pArgument = pCall->GetArgObject(0);
            if (!pArgument) {
                Exception("Null or invalid string");
                return;
            }

            auto&& pArgumentType = pBinding->pBindings->FindType(pCall->GetArgTypeId(0));
            const SR_UTILS_NS::StringView rhs = pArgumentType->pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::String ?
                static_cast<const SR_UTILS_NS::String*>(pArgument)->ToStringView() :
                *static_cast<const SR_UTILS_NS::StringView*>(pArgument);

            switch (operation) {
                case AngelScriptBindings::Operation::Equals:
                    pCall->SetReturnByte(text == rhs);
                    break;
                case AngelScriptBindings::Operation::Add:
                    new (pCall->GetAddressOfReturnLocation()) SR_UTILS_NS::String(SR_UTILS_NS::String(text) + rhs);
                    break;
                case AngelScriptBindings::Operation::StartsWith:
                    pCall->SetReturnByte(text.starts_with(rhs));
                    break;
                case AngelScriptBindings::Operation::EndsWith:
                    pCall->SetReturnByte(rhs.empty() || text.ends_with(rhs));
                    break;
                case AngelScriptBindings::Operation::Contains:
                    pCall->SetReturnByte(text.contains(rhs));
                    break;
                case AngelScriptBindings::Operation::Compare:
                    pCall->SetReturnDWord(static_cast<asDWORD>(text < rhs ? -1 : (text > rhs ? 1 : 0)));
                    break;
                case AngelScriptBindings::Operation::Find:
                case AngelScriptBindings::Operation::FindLastOf: {
                    const auto begin = pCall->GetArgDWord(1);
                    const auto position = operation == AngelScriptBindings::Operation::Find ? text.find(rhs, begin) :
                        text.find_last_of(rhs, begin == UINT32_MAX ? SR_UTILS_NS::StringView::npos : begin);
                    pCall->SetReturnQWord(position == SR_UTILS_NS::StringView::npos ? static_cast<asQWORD>(-1) : static_cast<asQWORD>(position));
                    break;
                }
                default:
                    Exception("Unsupported string operation");
                    break;
            }
        }
    }
}

#endif
