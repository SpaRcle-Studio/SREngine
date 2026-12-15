//
// Created by Codex on 13.11.2026.
//

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBindings.h>
#include <Scripting/AngelScript/AngelScriptBindingHelpers.h>
#include <Scripting/AngelScript/AngelScriptVectorBindings.h>
#include <Scripting/AngelScript/AngelScriptMapBindings.h>
#include <Scripting/AngelScript/AngelScriptTypeReflection.h>
#include <Scripting/AngelScript/AngelScriptNativeStorage.h>
#include <Scripting/AngelScript/AngelScriptValueSerialization.h>
#include <Scripting/AngelScript/AngelScriptCoroutine.h>
#include <Scripting/AngelScript/AngelScriptNativeApiBindings.h>
#include <Scripting/Base/ScriptSystem.h>

#include <Utils/TypeTraits/Factory.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Common/EnumReflector.h>
#include <Utils/Memory/Allocator.h>
#include <Utils/Math/Size.h>
#include <Utils/FileSystem/Path.h>
#include <Utils/Types/UnicodeString.h>
#include <Utils/Types/MapCore.h>
#include <Utils/Localization/UTF.h>
#include <Utils/Common/Singleton.h>
#include <Utils/ECS/IComponentable.h>

namespace SR_SCRIPTING_NS {
    namespace AngelScriptBindingState {
        std::atomic<uint64_t> storageSequence = 1;
    }
    AngelScriptNativeObject::AngelScriptNativeObject(AngelScriptBindings* pBind)
        : pBindings(pBind)
    { }

    AngelScriptNativeObject::~AngelScriptNativeObject() {
        SRAssert(!pAllocation);
        SRAssert(references == 0);
    }

    void AngelScriptNativeObject::AddRef() {
        ++references;
    }

    void AngelScriptNativeObject::Release() {
        if (--references == 0) {
            SR_TRACY_ZONE;
            if (pBindings) {
                pBindings->Forget(this);
            }

            value = {};
            /// objects with a control block may live in a pool, only the block knows how to free them
            if (auto&& pRefObject = dynamic_cast<SR_HTYPES_NS::RefObjectBase*>(pAllocation)) {
                pRefObject->GetRefControlBlock()->DestroyObject();
            }
            else {
                delete pAllocation;
            }
            pAllocation = nullptr;

            pSharedControl = nullptr;
            pIdentity = nullptr;

            if (pAnchor) {
                pAnchor->Release();
                pAnchor = nullptr;
            }
        }
    }

    bool AngelScriptNativeObject::IsAlive() const {
        if (pAnchor && !pAnchor->IsAlive()) {
            return false;
        }
        if (auto&& accessor = value.GetRefAccessor(); accessor && !accessor.Valid()) {
            return false;
        }
        return true;
    }

    SR_UTILS_NS::SRClass* AngelScriptNativeObject::GetObject() const {
        if (!IsAlive()) {
            return nullptr;
        }
        return value.GetSRClass();
    }

    AngelScriptBindings::Call::~Call() {
        for (auto&& pFrame : frames) {
            pFrame->~Frame();
        }
        if (pResultPool) {
            pResultPool->ReleaseOwner();
        }
    }

    AngelScriptBindings::Call::Frame* AngelScriptBindings::Call::AddFrame() {
        SR_TRACY_ZONE;
        auto&& pAllocator = frames.GetAllocator();
        auto&& pFrame = static_cast<Frame*>(pAllocator->Allocate(sizeof(Frame), alignof(Frame)));
        new(pFrame) Frame(pAllocator);
        pFrame->arguments.reserve(method.GetParamsCount());
        pFrame->pointers.reserve(method.GetParamsCount());
        for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
            auto&& pTypeInfo = method.GetParam(i).pTypeInfo;
            pFrame->arguments.emplace_back(AngelScriptBindingHelpers::Primitive(*pTypeInfo) ?
                SR_UTILS_NS::Reflection::Value::CreateDefault(pTypeInfo) : SR_UTILS_NS::Reflection::Value());
            pFrame->pointers.emplace_back(nullptr);
        }
        if (method.HasReturn() && !directResult && !method.IsReturnsReference() && !pResultPool) {
            /// при исчерпании пула Invoke создаёт результат в куче
            pResultPool = new SR_UTILS_NS::Reflection::ValuePool(method.GetReturnType(), 16);
        }

