//
// Created by Codex on 13.11.2026.
//

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBehaviourInstance.h>
#include <Scripting/AngelScript/AngelScriptRuntime.h>
#include <Scripting/AngelScript/AngelScriptValueSerialization.h>
#include <Scripting/AngelScript/AngelScriptObjectGraph.h>
#include <Scripting/AngelScript/AngelScriptBindingHelpers.h>
#include <Scripting/Base/ScriptCollisionData.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/Reflection/TypeInfoSerialization.h>
#include <Utils/Serialization/Serializer.h>
#include <Utils/Serialization/Deserializer.h>
#include <Utils/Serialization/SRASerialization.h>

namespace SR_SCRIPTING_NS {
    bool AngelScriptBehaviourInstance::IsSceneField(const char* pName) {
        const SR_UTILS_NS::StringView field(pName);

        return field == "sceneObject" || field == "gameObject" || field == "transform";
    }

    bool AngelScriptBehaviourInstance::IsConstField(asIScriptObject* pObject, uint32_t index) {
        bool result = false;
        pObject->GetObjectType()->GetProperty(index, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &result);
        return result;
    }

    AngelScriptBehaviourInstance::AngelScriptBehaviourInstance(AngelScriptRuntime* pSystem, SR_UTILS_NS::StringAtom name)
        : m_pRuntime(pSystem), m_name(name)
    {
        m_meta.name = name;
    }

    AngelScriptBehaviourInstance::~AngelScriptBehaviourInstance() {
        m_meta.properties.clear();
        m_defaultPropertyState.clear();

        SRAssert2(m_contextDepth == 0, "AngelScriptBehaviourInstance::~AngelScriptBehaviourInstance() : cannot destroy an executing behaviour!");

        if (m_pCollisionData) {
            m_pCollisionData->Release();
            m_pCollisionData = nullptr;
        }

        if (m_pObject) {
            m_pObject->Release();
        }
    }