        frames.emplace_back(pFrame);
        return pFrame;
    }

    AngelScriptBindings::AngelScriptBindings(asIScriptEngine* pEngine)
        : m_pEngine(pEngine)
    {
        m_storageId = AngelScriptBindingState::storageSequence.fetch_add(1, std::memory_order_relaxed);
        m_types.reserve(2048);
        m_calls.reserve(2048);

        m_nativeObjectPoolAllocator = new SR_UTILS_NS::MonotonicAllocator(1000 * sizeof(AngelScriptNativeObject));
        m_freeNativeObjectPool.reserve(1000);
        m_allocatedNativeObjectPool.reserve(1000);
    }

    AngelScriptBindings::~AngelScriptBindings() {
        SR_TRACY_ZONE;
        for (auto&& pNative : m_allocatedNativeObjectPool) {
            pNative->~AngelScriptNativeObject();
        }
        m_freeNativeObjectPool.clear();
        m_nativeObjectPoolAllocator.Reset();
        SR_UTILS_NS::Reflection::UnregisterModuleTypes(this);
        for (auto&& pCall : m_calls) {
            pCall->~Call();
        }
        for (auto&& pType : m_types) {
            pType->~Type();
        }
        m_pCallsAllocator.Reset();
        m_pTypesAllocator.Reset();
    }

    bool AngelScriptBindings::Check(int32_t result, SR_UTILS_NS::StringView declaration) const {
        if (result >= 0) {
            return true;
        }

        SR_ERROR("AngelScriptBindings::Check() : AngelScript registration failed ({}): {}", result, declaration);
        return false;
    }

    AngelScriptBindings::Call* AngelScriptBindings::AllocateCall(Type* pOwner) {
        auto&& pBinding = static_cast<Call*>(m_pCallsAllocator->Allocate(sizeof(Call), alignof(Call)));
        new(pBinding) Call(m_pCallsAllocator.Get());

        pBinding->pBindings = this;
        pBinding->pOwner = pOwner;
        m_calls.emplace_back(pBinding);

        return pBinding;
    }

    bool AngelScriptBindings::IsNativeContainer(const SR_UTILS_NS::Reflection::TypeInfo& info) {
        const bool container = info.kind == SR_UTILS_NS::Reflection::TypeKind::Vector ||
            info.kind == SR_UTILS_NS::Reflection::TypeKind::Map ||
            info.kind == SR_UTILS_NS::Reflection::TypeKind::Set;

        return container && AngelScriptNativeStorage::Resolve(this, info) == &info;
    }

    bool AngelScriptBindings::HasScriptLayout(const SR_UTILS_NS::Reflection::TypeInfo& info) {
        return info.IsArithmetic() || info.IsMath() || info.kind == SR_UTILS_NS::Reflection::TypeKind::String || IsNativeContainer(info);
    }

    bool AngelScriptBindings::IsDirectCall(const Call& binding) const {
        auto&& method = binding.method;
        if (method.GetParamsCount() > AngelScriptBindingHelpers::DirectCallMaxParams) {
            return false;
        }

        for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
            if (binding.directArguments[i]) {
                continue;
            }

            auto&& param = method.GetParam(i);
            if (param.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                continue;
            }

            /// StringAtom в скрипте - String, обратно в выходной параметр его не записать
            if (param.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom && !param.IsOutput()) {
                auto&& pType = FindType(*param.pTypeInfo);
                if (pType && pType->pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::String) {
                    continue;
                }
            }

            return false;
        }

        if (!method.HasReturn() || binding.directResult) {
            return true;
        }

        return !method.IsReturnsReference() && AngelScriptBindingHelpers::Primitive(*method.GetReturnType());
    }

    AngelScriptBindings::Operation AngelScriptBindings::ParseOperation(SR_UTILS_NS::StringView declaration) {
        const auto end = declaration.find('(');
        if (end == SR_UTILS_NS::StringView::npos) {
            return Operation::Unknown;
        }

        SR_UTILS_NS::SizeType begin = end;
        while (begin > 0 && declaration[begin - 1] != ' ') {
            --begin;
        }

        const auto name = declaration.substr(begin, end - begin);

        struct OperationName {
            SR_UTILS_NS::StringView name;
            Operation operation = Operation::Unknown;
        };

        static const OperationName operations[] = {
            { "size", Operation::Size }, { "clear", Operation::Clear }, { "at", Operation::At }, { "set", Operation::Set },
            { "pushBack", Operation::PushBack }, { "resize", Operation::Resize }, { "reserve", Operation::Reserve },
            { "contains", Operation::Contains }, { "erase", Operation::Erase }, { "insert", Operation::Insert },
            { "opIndex", Operation::Index },
            { "hasValue", Operation::HasValue }, { "reset", Operation::Reset }, { "get", Operation::Get },
            { "setId", Operation::SetId }, { "ForceLoad", Operation::ForceLoad },
        };

        for (auto&& entry : operations) {
            if (entry.name == name) {
                return entry.operation;
            }
        }

        return Operation::Unknown;
    }

    bool AngelScriptBindings::RegisterOperation(const char* pType, const char* pDeclaration, asGENFUNC_t function, Type* pOwner) {
        auto&& pBinding = AllocateCall(pOwner);
        pBinding->operation = ParseOperation(pDeclaration);

        if (pBinding->operation == Operation::Unknown) {
            SR_ERROR("AngelScriptBindings::RegisterOperation() : unknown operation: {}", pDeclaration);
            return false;
        }

        return Check(m_pEngine->RegisterObjectMethod(pType, pDeclaration, asFUNCTION(function), asCALL_GENERIC, pBinding), pDeclaration);
    }

    AngelScriptBindings::Type* AngelScriptBindings::FindType(const SR_UTILS_NS::Reflection::TypeInfo& info) const {
        SR_TRACY_ZONE;

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && info.pNext[0]) {
            return FindType(*info.pNext[0]);
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom || info.kind == SR_UTILS_NS::Reflection::TypeKind::UnicodeString) {
            return FindType(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::String>());
        }
        const auto found = m_typesByInfo.find(&info);
        return found != m_typesByInfo.end() ? found->second : nullptr;
    }

    AngelScriptBindings::Type* AngelScriptBindings::FindType(int32_t typeId) const {
        const auto found = m_typesById.find(typeId & ~(asTYPEID_OBJHANDLE | asTYPEID_HANDLETOCONST));
        return found != m_typesById.end() ? found->second : nullptr;
    }

    void AngelScriptBindings::ForgetType(int32_t typeId) {
        if (auto&& pType = FindType(typeId)) {
            pType->scriptTypeId = 0;
        }
        m_typesById.erase(typeId);
    }

    SR_UTILS_NS::String AngelScriptBindings::Declaration(const SR_UTILS_NS::Reflection::TypeInfo& info) const {
        SR_TRACY_ZONE;
        if (AngelScriptBindingHelpers::Primitive(info)) {
            return info.IsArithmetic() || FindType(info) ?
                AngelScriptBindingHelpers::PrimitiveName(info) : SR_UTILS_NS::String();
        }

        auto&& pType = FindType(info);
        return pType ? pType->name + (pType->IsValue() ? "" : "@") : SR_UTILS_NS::String();
    }

    SR_UTILS_NS::String AngelScriptBindings::Argument(const SR_UTILS_NS::Reflection::TypeInfo& info) const {
        SR_TRACY_ZONE;
        auto declaration = Declaration(info);
        if (declaration.empty() || AngelScriptBindingHelpers::Primitive(info)) {
            return std::move(declaration);
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr) {
            return declaration + "+";
        }

        auto&& pType = FindType(info);
        return pType ? "const " + pType->name + " &in" : SR_UTILS_NS::String();
    }

    AngelScriptBindings::Type* AngelScriptBindings::Collect(const SR_UTILS_NS::Reflection::TypeInfo& info) {
        SR_TRACY_ZONE;

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Unknown) {
            return nullptr;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr) {
            return info.pNext[0] ? Collect(*info.pNext[0]) : nullptr;
        }

        if (auto&& pFound = FindType(info)) {
            return pFound;
        }

        auto&& infoIdentifier = AngelScriptBindingHelpers::Identifier(info);
        for (auto&& pExisting : m_types) {
            if (pExisting->name == infoIdentifier && !AngelScriptBindingHelpers::ContainsRuntimeStorage(info)) {
                SR_ERROR("AngelScriptBindings::Collect() : AngelScript: reflected types have the same script name: {}", pExisting->name);
                m_hasNameConflicts = true;
                return nullptr;
            }
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(info.name);
            if (!pReflector) {
                return nullptr;
            }

            for (auto&& name : pReflector->GetNamesInternal()) {
                const auto number = pReflector->FromStringInternal(name);
                if (!number || (info.vtable.lifecycle.size <= sizeof(int32_t) && (*number < INT32_MIN || *number > UINT32_MAX))) {
                    return nullptr;
                }
            }
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom || info.kind == SR_UTILS_NS::Reflection::TypeKind::UnicodeString) {
            return Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::String>());
        }

        /// Pair в скриптах не поддерживается
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Pair) {
            return nullptr;
        }

        if (info.IsContainer()) {
            if (AngelScriptBindingHelpers::HasBorrowedView(info)) {
                return nullptr;
            }

            for (uint32_t i = 0; i < SR_UTILS_NS::Reflection::GetTypeKindArgumentsCount(info.kind); ++i) {
                auto&& pArgument = info.GetArgument(i);
                if (!pArgument || !Collect(*pArgument)) {
                    return nullptr;
                }
            }
        }

        for (uint32_t i = 0; i < info.fieldsCount; ++i) {
            if (!Collect(*info.pFields[i].pType)) {
                return nullptr;
            }
        }

        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(info.name);
        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
            if (!pMeta || pMeta->IsDontScript()) {
                return nullptr;
            }

            auto&& pRegistration = SR_UTILS_NS::Factory::Instance().GetTypeInfo(info.name);
            auto&& pCpp = ScriptSystem::Instance().GetCppSystem();

            if (pRegistration && pCpp && pCpp->GetModuleManager()->IsRuntimeModule(pRegistration->moduleName)) {
                return nullptr;
            }
        }

        auto&& pType = static_cast<Type*>(m_pTypesAllocator->Allocate(sizeof(Type), alignof(Type)));
        new(pType) Type();

        pType->name = infoIdentifier;
        pType->pTypeInfo = &info;

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
            pType->pMeta = pMeta;
        }

        m_types.emplace_back(pType);
        m_typesByInfo[&info] = pType;
        return pType;
    }

    AngelScriptBindings::Type* AngelScriptBindings::ResolveContainerType(asITypeInfo* pScriptType) {
        SR_TRACY_ZONE;
        if (pScriptType) {
            if (auto&& pFound = FindType(pScriptType->GetTypeId()); pFound && pFound->isGeneratedContainer) {
                return pFound;
            }
        }
        const bool map = pScriptType && SR_UTILS_NS::StringView(pScriptType->GetName()) == "Map";
        const bool set = pScriptType && SR_UTILS_NS::StringView(pScriptType->GetName()) == "Set";
        const bool entityRef = pScriptType && SR_UTILS_NS::StringView(pScriptType->GetName()) == "EntityRef";
        const bool resourceRef = pScriptType && SR_UTILS_NS::StringView(pScriptType->GetName()) == "ResourceRef";
        if (!pScriptType || pScriptType->GetSubTypeCount() != (map ? 2u : 1u)) {
            return nullptr;
        }
        const SR_UTILS_NS::Reflection::TypeInfo* pArguments[2] = {};
        for (uint32_t i = 0; i < pScriptType->GetSubTypeCount(); ++i) {
            const auto subtype = pScriptType->GetSubTypeId(i);
            if (entityRef || resourceRef) {
                auto&& pNative = FindType(subtype);
                if ((subtype & (asTYPEID_OBJHANDLE | asTYPEID_SCRIPTOBJECT)) || !pNative ||
                    !pNative->pMeta || !pNative->pMeta->IsSameOrInherited(entityRef ? "Entity" : "IResource")) {
                    return nullptr;
                }
                pArguments[i] = pNative->pTypeInfo;
                continue;
            }
            auto&& pElement = pArguments[i];
            pElement = (subtype & asTYPEID_SCRIPTOBJECT) || !(subtype & asTYPEID_MASK_OBJECT) ?
                AngelScriptTypeReflection::Resolve(this, m_pEngine, subtype) : nullptr;
            if (!pElement) {
                auto&& pNative = FindType(subtype);
                if (!pNative) {
                    return nullptr;
                }
                pElement = pNative->pTypeInfo;
                if (subtype & asTYPEID_OBJHANDLE) {
                    pElement = SR_UTILS_NS::Reflection::ResolveTemplateTypeInfo(SR_UTILS_NS::Reflection::TypeKind::SharedPtr, pElement);
                }
            }
            pElement = AngelScriptNativeStorage::Resolve(this, *pElement);
        }
        if ((map || set) && !pArguments[0]->vtable.pLess) {
            return nullptr;
        }
        const auto kind = entityRef ? SR_UTILS_NS::Reflection::TypeKind::EntityRef :
            (resourceRef ? SR_UTILS_NS::Reflection::TypeKind::ResourceRef :
            (map ? SR_UTILS_NS::Reflection::TypeKind::Map :
            (set ? SR_UTILS_NS::Reflection::TypeKind::Set : SR_UTILS_NS::Reflection::TypeKind::Vector)));
        auto&& pContainer = SR_UTILS_NS::Reflection::ResolveTemplateTypeInfo(kind, pArguments[0], pArguments[1]);
        if (!pContainer->CanConstruct() || !pContainer->CanCopy() ||
            (!entityRef && !resourceRef && ((map || set) ? !pContainer->vtable.mapVTable.pFindOrAdd : !pContainer->vtable.arrayVTable.pInsert))) {
            return nullptr;
        }
        auto&& pType = Collect(*pContainer);
        if (!pType) {
            return nullptr;
        }
        pType->scriptTypeId = pScriptType->GetTypeId();
        m_typesById[pType->scriptTypeId] = pType;
        pType->isGeneratedContainer = true;
        pScriptType->SetUserData(this, NativeTypeUserData);
        return pType;
    }

    bool AngelScriptBindings::RegisterFactory() {
        SR_TRACY_ZONE;
        SR_LOG("AngelScriptBindings::RegisterFactory() : registering reflected API.");

        m_pCallsAllocator = new SR_UTILS_NS::MonotonicAllocator(sizeof(Call) * 1024);
        m_pTypesAllocator = new SR_UTILS_NS::MonotonicAllocator(sizeof(Type) * 1024);

        Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::String>());

        if (!Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::Path>()) ||
            !Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_UTILS_NS::StringView>())) {
            SR_ERROR("AngelScriptBindings::RegisterFactory() : failed to collect string value types.");
            return false;
        }

        if (!Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_MATH_NS::FSize>()) ||
            !Collect(*SR_UTILS_NS::Reflection::TypeOf<SR_MATH_NS::FSize2>())) {
            SR_ERROR("AngelScriptBindings::RegisterFactory() : failed to collect size value types.");
            return false;
        }

        SR_UTILS_NS::Factory::Instance().ForEachClass([this](const SR_UTILS_NS::SRClassMeta* pMeta) {
            if (pMeta->IsDontScript()) {
                return;
            }
            // C++ gameplay DLLs can be unloaded; do not retain their function pointers in the VM.
            if (pMeta->IsSameOrInherited("CppBehaviour")) {
                return;
            }

            SR_UTILS_NS::Reflection::TypeInfoKey key;
            key.kind = SR_UTILS_NS::Reflection::TypeKind::Object;
            key.name = pMeta->GetFactoryName();

            auto&& pType = Collect(*SR_UTILS_NS::Reflection::ResolveTypeInfo(key));
            if (!pType) {
                return;
            }

            pMeta->ForEachProperty([this](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                Collect(property.GetTypeInfo());
            });
            pMeta->ForEachMethod([this](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                if (method.GetReturnType()) {
                    Collect(*method.GetReturnType());
                }

                for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
                    Collect(*method.GetParam(i).pTypeInfo);
                }
            });
        });

        SR_UTILS_NS::Reflection::ForEachNativeFunction([this](const SR_UTILS_NS::Reflection::NativeFunction& function) {
            if (!AngelScriptNativeApiBindings::IsAvailable(function)) {
                return;
            }

            if (function.pOwner) {
                Collect(*function.pOwner);
            }

            if (function.pReturnType) {
                Collect(*function.pReturnType);
            }

            for (uint32_t i = 0; i < function.paramsCount; ++i) {
                Collect(*function.pParams[i].pTypeInfo);
            }
        });

        if (m_hasNameConflicts) {
            return false;
        }

        const char* pStorageTypes[] = { "StringAtom", "UnicodeString" };
        for (auto&& pName : pStorageTypes) {
            auto&& pInfo = SR_UTILS_NS::Reflection::FindTypeInfoByName(pName);
            if (!pInfo || !pInfo->CanConstruct()) {
                return false;
            }
            auto&& pType = static_cast<Type*>(m_pTypesAllocator->Allocate(sizeof(Type), alignof(Type)));
            new(pType) Type();
            pType->name = pName;
            pType->pTypeInfo = pInfo;
            m_types.emplace_back(pType);
        }

        const char* pTemplates[] = { "Vector", "Map", "Set", "FlatHashMap", "FlatHashSet", "Optional", "EntityRef", "ResourceRef" };
        for (auto&& pName : pTemplates) {
            const SR_UTILS_NS::String name(pName);
            const bool map = name == "Map" || name == "FlatHashMap";
            const auto declaration = name + (map ? "<class K, class V>" : "<class T>");
            const bool valueTemplate = name == "Vector" || name == "Map" || name == "Set";
            if (!Check(m_pEngine->RegisterObjectType(declaration.c_str(), valueTemplate ? ((name == "Map" || name == "Set") ? sizeof(SR_UTILS_NS::ErasedTreeMapLayout) : sizeof(SR_UTILS_NS::ErasedVectorLayout)) : 0,
                valueTemplate ? asOBJ_VALUE | asOBJ_TEMPLATE | asOBJ_APP_CLASS_CDAK | asOBJ_GC :
                    ((name == "EntityRef" || name == "ResourceRef") ? asOBJ_REF | asOBJ_TEMPLATE : asOBJ_REF | asOBJ_TEMPLATE | asOBJ_NOCOUNT)), declaration)) {
                return false;
            }
        }

        // Register ordinary types before specializations that use them as subtypes.
        for (auto&& pType : m_types) {
            if (!SR_UTILS_NS::Reflection::IsTypeKindContainer(pType->pTypeInfo->kind) && !RegisterType(*pType)) {
                return false;
            }
        }

        if (!AngelScriptVectorBindings::Register(m_pEngine, this) || !AngelScriptMapBindings::Register(m_pEngine, this)) {
            return false;
        }

        const char* pReferenceTemplates[] = { "EntityRef<T>", "ResourceRef<T>" };
        for (auto&& pTemplate : pReferenceTemplates) {
            const SR_UTILS_NS::String referenceType(pTemplate);
            const auto factory = referenceType + "@ f(int&in)";
            const auto assign = referenceType + "& opAssign(const " + referenceType + "&in)";
            if (!Check(m_pEngine->RegisterObjectBehaviour(pTemplate, asBEHAVE_TEMPLATE_CALLBACK, "bool f(int&in, bool&out)",
                    asFUNCTION(AngelScriptBindingHelpers::ValidateReference), asCALL_GENERIC, this), referenceType) ||
                !Check(m_pEngine->RegisterObjectBehaviour(pTemplate, asBEHAVE_FACTORY, factory.c_str(),
                    asFUNCTION(AngelScriptBindingHelpers::ConstructReference), asCALL_GENERIC, this), factory) ||
                !Check(m_pEngine->RegisterObjectBehaviour(pTemplate, asBEHAVE_ADDREF, "void f()",
                    asFUNCTION(AngelScriptBindingHelpers::AddRef), asCALL_GENERIC), referenceType) ||
                !Check(m_pEngine->RegisterObjectBehaviour(pTemplate, asBEHAVE_RELEASE, "void f()",
                    asFUNCTION(AngelScriptBindingHelpers::Release), asCALL_GENERIC), referenceType) ||
                !Check(m_pEngine->RegisterObjectMethod(pTemplate, assign.c_str(),
                    asFUNCTION(AngelScriptBindingHelpers::Assign), asCALL_GENERIC), assign)) {
                return false;
            }
            const bool isRef = referenceType == "EntityRef<T>";
            const char* pEntityMethods[] = { "bool hasValue() const", "void reset()", "T@ get() const", "void setId(uint64)" };
            const char* pResourceMethods[] = { "bool hasValue() const", "void reset()", "T@ get() const", "void setId(const String &in)", "void ForceLoad()" };
            if (isRef) {
                for (auto&& pDeclaration : pEntityMethods) {
                    if (!RegisterOperation(pTemplate, pDeclaration, AngelScriptBindingHelpers::Wrapper, nullptr)) {
                        return false;
                    }
                }
            }
            else {
                for (auto&& pDeclaration : pResourceMethods) {
                    if (!RegisterOperation(pTemplate, pDeclaration, AngelScriptBindingHelpers::Wrapper, nullptr)) {
                        return false;
                    }
                }
            }
        }

        for (uint32_t i = 0; i < m_types.size(); ++i) {
            auto&& pType = m_types[i];
            if (SR_UTILS_NS::Reflection::IsTypeKindContainer(pType->pTypeInfo->kind) && !RegisterType(*pType)) {
                return false;
            }
        }

        // Other containers still require native specializations.
        for (auto&& pName : pTemplates) {
            const SR_UTILS_NS::String name(pName);
            if (name == "Vector" || name == "Map" || name == "Set" || name == "EntityRef" || name == "ResourceRef") {
                continue;
            }
            const auto instance = name + ((name == "Map" || name == "FlatHashMap") ? "<K, V>" : "<T>");
            if (!Check(m_pEngine->RegisterObjectBehaviour(instance.c_str(), asBEHAVE_TEMPLATE_CALLBACK, "bool f(int&in, bool&out)", asFUNCTION(AngelScriptBindingHelpers::RejectTemplate), asCALL_GENERIC), instance)) {
                return false;
            }
        }

        if (!Check(m_pEngine->RegisterStringFactory("String", this), "String literals")) {
            return false;
        }

        CollectInheritance();

        for (auto&& pType : m_types) {
            if (!pType->isGeneratedContainer && pType->pTypeInfo->kind != SR_UTILS_NS::Reflection::TypeKind::NativeHandle && !RegisterMembers(*pType)) {
                return false;
            }
        }

        m_pNativeApi = new AngelScriptNativeApiBindings(m_pEngine, this);
        if (!m_pNativeApi->Register()) {
            return false;
        }

        for (auto&& pType : m_types) {
            if (!pType->pMeta || !pType->pMeta->IsSingleton()) {
                continue;
            }

            auto&& factoryName = pType->pMeta->GetFactoryName();
            auto&& pBinding = AllocateCall(pType);

            if (!Check(m_pEngine->SetDefaultNamespace(factoryName.c_str()), factoryName) ||
                !Check(m_pEngine->RegisterGlobalFunction((pType->name + "@ Instance()").c_str(), asFUNCTION(AngelScriptBindingHelpers::SingletonInstance), asCALL_GENERIC, pBinding), pType->name + "::Instance()") ||
                !Check(m_pEngine->SetDefaultNamespace(""), "global namespace context")) {
                m_pEngine->SetDefaultNamespace("");
                return false;
            }
        }

        if (!RegisterAngelScriptValueSerialization(this, m_pEngine) ||
            !Check(RegisterAngelScriptCoroutine(m_pEngine) ? 0 : -1, "Coroutine") ||
            !Check(m_pEngine->RegisterInterface("IBehaviour"), "IBehaviour")) {
            return false;
        }

        SR_LOG("AngelScriptBindings::RegisterFactory() : API registered, types: {}, call bindings: {}, direct method calls: {}.", m_types.size(), m_calls.size(), m_directCallsCount);
        return true;
    }

    bool AngelScriptBindings::RegisterType(Type& type) {
        SR_TRACY_ZONE;
        if (type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Vector ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Map ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Set ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::EntityRef ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::ResourceRef) {
            auto&& pScript = ResolveContainerType(m_pEngine->GetTypeInfoByDecl(type.name.c_str()));
            if (!pScript) {
                return false;
            }
            type.scriptTypeId = pScript->scriptTypeId;
            type.isGeneratedContainer = true;
            m_typesByInfo[type.pTypeInfo] = pScript;
            return true;
        }
        if (type.pTypeInfo->IsArithmetic()) {
            return true;
        }

        if (type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            auto&& pReflector = SR_UTILS_NS::EnumReflectorManager::Instance().TryGetReflector(type.pTypeInfo->name);

            const bool wideEnum = type.pTypeInfo->vtable.lifecycle.size == sizeof(int64_t);
            if (!pReflector || !Check(m_pEngine->RegisterEnum(type.name.c_str(), wideEnum ? "int64" : "int32"), type.name)) {
                return false;
            }

            for (auto&& name : pReflector->GetNamesInternal()) {
                const auto number = pReflector->FromStringInternal(name);

                if (!number || (!wideEnum && (*number < INT32_MIN || *number > UINT32_MAX))) {
                    SR_ERROR("AngelScriptBindings::RegisterType() : AngelScript enum value does not fit int32: {}::{}", type.name, name);

                    return false;
                }

                if (!Check(m_pEngine->RegisterEnumValue(type.name.c_str(), name.c_str(), wideEnum ? *number : static_cast<int32_t>(*number)), type.name)) {
                    return false;
                }
            }

            type.scriptTypeId = m_pEngine->GetTypeIdByDecl(type.name.c_str());
            m_typesById[type.scriptTypeId] = &type;
            return true;
        }

        asQWORD flags = asOBJ_REF;
        if (type.IsValue()) {
            flags = asOBJ_VALUE | asOBJ_APP_CLASS_CDAK;
            if (type.pTypeInfo->IsMath()) {
                flags = asOBJ_VALUE | asOBJ_POD | asOBJ_APP_CLASS;
                const auto scalarFlags = AngelScriptBindingHelpers::MathScalarFlags(*type.pTypeInfo);
                if (scalarFlags != (asOBJ_APP_CLASS_ALLFLOATS | asOBJ_APP_CLASS_ALLINTS)) {
                    flags |= scalarFlags;
                }
            }
            if (type.pTypeInfo->vtable.lifecycle.alignment >= 16) {
                flags |= asOBJ_APP_ALIGN16;
            }
            else if (type.pTypeInfo->vtable.lifecycle.alignment >= 8) {
                flags |= asOBJ_APP_CLASS_ALIGN8;
            }
        }
        if (!Check(m_pEngine->RegisterObjectType(type.name.c_str(), type.IsValue() ? static_cast<int32_t>(type.pTypeInfo->vtable.lifecycle.size) : 0, flags), type.name)) {
            return false;
        }

        type.scriptTypeId = m_pEngine->GetTypeIdByDecl(type.name.c_str());
        m_typesById[type.scriptTypeId] = &type;
        m_pEngine->GetTypeInfoById(type.scriptTypeId)->SetUserData(this, NativeTypeUserData);
        if (type.IsValue()) {
            return true;
        }
        return Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_ADDREF, "void f()", asFUNCTION(AngelScriptBindingHelpers::AddRef), asCALL_GENERIC), type.name) &&
            Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_RELEASE, "void f()", asFUNCTION(AngelScriptBindingHelpers::Release), asCALL_GENERIC), type.name);
    }

    bool AngelScriptBindings::RegisterMembers(Type& type) {
        SR_TRACY_ZONE;
        if (type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            return true;
        }

        if (AngelScriptBindingHelpers::Primitive(*type.pTypeInfo)) {
            return true;
        }

        auto&& pGeneral = AllocateCall(&type);
        auto&& pRegistration = type.pMeta ? SR_UTILS_NS::Factory::Instance().GetTypeInfo(type.pMeta->GetFactoryName()) : nullptr;

        if (type.IsValue()) {
            const auto copy = "void f(const " + type.name + " &in)";
            const auto assign = type.name + "& opAssign(const " + type.name + " &in)";
            if (!Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_CONSTRUCT, "void f()", asFUNCTION(AngelScriptBindingHelpers::ConstructValue), asCALL_GENERIC, pGeneral), type.name) ||
                !Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_CONSTRUCT, copy.c_str(), asFUNCTION(AngelScriptBindingHelpers::CopyConstructValue), asCALL_GENERIC, pGeneral), copy) ||
                !Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_DESTRUCT, "void f()", asFUNCTION(AngelScriptBindingHelpers::DestructValue), asCALL_GENERIC, pGeneral), type.name) ||
                !Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), assign.c_str(), asFUNCTION(AngelScriptBindingHelpers::AssignValue), asCALL_GENERIC, pGeneral), assign)) {
                return false;
            }
        }
        else if ((!type.pMeta && type.pTypeInfo->CanConstruct()) || (pRegistration && !pRegistration->isAbstract && pRegistration->allocator)) {
            const auto pDeclaration = type.name + "@ f()";

            if (!Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_FACTORY, pDeclaration.c_str(), asFUNCTION(AngelScriptBindingHelpers::Construct), asCALL_GENERIC, pGeneral), pDeclaration)) {
                return false;
            }
        }

        if (!type.IsValue() && type.pTypeInfo->CanAssign()) {
            const auto pDeclaration = type.name + "& opAssign(const " + type.name + " &in)";

            if (!Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pDeclaration.c_str(), asFUNCTION(AngelScriptBindingHelpers::Assign), asCALL_GENERIC, pGeneral), pDeclaration)) {
                return false;
            }
        }

        if (!RegisterStringMembers(type, pGeneral) || !RegisterFieldMembers(type) || !RegisterListConstructor(type, pGeneral) ||
            !RegisterWrapperMembers(type) || !RegisterContainerMembers(type)) {
            return false;
        }

        if (!type.pMeta) {
            return true;
        }

        if (!RegisterCasts(type)) {
            return false;
        }

        /// одна и та же сигнатура может прийти и от свойства, и от метода
        SR_UTILS_NS::Set<SR_UTILS_NS::String> registered;

        return RegisterReflectedProperties(type, registered) && RegisterReflectedMethods(type, registered) && RegisterComponentLookup(type);
    }

    bool AngelScriptBindings::RegisterComponentLookup(Type& type) {
        if (!type.pMeta->IsSameOrInherited(SR_UTILS_NS::IComponentable::GetClassStaticName())) {
            return true;
        }

        /// у переменного типа "?" наибольшая цена преобразования: GetComponent("Name") по-прежнему выбирает строковую перегрузку
        const char* pGet = "bool GetComponent(?&out component)";
        const char* pGetOrCreate = "bool GetOrCreateComponent(?&out component)";

        return Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pGet,
                asFUNCTION(AngelScriptBindingHelpers::GetComponentByHandle), asCALL_GENERIC, AllocateCall(&type)), pGet) &&
            Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pGetOrCreate,
                asFUNCTION(AngelScriptBindingHelpers::GetOrCreateComponentByHandle), asCALL_GENERIC, AllocateCall(&type)), pGetOrCreate);
    }

    bool AngelScriptBindings::RegisterStringMembers(Type& type, Call* pGeneral) {
        if (type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::String ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Path ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::StringView) {
            const char* pSourceTypes[] = { "String", "Path", "StringView" };
            for (auto&& pSourceName : pSourceTypes) {
                if (type.name == pSourceName || type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::StringView) {
                    continue;
                }
                const auto constructor = "void f(const " + SR_UTILS_NS::String(pSourceName) + " &in)";
                if (!Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_CONSTRUCT, constructor.c_str(),
                    asFUNCTION(AngelScriptBindingHelpers::ConstructStringValue), asCALL_GENERIC, pGeneral), constructor)) {
                    return false;
                }
            }
        }

        if (type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::String ||
            type.pTypeInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Path) {
            // A constructor's &in argument can be a defensive copy of a vector element.
            // Convert on the source object so the view refers to its original storage.
            const char* pDeclaration = "StringView opImplConv() const";
            if (!Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pDeclaration,
                asFUNCTION(AngelScriptBindingHelpers::ConvertToStringView), asCALL_GENERIC, pGeneral), pDeclaration)) {
                return false;
            }
        }

        return true;
    }

    bool AngelScriptBindings::RegisterFieldMembers(Type& type) {
        auto&& info = *type.pTypeInfo;

        for (uint32_t i = 0; i < info.fieldsCount; ++i) {
            auto&& component = info.pFields[i];
            auto&& pScalar = component.pType;
            if (!pScalar) {
                return false;
            }

            if (type.IsValue() && (pScalar->kind != SR_UTILS_NS::Reflection::TypeKind::Enum || pScalar->vtable.lifecycle.size == sizeof(int32_t))) {
                const auto declaration = Declaration(*pScalar) + " " + SR_UTILS_NS::String(component.name);
                if (!Check(m_pEngine->RegisterObjectProperty(type.name.c_str(), declaration.c_str(), component.offset), declaration)) {
                    return false;
                }
                continue;
            }

            auto&& pBinding = AllocateCall(&type);
            pBinding->component = component.offset;
            pBinding->pPropertyType = pScalar;

            const auto getter = Declaration(*pScalar) + " get_" + SR_UTILS_NS::String(component.name) + "() const property";
            const auto setter = "void set_" + SR_UTILS_NS::String(component.name) + "(" + Argument(*pScalar) + ") property";

            if (!Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), getter.c_str(), asFUNCTION(AngelScriptBindingHelpers::MathComponent), asCALL_GENERIC, pBinding), getter) ||
                !Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), setter.c_str(), asFUNCTION(AngelScriptBindingHelpers::MathComponent), asCALL_GENERIC, pBinding), setter)) {
                return false;
            }
        }

        return true;
    }

    bool AngelScriptBindings::RegisterListConstructor(Type& type, Call* pGeneral) {
        auto&& info = *type.pTypeInfo;
        if (!type.IsValue() || !info.IsMath() || info.fieldsCount == 0) {
            return true;
        }

        /// буфер списка AngelScript - значения подряд; для 4-байтовых скаляров выравнивание не вставляет промежутков
        auto&& pScalar = info.pFields[0].pType;
        for (uint32_t i = 0; i < info.fieldsCount; ++i) {
            auto&& pField = info.pFields[i].pType;
            if (!pField || pField != pScalar || !pField->IsArithmetic() || pField->GetScalarSize() != sizeof(int32_t)) {
                return true;
            }
        }

        SR_UTILS_NS::String declaration = "void f(int&in) {";
        for (uint32_t i = 0; i < info.fieldsCount; ++i) {
            if (i > 0) {
                declaration += ", ";
            }
            declaration += Declaration(*pScalar);
        }
        declaration += "}";

        return Check(m_pEngine->RegisterObjectBehaviour(type.name.c_str(), asBEHAVE_LIST_CONSTRUCT, declaration.c_str(),
            asFUNCTION(AngelScriptBindingHelpers::ListConstructValue), asCALL_GENERIC, pGeneral), declaration);
    }

    bool AngelScriptBindings::IsWrapperKind(SR_UTILS_NS::Reflection::TypeKind kind) {
        return kind == SR_UTILS_NS::Reflection::TypeKind::Optional || kind == SR_UTILS_NS::Reflection::TypeKind::EntityRef ||
            kind == SR_UTILS_NS::Reflection::TypeKind::ResourceRef;
    }

    bool AngelScriptBindings::RegisterWrapperMembers(Type& type) {
        const auto kind = type.pTypeInfo->kind;

        if (IsWrapperKind(kind) || kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
            SR_UTILS_NS::Vector<SR_UTILS_NS::String> declarations;

            if (kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
                declarations = { "bool hasValue() const", "void reset()", "void set(const ?&in)", "bool get(?&out) const" };
            }
            else {
                auto&& element = *type.pTypeInfo->pNext[0];
                declarations = { "bool hasValue() const", "void reset()" };

                if (kind == SR_UTILS_NS::Reflection::TypeKind::Optional) {
                    declarations.emplace_back(Declaration(element) + " get() const");
                    declarations.emplace_back("void set(" + Argument(element) + ")");
                }
                else {
                    declarations.emplace_back(Declaration(element) + " get() const");
                    declarations.emplace_back(kind == SR_UTILS_NS::Reflection::TypeKind::EntityRef ? "void setId(uint64)" : "void setId(const String &in)");
                }
            }

            for (auto&& declaration : declarations) {
                if (!RegisterOperation(type.name.c_str(), declaration.c_str(), AngelScriptBindingHelpers::Wrapper, &type)) {
                    return false;
                }
            }
        }

        return true;
    }

    bool AngelScriptBindings::RegisterContainerMembers(Type& type) {
        auto&& info = *type.pTypeInfo;
        const auto kind = info.kind;

        if (info.IsContainer() && !IsWrapperKind(kind) && info.fieldsCount == 0) {
            auto&& arrayTable = type.pTypeInfo->vtable.arrayVTable;
            auto&& mapTable = type.pTypeInfo->vtable.mapVTable;

            const bool isArray = kind == SR_UTILS_NS::Reflection::TypeKind::Vector &&
                arrayTable.pSize && arrayTable.pAt && arrayTable.pInsert && arrayTable.pClear;
            const bool isMapOrSet = (type.pTypeInfo->IsMapLike() || type.pTypeInfo->IsSetLike()) &&
                mapTable.pSize && mapTable.pClear && mapTable.pFind && mapTable.pInsertOrAssign && mapTable.pErase && mapTable.pForEach;

            if (!isArray && !isMapOrSet) {
                return false;
            }

            SR_UTILS_NS::Vector<SR_UTILS_NS::String> pDeclarations = { "uint size() const", "void clear()" };
            const bool map = type.pTypeInfo->IsMapLike();
            auto&& pElement = type.pTypeInfo->pNext[0];

            if (isArray) {
                const auto value = Declaration(*pElement);
                pDeclarations.emplace_back(value + " at(uint) const");
                pDeclarations.emplace_back("void set(uint, " + Argument(*pElement) + ")");
                pDeclarations.emplace_back("void pushBack(" + Argument(*pElement) + ")");

                if (arrayTable.pResize) {
                    pDeclarations.emplace_back("void resize(uint)");
                }
            }
            else {
                const auto key = Argument(*type.pTypeInfo->GetArgument(0));
                pDeclarations.emplace_back("bool contains(" + key + ") const");
                pDeclarations.emplace_back("void erase(" + key + ")");

                if (map) {
                    auto&& mappedType = *type.pTypeInfo->GetArgument(1);
                    const auto value = Declaration(mappedType);
                    pDeclarations.emplace_back(value + " at(" + key + ") const");
                    pDeclarations.emplace_back("void insert(" + key + ", " + Argument(mappedType) + ")");
                }
                else {
                    pDeclarations.emplace_back("void insert(" + key + ")");
                }
            }

            for (auto&& declaration : pDeclarations) {
                if (!RegisterOperation(type.name.c_str(), declaration.c_str(), AngelScriptBindingHelpers::Container, &type)) {
                    return false;
                }
            }
        }

        return true;
    }

    void AngelScriptBindings::CollectInheritance() {
        SR_TRACY_ZONE;

        SR_HTYPES_NS::FlatHashMap<SR_UTILS_NS::StringAtom, uint32_t> typeIndices;
        for (uint32_t i = 0; i < m_types.size(); ++i) {
            if (m_types[i]->pMeta) {
                typeIndices[m_types[i]->pMeta->GetFactoryName()] = i;
            }
        }

        SR_UTILS_NS::Vector<const SR_UTILS_NS::SRClassMeta*> metas;
        SR_UTILS_NS::SortedVector<uint32_t> baseIndices;

        for (uint32_t i = 0; i < m_types.size(); ++i) {
            auto&& pType = m_types[i];
            if (!pType->pMeta) {
                continue;
            }

            baseIndices.clear();
            metas.clear();
            metas.emplace_back(pType->pMeta);

            while (!metas.empty()) {
                const SR_UTILS_NS::SRClassMeta* pMeta = metas.back();
                metas.pop_back();

                for (auto&& pBase : pMeta->GetBaseMetas()) {
                    metas.emplace_back(pBase);
                    if (auto&& pIt = typeIndices.find(pBase->GetFactoryName()); pIt != typeIndices.end() && pIt->second != i) {
                        baseIndices.insert(pIt->second);
                    }
                }
            }

            for (auto&& baseIndex : baseIndices) {
                pType->bases.emplace_back(m_types[baseIndex]);
                m_types[baseIndex]->derived.emplace_back(pType);
            }
        }
    }

    bool AngelScriptBindings::RegisterCasts(Type& type) {
        for (auto&& pTarget : type.bases) {
            auto&& pBinding = AllocateCall(pTarget);
            const auto pDeclaration = pTarget->name + "@ opImplCast()";

            if (!Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pDeclaration.c_str(), asFUNCTION(AngelScriptBindingHelpers::Cast), asCALL_GENERIC, pBinding), pDeclaration)) {
                return false;
            }
        }

        for (auto&& pTarget : type.derived) {
            auto&& pBinding = AllocateCall(pTarget);
            const auto pDeclaration = pTarget->name + "@ opCast()";

            if (!Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pDeclaration.c_str(), asFUNCTION(AngelScriptBindingHelpers::Cast), asCALL_GENERIC, pBinding), pDeclaration)) {
                return false;
            }
        }

        return true;
    }

    bool AngelScriptBindings::RegisterReflectedProperties(Type& type, SR_UTILS_NS::Set<SR_UTILS_NS::String>& registered) {
        SR_TRACY_ZONE;
        bool success = true;
        SR_UTILS_NS::Set<SR_UTILS_NS::StringAtom> propertyNames;
        type.pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
            propertyNames.insert(property.GetName());
        });
        type.pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
            if (!success || property.GetPublicity() == SR_UTILS_NS::PropertyPublicity::Hidden ||
                property.GetPublicity() == SR_UTILS_NS::PropertyPublicity::HiddenReadOnly ||
                property.IsDontScript()
            ) {
                return;
            }

            auto&& info = property.GetTypeInfo();
            const auto pDeclaration = Declaration(info);

            if (pDeclaration.empty()) {
                SR_WARN("AngelScriptBindings::RegisterReflectedProperties() : AngelScript: unsupported property {}::{}", type.name, property.GetName());
                return;
            }

            auto&& pBinding = static_cast<Call*>(m_pCallsAllocator->Allocate(sizeof(Call), alignof(Call)));
            new(pBinding) Call(m_pCallsAllocator.Get(), property);

            pBinding->pBindings = this;
            pBinding->pOwner = &type;
            pBinding->pPropertyType = &info;
            m_calls.emplace_back(pBinding);

            const auto nativeName = property.GetName().view();
            const auto cleanName = nativeName.size() > 2 && nativeName.substr(0, 2) == "m_" ? nativeName.substr(2) : nativeName;
            const auto scriptName = propertyNames.count(cleanName) == 0 ? cleanName : nativeName;
            pBinding->propertyReference = !property.HasExplicitSetter() && !property.HasChangeCallback() &&
                (property.GetByteOffset() != INT32_MIN || property.IsReturnsReference()) &&
                (HasScriptLayout(info) || (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum && info.vtable.lifecycle.size >= sizeof(int32_t)));
            const bool constReference = property.IsReadOnly() || property.IsReturnsConstReference();
            const bool objectReference = info.kind == SR_UTILS_NS::Reflection::TypeKind::Object && property.IsReturnsReference();
            const auto getterType = pBinding->propertyReference ? (constReference ? "const " : "") + pDeclaration + "&" :
                (objectReference && constReference ? "const " : "") + pDeclaration;
            const auto getter = getterType + " get_" + scriptName + ((pBinding->propertyReference || objectReference) && !constReference ? "() property" : "() const property");
            if (registered.insert(getter).second) {
                SR_TRACY_ZONE_N("Getter");
                success &= Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), getter.c_str(), asFUNCTION(AngelScriptBindingHelpers::GetProperty), asCALL_GENERIC, pBinding), getter);
            }

            if ((pBinding->propertyReference || objectReference) && !constReference) {
                const auto constGetter = "const " + pDeclaration + (pBinding->propertyReference ? "& get_" : " get_") + scriptName + "() const property";
                if (registered.insert(constGetter).second) {
                    success &= Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), constGetter.c_str(), asFUNCTION(AngelScriptBindingHelpers::GetProperty), asCALL_GENERIC, pBinding), constGetter);
                }
            }

            if (!property.IsReadOnly()) {
                const auto setter = "void set_" + scriptName + "(" + Argument(info) + ") property";
                if (registered.insert(setter).second) {
                    SR_TRACY_ZONE_N("Setter");
                    success &= Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), setter.c_str(), asFUNCTION(AngelScriptBindingHelpers::SetProperty), asCALL_GENERIC, pBinding), setter);
                }
            }
        });

        return success;
    }

    bool AngelScriptBindings::RegisterReflectedMethods(Type& type, SR_UTILS_NS::Set<SR_UTILS_NS::String>& registered) {
        SR_TRACY_ZONE;
        bool success = true;
        type.pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
            if (!success) {
                return;
            }

            SR_UTILS_NS::String pDeclaration = method.HasReturn() ? Declaration(*method.GetReturnType()) : SR_UTILS_NS::String("void");
            const bool valueReference = method.HasReturn() && method.IsReturnsReference() &&
                (HasScriptLayout(*method.GetReturnType()) ||
                    (method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Enum && method.GetReturnType()->vtable.lifecycle.size >= sizeof(int32_t)));
            if (method.HasReturn() && method.IsReturnsReference() && !method.IsReturnsConstReference() && !valueReference &&
                (AngelScriptBindingHelpers::Primitive(*method.GetReturnType()) || method.GetReturnType()->IsString() ||
                    method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Set ||
                    method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Map ||
                    method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Vector ||
                    method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr)) {
                SR_WARN("AngelScriptBindings::RegisterReflectedMethods() : cannot expose mutable reference with a different script layout: {}::{}", type.name, method.GetName());
                return;
            }
            if (valueReference) {
                pDeclaration = (method.IsReturnsConstReference() ? "const " : "") + pDeclaration + "&";
            }
            if (method.HasReturn() && method.GetReturnType()->kind == SR_UTILS_NS::Reflection::TypeKind::Object && method.IsReturnsConstReference()) {
                pDeclaration = "const " + pDeclaration;
            }

            if (pDeclaration.empty()) {
                return;
            }

            pDeclaration += " ";
            pDeclaration += method.GetName();
            pDeclaration += "(";

            for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
                if (i) {
                    pDeclaration += ", ";
                }

                auto&& param = method.GetParam(i);
                auto argument = Argument(*param.pTypeInfo);

                if (argument.empty() || (param.IsOutput() && AngelScriptBindingHelpers::HasBorrowedView(*param.pTypeInfo))) {
                    SR_WARN("AngelScriptBindings::RegisterReflectedMethods() : AngelScript: unsupported signature {}::{}", type.name, method.GetName());

                    return;
                }

                if (param.IsOutput()) {
                    auto&& pParamType = FindType(*param.pTypeInfo);
                    argument = AngelScriptBindingHelpers::Primitive(*param.pTypeInfo) ? argument + " &inout" : pParamType->name + " &inout";
                }

                pDeclaration += argument;
            }

            pDeclaration += method.IsConst() ? ") const" : ")";

            if (!registered.insert(pDeclaration).second) {
                return;
            }

            auto&& pBinding = AllocateCall(&type);
            pBinding->method = method;
            pBinding->directArguments.reserve(method.GetParamsCount());
            for (uint32_t i = 0; i < method.GetParamsCount(); ++i) {
                pBinding->directArguments.emplace_back(HasScriptLayout(*method.GetParam(i).pTypeInfo));
            }
            if (method.HasReturn()) {
                auto&& info = *method.GetReturnType();
                /// арифметика возвращается через SetReturn*, а не по адресу
                pBinding->directResult = valueReference || (!info.IsArithmetic() && HasScriptLayout(info));
            }
            const bool directCall = IsDirectCall(*pBinding);
            if (directCall) {
                ++m_directCallsCount;
            }
            else {
                /// остальные кадры создаются при первой рекурсии в Invoke
                pBinding->AddFrame();
            }
            const asGENFUNC_t pHandler = directCall ? AngelScriptBindingHelpers::InvokeDirect : AngelScriptBindingHelpers::Invoke;
            success &= Check(m_pEngine->RegisterObjectMethod(type.name.c_str(), pDeclaration.c_str(), asFUNCTION(pHandler), asCALL_GENERIC, pBinding), pDeclaration);
        });

        return success;
    }

    SR_UTILS_NS::Reflection::Value AngelScriptBindings::Convert(const SR_UTILS_NS::Reflection::Value& value, const SR_UTILS_NS::Reflection::TypeInfo& expected) const {
        if (!value) {
            return {};
        }

        if (value.GetTypeInfo() == expected) {
            return value.Ref();
        }
        if (value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            auto&& pObject = *static_cast<AngelScriptNativeObject* const*>(value.Data());
            if (!pObject) {
                return expected.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr || expected.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle ?
                    SR_UTILS_NS::Reflection::Value::CreateDefault(&expected) : SR_UTILS_NS::Reflection::Value();
            }
            return pObject->IsAlive() ? Convert(pObject->value, expected) : SR_UTILS_NS::Reflection::Value();
        }
        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            if (value.IsSharedPtr() && !value.GetRefAccessor().Valid()) {
                return SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            }
            auto payload = expected.detailedSize ? value.Ref() : CopyValue(Convert(value, *expected.pNext[0]));
            if (!payload) {
                return {};
            }
            auto&& pObject = Wrap(std::move(payload));
            if (!pObject) {
                return {};
            }
            auto result = SR_UTILS_NS::Reflection::ValueRef(&expected, &pObject, true).Copy();
            pObject->Release();
            return result;
        }
        if (value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Set && expected.kind == SR_UTILS_NS::Reflection::TypeKind::Set) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            if (!result) {
                return {};
            }
            const auto destination = result.AsMap();
            bool success = true;
            value.AsMap().ForEach([&](const SR_UTILS_NS::Reflection::ValueRef& key, const SR_UTILS_NS::Reflection::ValueRef&) {
                auto convertedKey = Convert(key.ToValue(), *expected.GetArgument(0));
                if (!convertedKey) {
                    success = false;
                    return false;
                }
                destination.InsertOrAssign(convertedKey.AsRef(), {});
                return true;
            });
            return success ? std::move(result) : SR_UTILS_NS::Reflection::Value();
        }
        if (value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Map && expected.kind == SR_UTILS_NS::Reflection::TypeKind::Map) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            if (!result) {
                return {};
            }
            const auto destination = result.AsMap();
            bool success = true;
            value.AsMap().ForEach([&](const SR_UTILS_NS::Reflection::ValueRef& key, const SR_UTILS_NS::Reflection::ValueRef& mapped) {
                auto convertedKey = Convert(key.ToValue(), *expected.GetArgument(0));
                auto convertedValue = Convert(mapped.ToValue(), *expected.GetArgument(1));
                if (!convertedKey || !convertedValue) {
                    success = false;
                    return false;
                }
                destination.InsertOrAssign(convertedKey.AsRef(), convertedValue.AsRef());
                return true;
            });
            return success ? std::move(result) : SR_UTILS_NS::Reflection::Value();
        }
        if (value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Vector && expected.kind == SR_UTILS_NS::Reflection::TypeKind::Vector) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            const auto source = value.AsArray();
            const auto destination = result.AsArray();
            destination.Resize(source.Size());
            for (SR_UTILS_NS::SizeType i = 0; i < source.Size(); ++i) {
                auto element = Convert(source.At(i).ToValue(), *expected.pNext[0]);
                if (!element || !destination.At(i).Assign(element.AsRef())) {
                    return {};
                }
            }
            return result;
        }
        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Enum && expected.vtable.lifecycle.size == sizeof(int64_t) &&
            value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Int64) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            memcpy(result.Data(), value.Data(), sizeof(int64_t));
            return result;
        }
        if (value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Enum && value.GetTypeInfo().vtable.lifecycle.size == sizeof(int64_t) &&
            expected.kind == SR_UTILS_NS::Reflection::TypeKind::Int64) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            memcpy(result.Data(), value.Data(), sizeof(int64_t));
            return result;
        }
        if (AngelScriptNativeStorage::IsPackedEnum(value.GetTypeInfo()) && expected.kind == SR_UTILS_NS::Reflection::TypeKind::Enum && value.GetTypeInfo().pNext[0] == &expected) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            if (!AngelScriptBindingHelpers::WriteNativeEnum(expected, *value.Cast<int32_t>(), result.Data())) {
                return {};
            }
            return result;
        }
        if (AngelScriptNativeStorage::IsPackedEnum(expected) && &value.GetTypeInfo() == expected.pNext[0]) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            int64_t number = 0;
            if (!AngelScriptBindingHelpers::ReadNativeEnum(value.GetTypeInfo(), value.Data(), number)) {
                return {};
            }
            *result.Cast<int32_t>() = static_cast<int32_t>(number);
            return result;
        }
        if (value.IsSharedPtr() && !value.GetRefAccessor().Valid()) {
            return expected.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr ? SR_UTILS_NS::Reflection::Value::CreateDefault(&expected) : SR_UTILS_NS::Reflection::Value();
        }

        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
            return SR_UTILS_NS::Reflection::Value::Create(CopyValue(value));
        }

        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && expected.pNext[0]) {
            auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(expected.pNext[0]->name);

            if (!pMeta) {
                return {};
            }

            if (value.IsSharedPtr()) {
                return pMeta->Cast(value);
            }

            auto&& pObject = value.GetSRClass();

            if (!pObject || !dynamic_cast<SR_HTYPES_NS::RefObjectBase*>(pObject)) {
                return {};
            }

            return pMeta->Cast(AngelScriptBindingHelpers::ShareObject(pObject));
        }

        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
            auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(expected.name);
            auto&& pObject = value.GetSRClass();

            return pMeta && pObject ? pMeta->Cast(SR_UTILS_NS::Reflection::Value::CreateRef(*pObject)) : SR_UTILS_NS::Reflection::Value();
        }

        if (expected.IsString() && value.GetTypeInfo().IsString()) {
            if (value.GetTypeInfo().kind != SR_UTILS_NS::Reflection::TypeKind::String) {
                return {};
            }

            auto&& text = *value.Cast<SR_UTILS_NS::String>();
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);

            if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
                *result.Cast<SR_UTILS_NS::StringAtom>() = text;
            }
            else if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Path) {
                *result.Cast<SR_UTILS_NS::Path>() = SR_UTILS_NS::Path(text);
            }
            else if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::StringView) {
                *result.Cast<SR_UTILS_NS::StringView>() = text;
            }
            else if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::UnicodeString) {
                auto&& unicode = *result.Cast<SR_UTILS_NS::UnicodeString>();
                unicode.resize(text.size());
                const char* pCurrent = text.data();
                const char* pEnd = pCurrent + text.size();
                uint64_t count = 0;
                while (pCurrent != pEnd) {
                    const auto code = SR_UTILS_NS::Localization::Utf::UtfTraits<char>::Decode(pCurrent, pEnd);
                    if (!SR_UTILS_NS::Localization::Utf::IsValidCodePoint(code)) {
                        return {};
                    }
                    unicode[count++] = static_cast<char32_t>(code);
                }
                unicode.resize(count);
            }
            else {
                return {};
            }

            return result;
        }

        return {};
    }

    bool AngelScriptBindings::CopyTo(const SR_UTILS_NS::Reflection::Value& source, SR_UTILS_NS::Reflection::Value& destination) const {
        SR_TRACY_ZONE;
        if (destination.IsConst()) {
            return false;
        }

        if (source.GetTypeInfo() == destination.GetTypeInfo() && source.Data() == destination.Data()) {
            return true;
        }

        auto converted = Convert(source, destination.GetTypeInfo());

        if (!converted) {
            return false;
        }

        auto&& info = destination.GetTypeInfo();

        if (AngelScriptBindingHelpers::Primitive(info)) {
            const auto size = info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum ?
                SR_UTILS_NS::EnumReflectorManager::Instance().GetReflector(info.name)->GetIntegralTypeSizeInternal() :
                    info.GetScalarSize();
            memcpy(destination.Data(), converted.Data(), size);
            return true;
        }

        if (!info.CanAssign()) {
            return false;
        }

        info.CopyAssign(destination.Data(), converted.Data());

        return true;
    }

    SR_UTILS_NS::Reflection::Value AngelScriptBindings::CopyValue(const SR_UTILS_NS::Reflection::Value& source) const {
        SR_TRACY_ZONE;
        if (!source) {
            return {};
        }

        auto&& info = source.GetTypeInfo();

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Value) {
            return SR_UTILS_NS::Reflection::Value::Create(CopyValue(*source.Cast<SR_UTILS_NS::Reflection::Value>()));
        }

        if (source.IsSharedPtr() && !source.GetRefAccessor().Valid()) {
            return SR_UTILS_NS::Reflection::Value::CreateDefault(&info);
        }

        if (AngelScriptBindingHelpers::Primitive(info)) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&info);
            CopyTo(source, result);
            return result;
        }

        if (!info.CanCopy()) {
            return {};
        }

        return source.Copy();
    }

    bool AngelScriptBindings::ReadInto(asIScriptGeneric* pCall, uint32_t index, const SR_UTILS_NS::Reflection::TypeInfo& expected, SR_UTILS_NS::Reflection::Value& destination) const {
        if (!AngelScriptBindingHelpers::Primitive(expected)) {
            destination = Read(pCall, index, expected);
            return static_cast<bool>(destination);
        }

        if (!destination) {
            return false;
        }

        asDWORD flags = 0;
        pCall->GetArgTypeId(index, &flags);
        auto&& pAddress = (flags & asTM_INOUTREF) ? pCall->GetArgAddress(index) : pCall->GetAddressOfArg(index);
        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
            return AngelScriptBindingHelpers::ReadEnum(expected, pAddress, destination.Data());
        }

        memcpy(destination.Data(), pAddress, expected.GetScalarSize());
        return true;
    }

    SR_UTILS_NS::Reflection::Value AngelScriptBindings::Read(asIScriptGeneric* pCall, uint32_t index, const SR_UTILS_NS::Reflection::TypeInfo& expected) const {
        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::NativeHandle) {
            asDWORD flags = 0;
            const auto id = pCall->GetArgTypeId(index, &flags);
            auto&& pSlot = (id & asTYPEID_OBJHANDLE) && (flags & asTM_INOUTREF) ? static_cast<AngelScriptNativeObject**>(pCall->GetArgAddress(index)) : nullptr;
            AngelScriptNativeObject* pObject = pSlot ? *pSlot : static_cast<AngelScriptNativeObject*>(pCall->GetArgObject(index));
            return SR_UTILS_NS::Reflection::ValueRef(&expected, &pObject, true).Copy();
        }
        if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptHandle || expected.kind == SR_UTILS_NS::Reflection::TypeKind::ScriptObject) {
            asDWORD flags = 0;
            const auto typeId = pCall->GetArgTypeId(index, &flags);
            void* pObject = pCall->GetArgObject(index);
            if ((typeId & asTYPEID_OBJHANDLE) && (flags & asTM_INOUTREF)) {
                auto&& pSlot = static_cast<void**>(pCall->GetArgAddress(index));
                pObject = pSlot ? *pSlot : nullptr;
            }
            return SR_UTILS_NS::Reflection::ValueRef(&expected, &pObject, true).Copy();
        }
        if (AngelScriptBindingHelpers::Primitive(expected)) {
            auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            asDWORD flags = 0;
            pCall->GetArgTypeId(index, &flags);
            auto&& pAddress = (flags & asTM_INOUTREF) ? pCall->GetArgAddress(index) : pCall->GetAddressOfArg(index);
            if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                if (!AngelScriptBindingHelpers::ReadEnum(expected, pAddress, result.Data())) {
                    return {};
                }
                return result;
            }

            memcpy(result.Data(), pAddress, expected.GetScalarSize());

            return result;
        }

        if (auto&& pType = FindType(pCall->GetArgTypeId(index)); pType && pType->IsValue()) {
            asDWORD flags = 0;
            pCall->GetArgTypeId(index, &flags);
            auto source = SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pCall->GetArgObject(index), (flags & asTM_CONST) != 0).ToValue();
            return Convert(source, expected);
        }

        asDWORD argumentFlags = 0;
        const auto argumentType = pCall->GetArgTypeId(index, &argumentFlags);
        AngelScriptNativeObject* pObject = nullptr;
        if ((argumentType & asTYPEID_OBJHANDLE) && (argumentFlags & asTM_INOUTREF)) {
            auto&& pHandle = static_cast<AngelScriptNativeObject**>(pCall->GetArgAddress(index));
            pObject = pHandle ? *pHandle : nullptr;
        }
        else {
            pObject = static_cast<AngelScriptNativeObject*>(pCall->GetArgObject(index));
        }
        if (!pObject) {
            if (expected.kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr) {
                return SR_UTILS_NS::Reflection::Value::CreateDefault(&expected);
            }

            return {};
        }

        if (!pObject->IsAlive()) {
            return {};
        }

        return Convert(pObject->value, expected);
    }

    AngelScriptNativeObject* AngelScriptBindings::Wrap(SR_UTILS_NS::Reflection::Value value, AngelScriptNativeObject* pAnchor) const {
        SR_TRACY_ZONE;

        if (!value) {
            return nullptr;
        }

        if (pAnchor && !pAnchor->IsAlive()) {
            return nullptr;
        }

        const SR_HTYPES_NS::RefControlBlock* pSharedControl = nullptr;
        const SR_UTILS_NS::SRClass* pIdentity = nullptr;

        if (value.IsSharedPtr()) {
            auto&& accessor = value.GetRefAccessor();
            if (!accessor.Valid()) {
                return nullptr;
            }

            pSharedControl = accessor.GetControlBlock();

            if (auto existing = m_sharedObjects.find(pSharedControl); existing != m_sharedObjects.end()) {
                existing->second->AddRef();
                return existing->second;
            }

            value = value.Copy();
            pIdentity = value.GetSRClass();
            if (pIdentity) {
                if (const auto found = m_nativeObjects.find(pIdentity); found != m_nativeObjects.end()) {
                    if (found->second->IsAlive()) {
                        auto&& pExisting = found->second;
                        if (pExisting->value.IsRef()) {
                            pExisting->value = std::move(value);
                        }
                        pExisting->pSharedControl = pSharedControl;
                        m_sharedObjects[pSharedControl] = pExisting;
                        pExisting->AddRef();
                        return pExisting;
                    }
                    m_nativeObjects.erase(found);
                }
            }
        }
        else if (value.IsRef() && value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
            pIdentity = value.GetSRClass();
            if (pIdentity) {
                if (const auto found = m_nativeObjects.find(pIdentity); found != m_nativeObjects.end()) {
                    if (found->second->IsAlive()) {
                        if (found->second->value.IsConst() && !value.IsConst()) {
                            found->second->value = std::move(value);
                        }
                        found->second->AddRef();
                        return found->second;
                    }
                    m_nativeObjects.erase(found);
                }
                if (auto shared = AngelScriptBindingHelpers::ShareObject(const_cast<SR_UTILS_NS::SRClass*>(pIdentity))) {
                    return Wrap(std::move(shared));
                }
            }
        }

        auto&& pObject = AllocateNativeObject();
        pObject->value = std::move(value);
        pObject->pSharedControl = pSharedControl;
        pObject->pIdentity = pIdentity;
        if (!pIdentity && pObject->value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
            pIdentity = pObject->value.GetSRClass();
            pObject->pIdentity = pIdentity;
        }

        if (pSharedControl) {
            m_sharedObjects[pSharedControl] = pObject;
        }
        if (pIdentity) {
            m_nativeObjects[pIdentity] = pObject;
        }

        if (pObject->value.IsRef() && pAnchor) {
            pObject->pAnchor = pAnchor;
            pAnchor->AddRef();
        }

        return pObject;
    }

    void AngelScriptBindings::Forget(AngelScriptNativeObject* pObject) const {
        if (pObject->pSharedControl) {
            m_sharedObjects.erase(pObject->pSharedControl);
        }
        if (pObject->pIdentity) {
            const auto found = m_nativeObjects.find(pObject->pIdentity);
            if (found != m_nativeObjects.end() && found->second == pObject) {
                m_nativeObjects.erase(found);
            }
        }
        m_freeNativeObjectPool.emplace_back(pObject);
    }

    void AngelScriptBindings::Return(asIScriptGeneric* pCall, SR_UTILS_NS::Reflection::Value value, AngelScriptNativeObject* pAnchor) const {
        SR_TRACY_ZONE;
        if (!value) {
            AngelScriptBindingHelpers::Exception("Native call returned an unsupported value");
            return;
        }

        auto&& info = value.GetTypeInfo();

        if (AngelScriptBindingHelpers::Primitive(info)) {
            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                int64_t number = 0;
                if (!AngelScriptBindingHelpers::ReadNativeEnum(info, value.Data(), number)) {
                    AngelScriptBindingHelpers::Exception("Unregistered engine enum");
                    return;
                }

                if (info.vtable.lifecycle.size == sizeof(int64_t)) {
                    pCall->SetReturnQWord(static_cast<asQWORD>(number));
                }
                else {
                    pCall->SetReturnDWord(static_cast<asDWORD>(number));
                }
                return;
            }

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Float) {
                pCall->SetReturnFloat(*value.Cast<float_t>());
                return;
            }

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::Double) {
                pCall->SetReturnDouble(*value.Cast<double_t>());
                return;
            }

            const auto size = info.GetScalarSize();
            uint64_t bits = 0;
            memcpy(&bits, value.Data(), size);

            if (size == 1) {
                pCall->SetReturnByte(static_cast<asBYTE>(bits));
            }
            else if (size == 2) {
                pCall->SetReturnWord(static_cast<asWORD>(bits));
            }
            else if (size == 4) {
                pCall->SetReturnDWord(static_cast<asDWORD>(bits));
            }
            else {
                pCall->SetReturnQWord(bits);
            }

            return;
        }

        if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom || info.kind == SR_UTILS_NS::Reflection::TypeKind::UnicodeString) {
            SR_UTILS_NS::String text;

            if (info.kind == SR_UTILS_NS::Reflection::TypeKind::StringAtom) {
                text = value.Cast<SR_UTILS_NS::StringAtom>()->ToStringView();
            }
            else if (info.kind == SR_UTILS_NS::Reflection::TypeKind::UnicodeString) {
                SR_UTILS_NS::UnicodeString& unicode = *value.Cast<SR_UTILS_NS::UnicodeString>();
                for (auto&& code : unicode) {
                    if (!SR_UTILS_NS::Localization::Utf::IsValidCodePoint(static_cast<uint32_t>(code))) {
                        AngelScriptBindingHelpers::Exception("Invalid Unicode code point");
                        return;
                    }
                    char buffer[4];
                    auto&& pEnd = SR_UTILS_NS::Localization::Utf::UtfTraits<char>::Encode(static_cast<uint32_t>(code), buffer);
                    for (const char* pCurrent = buffer; pCurrent != pEnd; ++pCurrent) {
                        text.push_back(*pCurrent);
                    }
                }
            }
            else {
                AngelScriptBindingHelpers::Exception("Unsupported string representation");
                return;
            }

            value = SR_UTILS_NS::Reflection::Value::Create(std::move(text));
        }

        if (auto&& pType = FindType(pCall->GetReturnTypeId()); pType && pType->IsValue()) {
            if (value.GetTypeInfo() == *pType->pTypeInfo && value.MoveTo(pCall->GetAddressOfReturnLocation())) {
                return;
            }
            auto converted = Convert(value, *pType->pTypeInfo);
            if (!converted) {
                AngelScriptBindingHelpers::Exception("Incompatible native return value");
                return;
            }
            pType->pTypeInfo->CopyConstructAt(pCall->GetAddressOfReturnLocation(), converted.Data());
            return;
        }

        pCall->SetReturnAddress(Wrap(std::move(value), pAnchor));
    }

    SR_UTILS_NS::Reflection::Value AngelScriptBindings::ReadProperty(asIScriptObject* pObject, uint32_t index) const {
        const auto id = pObject->GetPropertyTypeId(index);
        auto&& pAddress = pObject->GetAddressOfProperty(index);

        if (id & asTYPEID_SCRIPTOBJECT) {
            return AngelScriptTypeReflection::Property(const_cast<AngelScriptBindings*>(this), pObject, index, false, true).ToValue();
        }

        if (id & asTYPEID_MASK_OBJECT) {
            if (auto&& pType = FindType(id); pType && pType->IsValue()) {
                return SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pAddress, false).ToValue();
            }
            auto&& pNative = (id & asTYPEID_OBJHANDLE) ? *static_cast<AngelScriptNativeObject**>(pAddress) : static_cast<AngelScriptNativeObject*>(pAddress);

            if (!pNative) {
                auto&& pType = FindType(id);
                if (pType && pType->pTypeInfo->IsContainer()) {
                    return SR_UTILS_NS::Reflection::Value::CreateDefault(pType->pTypeInfo);
                }
            }
            return pNative && pNative->IsAlive() ? CopyValue(pNative->value) : SR_UTILS_NS::Reflection::Value();
        }

        const SR_UTILS_NS::Reflection::TypeInfo* pInfo = AngelScriptBindingHelpers::GetPrimitiveTypeInfo(id);

        if (!pInfo) {
            pInfo = AngelScriptTypeReflection::Resolve(const_cast<AngelScriptBindings*>(this), m_pEngine, id);
            if (!pInfo) {
                return {};
            }
            if (pInfo->kind == SR_UTILS_NS::Reflection::TypeKind::Enum) {
                auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(pInfo);
                if (!AngelScriptBindingHelpers::ReadEnum(*pInfo, pAddress, result.Data())) {
                    return {};
                }
                return result;
            }
        }

        auto result = SR_UTILS_NS::Reflection::Value::CreateDefault(pInfo);
        const auto size = m_pEngine->GetSizeOfPrimitiveType(id);

        if (size <= 0) {
            return {};
        }

        memcpy(result.Data(), pAddress, static_cast<uint32_t>(size));

        return result;
    }

    bool AngelScriptBindings::WriteProperty(asIScriptObject* pObject, uint32_t index, const SR_UTILS_NS::Reflection::Value& value) const {
        const auto id = pObject->GetPropertyTypeId(index);
        auto&& pAddress = pObject->GetAddressOfProperty(index);

        if (id & asTYPEID_SCRIPTOBJECT) {
            const auto destination = AngelScriptTypeReflection::Property(const_cast<AngelScriptBindings*>(this), pObject, index, false, true);
            return destination.Assign(value.AsRef());
        }

        if (id & asTYPEID_MASK_OBJECT) {
            auto&& pType = FindType(id);

            if (!pType) {
                return false;
            }

            if (pType->IsValue()) {
                auto destination = SR_UTILS_NS::Reflection::ValueRef(pType->pTypeInfo, pAddress, false).ToValue();
                return CopyTo(value, destination);
            }

            if (value.IsSharedPtr() && !value.GetRefAccessor().Valid()) {
                if (!(id & asTYPEID_OBJHANDLE)) {
                    return false;
                }

                auto&& pTarget = static_cast<AngelScriptNativeObject**>(pAddress);

                if (*pTarget) {
                    (*pTarget)->Release();
                }

                *pTarget = nullptr;
                return true;
            }

            auto converted = value.IsSharedPtr() && pType->pMeta ? pType->pMeta->Cast(value) : Convert(value, *pType->pTypeInfo);

            if (!converted) {
                return false;
            }

            if (id & asTYPEID_OBJHANDLE) {
                auto&& pTarget = static_cast<AngelScriptNativeObject**>(pAddress);

                if (!converted.IsSharedPtr() && !converted.GetTypeInfo().CanCopy()) {
                    return false;
                }

                auto&& pReplacement = Wrap(converted.Copy());

                if (*pTarget) {
                    (*pTarget)->Release();
                }

                *pTarget = pReplacement;

                return true;
            }

            return CopyTo(converted, static_cast<AngelScriptNativeObject*>(pAddress)->value);
        }

        auto existing = ReadProperty(pObject, index);

        if (!existing) {
            return false;
        }
        auto converted = Convert(value, existing.GetTypeInfo());
        if (!converted) {
            return false;
        }

        if (converted.GetType() == SR_UTILS_NS::Reflection::ReflectedCategoryType::Enum) {
            return AngelScriptBindingHelpers::WriteEnum(converted.GetTypeInfo(), converted.Data(), pAddress);
        }

        const auto size = m_pEngine->GetSizeOfPrimitiveType(id);
        if (size <= 0) {
            return false;
        }

        memcpy(pAddress, converted.Data(), static_cast<uint32_t>(size));

        return true;
    }

    AngelScriptNativeObject* AngelScriptBindings::AllocateNativeObject() const {
        if (!m_freeNativeObjectPool.empty()) {
            AngelScriptNativeObject* pNative = m_freeNativeObjectPool.back();
            m_freeNativeObjectPool.pop_back();
            pNative->references = 1;
            return pNative;
        }
        auto&& pNative = static_cast<AngelScriptNativeObject*>(m_nativeObjectPoolAllocator->Allocate(
            sizeof(AngelScriptNativeObject), alignof(AngelScriptNativeObject))
        );
        new (pNative)AngelScriptNativeObject(const_cast<AngelScriptBindings*>(this));
        m_allocatedNativeObjectPool.emplace_back(pNative);
        return pNative;
    }

    const void* AngelScriptBindings::GetStringConstant(const char* pData, asUINT length) {
        return new SR_UTILS_NS::String(pData, length, SR_UTILS_NS::IAllocator::GetDefaultAllocator());
    }

    int32_t AngelScriptBindings::ReleaseStringConstant(const void* pString) {
        delete static_cast<const SR_UTILS_NS::String*>(pString);
        return asSUCCESS;
    }

    int32_t AngelScriptBindings::GetRawStringData(const void* pString, char* pData, asUINT* pLength) const {
        auto&& text = *static_cast<const SR_UTILS_NS::String*>(pString);

        if (pLength) {
            *pLength = static_cast<asUINT>(text.size());
        }

        if (pData) {
            memcpy(pData, text.data(), text.size());
        }

        return asSUCCESS;
    }
}

#endif // SR_ENGINE_ANGELSCRIPT_SUPPORT