    void AngelScriptBehaviourInstance::SetInstance(asIScriptObject* pObject) {
        SR_TRACY_ZONE;
        m_defaultPropertyState.clear();
        SR_UTILS_NS::SRASerializer reloadSerializer;
        SR_UTILS_NS::RawPointerHolder<SR_UTILS_NS::IDeserializer> reloadData;

        if (m_pObject) {
            AngelScriptObjectGraph graph(m_pObject);
            m_reloadValues.clear();
            m_reloadTypes.clear();

            for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
                if (IsSceneField(m_pObject->GetPropertyName(i)) || IsConstField(m_pObject, i)) {
                    continue;
                }

                auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, i);

                if (value) {
                    m_reloadTypes.insert(m_pObject->GetPropertyName(i), SR_UTILS_NS::String(m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(i), true)));
                    if (AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo())) {
                        if (CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                            reloadSerializer.BeginObject(SR_UTILS_NS::SerializationId::CreateFromCStr(m_pObject->GetPropertyName(i)));
                            SaveAngelScriptValue(value, reloadSerializer);
                            reloadSerializer.EndObject();
                        }
                    }
                    else {
                        m_reloadValues.insert(m_pObject->GetPropertyName(i), m_pRuntime->GetBindings()->CopyValue(value));
                    }
                }
            }
            reloadData = reloadSerializer.CreateDeserializer();
        }

        SRAssert2(m_contextDepth == 0, "AngelScriptBehaviourInstance::SetInstance() : cannot replace an executing behaviour!");

        m_meta.properties.clear();
        m_eventMethods.clear();

        if (m_pObject) {
            m_pObject->Release();
        }

        m_pObject = pObject;
        m_sceneFieldsInitialized = false;
        CacheCallbacks();
        CapturePropertyState();

        if (m_pObject) {
            AngelScriptObjectGraph graph(m_pObject);
            SetSceneObject(m_sceneObject);
            RefreshProperties();

            if (reloadData) {
                for (auto&& entry : m_reloadTypes) {
                    if (reloadData->BeginObject(SR_UTILS_NS::SerializationId::CreateFromCStr(entry.first.c_str()))) {
                        if (!PreloadAngelScriptValue(m_pRuntime->GetBindings(), m_pObject->GetObjectType()->GetModule(), entry.second, *reloadData)) {
                            SR_ERROR("AngelScriptBehaviourInstance::SetInstance() : failed to preload script property {}.", entry.first);
                        }
                        reloadData->EndObject();
                    }
                }
            }

            for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
                if (IsConstField(m_pObject, i)) {
                    continue;
                }

                auto found = m_reloadValues.find(m_pObject->GetPropertyName(i));
                auto type = m_reloadTypes.find(m_pObject->GetPropertyName(i));

                if (reloadData && type != m_reloadTypes.end() &&
                    type->second == m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(i), true)) {
                    auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, i);
                    if (value && AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo()) &&
                        reloadData->BeginObject(SR_UTILS_NS::SerializationId::CreateFromCStr(m_pObject->GetPropertyName(i)))) {
                        if (!LoadAngelScriptValue(value, *reloadData)) {
                            SR_ERROR("AngelScriptBehaviourInstance::SetInstance() : failed to restore script property {}.", m_pObject->GetPropertyName(i));
                        }
                        reloadData->EndObject();
                    }
                }

                if (found != m_reloadValues.end() && type != m_reloadTypes.end() &&
                    type->second == m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(i), true)) {
                    m_pRuntime->GetBindings()->WriteProperty(m_pObject, i, found->second);
                }
            }

            m_reloadValues.clear();
            m_reloadTypes.clear();
        }
    }

    void AngelScriptBehaviourInstance::CacheCallbacks() {
        SR_TRACY_ZONE;

        static const char* pDeclarations[] = {
            "void Awake()",
            "void Start()",
            "void OnEnable()",
            "void OnDisable()",
            "void OnAttached()",
            "void OnDetached()",
            "void OnDestroy()",
            "void FixedUpdate()",
            "void Update(float)",
            "bool ExecuteInEditMode() const",
            "void OnCollisionEnter(ScriptCollisionData@)",
            "void OnCollisionStay(ScriptCollisionData@)",
            "void OnCollisionExit(ScriptCollisionData@)",
            "void OnTriggerEnter(ScriptCollisionData@)",
            "void OnTriggerStay(ScriptCollisionData@)",
            "void OnTriggerExit(ScriptCollisionData@)",
            "void OnAnimationStateEnter(const String &in)",
            "void OnAnimationStateExit(const String &in)",
            "void OnAnimationEvent(const String &in, const String &in)",
            "void OnNavigationArrived()",
            "void OnNavigationFailed()",
            "void OnNavigationLinkReached()",
        };

        for (uint32_t i = 0; i < static_cast<uint32_t>(Callback::Count); ++i) {
            m_pMethods[i] = m_pObject ? m_pObject->GetObjectType()->GetMethodByDecl(pDeclarations[i]) : nullptr;
        }

        if (!m_pObject) {
            return;
        }

        auto&& pType = m_pObject->GetObjectType();
        for (uint32_t i = 0; i < pType->GetMethodCount(); ++i) {
            auto&& pMethod = pType->GetMethodByIndex(i);
            if (pMethod->GetReturnTypeId() == asTYPEID_VOID && pMethod->GetParamCount() == 0) {
                m_eventMethods.insert(SR_UTILS_NS::StringAtom(pMethod->GetName()), pMethod);
            }
        }

        const auto editIndex = static_cast<uint32_t>(Callback::ExecuteInEditMode);

        if (!m_pMethods[editIndex]) {
            m_pMethods[editIndex] = m_pObject->GetObjectType()->GetMethodByDecl("bool ExecuteInEditMode()");
        }

        static const char* pCollisionDeclarations[] = {
            "void OnCollisionEnter()",
            "void OnCollisionStay()",
            "void OnCollisionExit()",
            "void OnTriggerEnter()",
            "void OnTriggerStay()",
            "void OnTriggerExit()",
        };

        for (uint32_t i = 0; i < 6; ++i) {
            const auto index = static_cast<uint32_t>(Callback::OnCollisionEnter) + i;
            m_typedCollisions[i] = m_pMethods[index] != nullptr;

            if (!m_pMethods[index]) {
                m_pMethods[index] = m_pObject->GetObjectType()->GetMethodByDecl(pCollisionDeclarations[i]);
            }
        }
    }

    bool AngelScriptBehaviourInstance::Invoke(Callback callback, const void* pArgument, bool floating, bool* pReturnValue) const {
        if (!m_pObject) {
            return false;
        }

        auto&& pMethod = m_pMethods[static_cast<uint32_t>(callback)];

        if (!pMethod) {
            return true;
        }

        return ExecuteMethod(pMethod, pArgument, floating, pReturnValue);
    }

    bool AngelScriptBehaviourInstance::InvokeEvent(SR_UTILS_NS::StringAtom method) {
        SR_TRACY_ZONE;
        if (!m_pObject || method.empty()) {
            SR_ERROR("AngelScriptBehaviourInstance::InvokeEvent() : unavailable target or empty method on {}", m_name);
            return false;
        }

        const auto found = m_eventMethods.find(method);

        if (found == m_eventMethods.end() || !found->second) {
            SR_ERROR("AngelScriptBehaviourInstance::InvokeEvent() : expected void {}() on {}", method, m_name);
            return false;
        }

        return ExecuteMethod(found->second);
    }

    bool AngelScriptBehaviourInstance::ExecuteMethod(asIScriptFunction* pMethod, const void* pArgument, bool floating, bool* pReturnValue) const {
        SR_TRACY_ZONE;
        auto&& pContext = m_pRuntime->AcquireContext();

        if (!pContext) {
            return false;
        }

        ++m_contextDepth;

        bool result = pContext->Prepare(pMethod) >= 0 && pContext->SetObject(m_pObject) >= 0;

        if (result && pArgument) {
            result = floating ? pContext->SetArgFloat(0, *static_cast<const float_t*>(pArgument)) >= 0 :
                pContext->SetArgObject(0, const_cast<void*>(pArgument)) >= 0;
        }

        if (result) {
            result = m_pRuntime->Execute(pContext);
            if (result && pReturnValue) {
                *pReturnValue = pContext->GetReturnByte() != 0;
            }
        }

        m_pRuntime->ReleaseContext(pContext);

        --m_contextDepth;

        return result;
    }

    bool AngelScriptBehaviourInstance::ExecuteInEditMode() const {
        bool result = false;
        Invoke(Callback::ExecuteInEditMode, nullptr, false, &result);
        return result;
    }

    void AngelScriptBehaviourInstance::SetSceneObject(const SR_UTILS_NS::SceneObject::Ptr& object) {
        if (m_sceneFieldsInitialized && m_sceneObject == object) {
            return;
        }

        m_sceneObject = object;
        if (!m_pObject) {
            return;
        }

        m_sceneFieldsInitialized = true;

        const auto gameObject = object ? object.DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();

        for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
            const SR_UTILS_NS::StringView name(m_pObject->GetPropertyName(i));

            if (name == "sceneObject") {
                m_pRuntime->GetBindings()->WriteProperty(m_pObject, i, SR_UTILS_NS::Reflection::Value::Create(SR_UTILS_NS::SceneObject::Ptr(object)));
            }
            else if (name == "gameObject") {
                m_pRuntime->GetBindings()->WriteProperty(m_pObject, i, SR_UTILS_NS::Reflection::Value::Create(SR_UTILS_NS::GameObject::Ptr(gameObject)));
            }
            else if (name == "transform") {
                m_pRuntime->GetBindings()->WriteProperty(m_pObject, i, SR_UTILS_NS::Reflection::Value::Create(gameObject ? gameObject->GetTransform() : SR_UTILS_NS::Transform::Ptr()));
            }
        }
    }

    void AngelScriptBehaviourInstance::RefreshProperties() {
        SR_TRACY_ZONE;

        auto&& pBindings = m_pRuntime->GetBindings();

        for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
            bool isPrivate = false, isProtected = false;
            m_pObject->GetObjectType()->GetProperty(i, nullptr, nullptr, &isPrivate, &isProtected);

            if (isPrivate || isProtected || IsSceneField(m_pObject->GetPropertyName(i))) {
                continue;
            }

            auto value = pBindings->ReadProperty(m_pObject, i);

            if (!value || !CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                continue;
            }

            SR_UTILS_NS::Reflection::Property property;
            property.SetName(m_pObject->GetPropertyName(i));

            if (IsConstField(m_pObject, i)) {
                property.SetPublicity(SR_UTILS_NS::PropertyPublicity::ReadOnly);
            }

            property.SetTypeInfo(&value.GetTypeInfo());
            // Script defaults can construct new objects and retain a graph outside the VM's GC.
            if (!AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo())) {
                property.SetDefaultValue(value.Copy());

                /// Значения со скриптовыми объектами внутри движок не умеет копировать в байты (репликация)
                if (auto&& pTags = m_pRuntime->GetFieldTags(m_name, i)) {
                    for (auto&& tag : *pTags) {
                        property.AddTag(tag.name, tag.argument.ToStringView());
                    }
                }
            }
            property.SetDynamicGetter([i](SR_UTILS_NS::SRClass* pOwner) {
                auto&& pInstance = static_cast<AngelScriptBehaviourInstance*>(pOwner);

                return pInstance->m_pRuntime->GetBindings()->ReadProperty(pInstance->m_pObject, i);
            });
            property.SetDynamicSetter([i](SR_UTILS_NS::SRClass* pOwner, const SR_UTILS_NS::Reflection::Value& changed) {
                auto&& pInstance = static_cast<AngelScriptBehaviourInstance*>(pOwner);

                if (!pInstance->m_pRuntime->GetBindings()->WriteProperty(pInstance->m_pObject, i, changed)) {
                    SR_WARN("AngelScriptBehaviourInstance::RefreshProperties() : AngelScript: incompatible property value: {}", pInstance->m_pObject->GetPropertyName(i));
                }
            });
            m_meta.properties.emplace_back(std::move(property));
        }
    }

    void AngelScriptBehaviourInstance::CapturePropertyState() {
        SR_TRACY_ZONE;
        if (!m_pObject) {
            return;
        }

        SR_HTYPES_NS::FlatHashMap<const void*, uint64_t> objects;
        objects[m_pObject] = 1;
        for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
            if (IsSceneField(m_pObject->GetPropertyName(i)) || IsConstField(m_pObject, i)) {
                continue;
            }

            auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, i);
            if (!value || !CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                continue;
            }

            m_defaultPropertyState[i].Capture(value.AsRef(), objects);
        }
    }

    void AngelScriptBehaviourInstance::Save(SR_UTILS_NS::ISerializer& serializer) const {
        if (!m_pObject) {
            return;
        }

        SR_HTYPES_NS::FlatHashMap<const void*, uint64_t> objects;
        SR_UTILS_NS::Vector<bool> defaultProperties(m_pObject->GetPropertyCount(), false);
        bool scriptPropertiesChanged = serializer.IsWriteDefaults();
        if (!serializer.IsWriteDefaults()) {
            objects[m_pObject] = 1;
            for (auto&& entry : m_defaultPropertyState) {
                auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, entry.first);
                defaultProperties[entry.first] = value && entry.second.Matches(value.AsRef(), objects);
                if (value && AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo()) && !defaultProperties[entry.first]) {
                    scriptPropertiesChanged = true;
                }
            }
        }

        AngelScriptObjectGraph graph(m_pObject);

        SR_UTILS_NS::Vector<uint32_t> scriptProperties;

        for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
            if (IsSceneField(m_pObject->GetPropertyName(i)) || IsConstField(m_pObject, i)) {
                continue;
            }

            auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, i);

            if (!value || !CanSerializeAngelScriptValue(value.GetTypeInfo())) {
                continue;
            }

            const auto id = SR_UTILS_NS::SerializationId::CreateFromCStr(m_pObject->GetPropertyName(i));
            if (!serializer.IsWriteDefaults()) {
                if (AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo())) {
                    if (!scriptPropertiesChanged) {
                        continue;
                    }
                }
                else {
                    if (defaultProperties[i]) {
                        continue;
                    }
                }
            }
            serializer.BeginObject(id);
            SR_UTILS_NS::String signature;
            SR_UTILS_NS::Reflection::SaveTypeInfo(signature, &value.GetTypeInfo());
            serializer.WriteString(signature, SR_UTILS_NS::SerializationId::Create("type"));
            serializer.WriteString(m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(i), true), SR_UTILS_NS::SerializationId::Create("scriptType"));
            SaveAngelScriptValue(value, serializer);
            serializer.EndObject();
            if (AngelScriptBindingHelpers::ContainsScriptType(value.GetTypeInfo())) {
                scriptProperties.emplace_back(i);
            }
        }
        if (!scriptProperties.empty()) {
            serializer.BeginArray(scriptProperties.size(), SR_UTILS_NS::SerializationId::Create("__sr_script_properties"));
            for (auto&& index : scriptProperties) {
                serializer.BeginItem(SR_UTILS_NS::SerializationId::Create("property"));
                serializer.WriteString(m_pObject->GetPropertyName(index), SR_UTILS_NS::SerializationId::Create("name"));
                serializer.WriteString(m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(index), true), SR_UTILS_NS::SerializationId::Create("scriptType"));
                serializer.EndItem();
            }
            serializer.EndArray();
        }
    }

    bool AngelScriptBehaviourInstance::Load(SR_UTILS_NS::IDeserializer& deserializer) {
        if (!m_pObject) {
            return false;
        }

        AngelScriptObjectGraph graph(m_pObject);

        bool result = true;

        if (deserializer.HasKey(SR_UTILS_NS::SerializationId::Create("__sr_script_properties"))) {
            SR_UTILS_NS::Vector<SR_UTILS_NS::Pair<SR_UTILS_NS::String, SR_UTILS_NS::String>> properties;
            const auto count = deserializer.BeginArray(SR_UTILS_NS::SerializationId::Create("__sr_script_properties"));
            for (uint32_t i = 0; i < count; ++i) {
                if (!deserializer.BeginItem(SR_UTILS_NS::SerializationId::Create("property"), i)) {
                    result = false;
                    break;
                }
                SR_UTILS_NS::String name, declaration;
                deserializer.ReadString(name, SR_UTILS_NS::SerializationId::Create("name"));
                deserializer.ReadString(declaration, SR_UTILS_NS::SerializationId::Create("scriptType"));
                properties.emplace_back(std::move(name), std::move(declaration));
                deserializer.EndItem();
            }
            if (count > 0) {
                deserializer.EndArray();
            }
            for (auto&& entry : properties) {
                if (deserializer.BeginObject(SR_UTILS_NS::SerializationId::CreateFromCStr(entry.first.c_str()))) {
                    result &= PreloadAngelScriptValue(m_pRuntime->GetBindings(), m_pObject->GetObjectType()->GetModule(), entry.second, deserializer);
                    deserializer.EndObject();
                }
            }
        }

        for (uint32_t i = 0; i < m_pObject->GetPropertyCount(); ++i) {
            if (IsSceneField(m_pObject->GetPropertyName(i)) || IsConstField(m_pObject, i)) {
                continue;
            }

            const auto id = SR_UTILS_NS::SerializationId::CreateFromCStr(m_pObject->GetPropertyName(i));

            if (!deserializer.BeginObject(id)) {
                continue;
            }

            auto value = m_pRuntime->GetBindings()->ReadProperty(m_pObject, i);
            SR_UTILS_NS::String signature, scriptType;
            deserializer.ReadString(signature, SR_UTILS_NS::SerializationId::Create("type"));
            deserializer.ReadString(scriptType, SR_UTILS_NS::SerializationId::Create("scriptType"));

            /// сигнатура могла быть сохранена в старом формате, поэтому сравниваются разобранные типы, а не строки
            const bool isSameType = value && (AngelScriptBindingHelpers::ContainsRuntimeStorage(value.GetTypeInfo()) ||
                SR_UTILS_NS::Reflection::LoadTypeInfo(signature) == &value.GetTypeInfo());

            if (isSameType && scriptType == m_pRuntime->GetEngine()->GetTypeDeclaration(m_pObject->GetPropertyTypeId(i), true)) {
                result &= CanSerializeAngelScriptValue(value.GetTypeInfo()) && LoadAngelScriptValue(value, deserializer) && m_pRuntime->GetBindings()->WriteProperty(m_pObject, i, value);
            }

            deserializer.EndObject();
        }

        return result;
    }

    void AngelScriptBehaviourInstance::InvokeCollision(Callback callback, const SR_UTILS_NS::CollisionData& data) {
        SR_TRACY_ZONE;

        const auto index = static_cast<uint32_t>(callback);

        if (!m_pObject || !m_pMethods[index]) {
            return;
        }

        if (m_typedCollisions[index - static_cast<uint32_t>(Callback::OnCollisionEnter)]) {
            /// скрипт сохранил ссылку на прошлые данные (или это вложенный вызов) - перезаписывать нельзя
            if (m_pCollisionData && m_pCollisionData->references > 1) {
                m_pCollisionData->Release();
                m_pCollisionData = nullptr;
            }

            if (!m_pCollisionData) {
                m_pCollisionData = m_pRuntime->GetBindings()->Wrap(SR_UTILS_NS::Reflection::Value::Create(ScriptCollisionData()));
            }

            if (!m_pCollisionData) {
                return;
            }

            auto&& pSnapshot = m_pCollisionData->value.Cast<ScriptCollisionData>();
            pSnapshot->point = data.point;
            pSnapshot->impulse = data.impulse;

            Invoke(callback, m_pCollisionData);

            return;
        }

        Invoke(callback);
    }

    void AngelScriptBehaviourInstance::OnCollisionEnter(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnCollisionEnter, data);
    }

    void AngelScriptBehaviourInstance::OnCollisionStay(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnCollisionStay, data);
    }

    void AngelScriptBehaviourInstance::OnCollisionExit(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnCollisionExit, data);
    }

    void AngelScriptBehaviourInstance::OnTriggerEnter(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnTriggerEnter, data);
    }

    void AngelScriptBehaviourInstance::OnTriggerStay(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnTriggerStay, data);
    }

    void AngelScriptBehaviourInstance::OnTriggerExit(const SR_UTILS_NS::CollisionData& data) {
        InvokeCollision(Callback::OnTriggerExit, data);
    }

    void AngelScriptBehaviourInstance::OnAnimationStateEnter(SR_UTILS_NS::StringAtom stateName) {
        InvokeWithStrings(Callback::OnAnimationStateEnter, stateName, nullptr);
    }

    void AngelScriptBehaviourInstance::OnAnimationStateExit(SR_UTILS_NS::StringAtom stateName) {
        InvokeWithStrings(Callback::OnAnimationStateExit, stateName, nullptr);
    }

    void AngelScriptBehaviourInstance::OnAnimationEvent(SR_UTILS_NS::StringAtom name, SR_UTILS_NS::StringAtom payload) {
        InvokeWithStrings(Callback::OnAnimationEvent, name, &payload);
    }

    void AngelScriptBehaviourInstance::InvokeWithStrings(Callback callback, SR_UTILS_NS::StringAtom first, const SR_UTILS_NS::StringAtom* pSecond) const {
        auto&& pMethod = m_pMethods[static_cast<uint32_t>(callback)];
        if (!m_pObject || !pMethod) {
            return;
        }

        SR_TRACY_ZONE;

        auto&& pContext = m_pRuntime->AcquireContext();
        if (!pContext) {
            return;
        }

        /// параметр скрипта const String &in передаётся адресом строки; буфер занят, пока вызов из него не вернулся
        const bool isNested = m_isStringArgumentBusy;
        SR_UTILS_NS::String nestedArgument;
        SR_UTILS_NS::String nestedSecondArgument;
        SR_UTILS_NS::String& argument = isNested ? nestedArgument : m_stringArgument;
        SR_UTILS_NS::String& secondArgument = isNested ? nestedSecondArgument : m_secondStringArgument;
        argument = first;
        if (pSecond) {
            secondArgument = *pSecond;
        }
        m_isStringArgumentBusy = true;

        ++m_contextDepth;

        if (pContext->Prepare(pMethod) >= 0 && pContext->SetObject(m_pObject) >= 0 && pContext->SetArgAddress(0, &argument) >= 0 &&
            (!pSecond || pContext->SetArgAddress(1, &secondArgument) >= 0)
        ) {
            m_pRuntime->Execute(pContext);
        }

        m_pRuntime->ReleaseContext(pContext);

        --m_contextDepth;

        m_isStringArgumentBusy = isNested;
    }
}

#endif // SR_ENGINE_ANGELSCRIPT_SUPPORT
