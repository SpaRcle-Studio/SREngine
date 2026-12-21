//
// Created by Monika on 21.12.2026.
//

#include <Scripting/AngelScript/AngelScriptPredefined.h>

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBindings.h>
#include <Scripting/AngelScript/AngelScriptSourceHelpers.h>

#include <Utils/TypeTraits/Factory.h>
#include <Utils/Types/SortedVector.h>
#include <Utils/Memory/MemoryLiterals.h>

namespace SR_SCRIPTING_NS::AngelScriptPredefined {
    SR_UTILS_NS::String BuildBehaviourDeclaration() {
        SR_UTILS_NS::String declaration = "class ScriptBehaviour : IBehaviour {\n";

        struct SceneField {
            const char* pType = nullptr;
            const char* pField = nullptr;
        };

        static const SceneField sceneFields[] = {
            { "SceneObject", "sceneObject" },
            { "GameObject", "gameObject" },
            { "Transform", "transform" },
        };

        for (auto&& sceneField : sceneFields) {
            if (auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(sceneField.pType)) {
                declaration += SR_UTILS_NS::String(pMeta->GetFactoryName());
                declaration += "@ ";
                declaration += sceneField.pField;
                declaration += ";\n";
            }
        }

        declaration += "}\n";

        return declaration;
    }

    SR_UTILS_NS::String Build(asIScriptEngine* pEngine, const AngelScriptBindings& bindings, const SR_UTILS_NS::String& behaviourDeclaration) {
        SR_TRACY_ZONE;

        SR_UTILS_NS::String api;
        SR_UTILS_NS::Vector<asITypeInfo*> objectTypes;
        SR_UTILS_NS::SortedVector<int32_t> exportedTypes;
        SR_UTILS_NS::String tmpBuffer;
        tmpBuffer.reserve(128);
        api.reserve(512_KiB);
        api += "// Generated from the registered AngelScript API. Do not edit.\n\n";

        auto openNamespace = [&api](const char* pNamespace) {
            if (pNamespace && *pNamespace) {
                api += "namespace ";
                api += pNamespace;
                api += " {\n";
            }
        };
        auto closeNamespace = [&api](const char* pNamespace) {
            if (pNamespace && *pNamespace) {
                api += "}\n";
            }
            api += "\n";
        };

        for (uint32_t i = 0; i < pEngine->GetEnumCount(); ++i) {
            auto&& pType = pEngine->GetEnumByIndex(i);
            openNamespace(pType->GetNamespace());
            api += "enum ";
            api += pType->GetName();
            if (pType->GetUnderlyingTypeId() != asTYPEID_INT32) {
                api += " : ";
                api += pEngine->GetTypeDeclaration(pType->GetUnderlyingTypeId());
            }
            api += " {\n";
            for (uint32_t j = 0; j < pType->GetEnumValueCount(); ++j) {
                asINT64 value = 0;
                const auto name = pType->GetEnumValueByIndex(j, &value);
                SR_UTILS_NS::FormatTo(api, "    {} = {},\n", name, value);
            }
            api += "}\n";
            closeNamespace(pType->GetNamespace());
        }

        objectTypes.reserve(pEngine->GetObjectTypeCount() + bindings.GetTypes().size());
        exportedTypes.reserve(objectTypes.capacity());

        for (uint32_t i = 0; i < pEngine->GetObjectTypeCount(); ++i) {
            auto&& pType = pEngine->GetObjectTypeByIndex(i);
            objectTypes.emplace_back(pType);
            exportedTypes.insert(pType->GetTypeId());
        }
        for (auto&& pBindingType : bindings.GetTypes()) {
            auto&& pType = pEngine->GetTypeInfoById(pBindingType->scriptTypeId);
            if (pType && pBindingType->pTypeInfo->kind != SR_UTILS_NS::Reflection::TypeKind::Enum && exportedTypes.insert(pType->GetTypeId())) {
                objectTypes.emplace_back(pType);
            }
        }

        for (auto&& pType : objectTypes) {
            openNamespace(pType->GetNamespace());
            api += "class ";
            api += pEngine->GetTypeDeclaration(pType->GetTypeId(), false);
            bool hasBase = false;
            if (auto&& pBase = pType->GetBaseType()) {
                api += " : ";
                api += pEngine->GetTypeDeclaration(pBase->GetTypeId(), true);
                hasBase = true;
            }
            for (uint32_t j = 0; j < pType->GetInterfaceCount(); ++j) {
                api += hasBase ? ", " : " : ";
                api += pEngine->GetTypeDeclaration(pType->GetInterface(j)->GetTypeId(), true);
                hasBase = true;
            }
            api += " {\n";
            for (uint32_t j = 0; j < pType->GetFactoryCount(); ++j) {
                tmpBuffer = pType->GetFactoryByIndex(j)->GetDeclaration(false, true, true);
                const auto params = tmpBuffer.find('(');
                if (params != SR_UTILS_NS::String::npos) {
                    api += "    ";
                    api += pType->GetName();
                    api += tmpBuffer.ToStringView().substr(params);
                    api += ";\n";
                }
            }
            for (uint32_t j = 0; j < pType->GetBehaviourCount(); ++j) {
                asEBehaviours behaviour;
                auto&& pFunction = pType->GetBehaviourByIndex(j, &behaviour);
                if (behaviour == asBEHAVE_CONSTRUCT || behaviour == asBEHAVE_DESTRUCT) {
                    api += "    ";
                    api += pFunction->GetDeclaration(false, true, true);
                    api += ";\n";
                }
            }
            for (uint32_t j = 0; j < pType->GetMethodCount(); ++j) {
                auto&& pMethod = pType->GetMethodByIndex(j);
                api += "    ";
                api += pMethod->GetDeclaration(false, true, true);
                api += pMethod->IsProperty() ? " property;\n" : ";\n";
            }
            for (uint32_t j = 0; j < pType->GetPropertyCount(); ++j) {
                api += "    ";
                api += pType->GetPropertyDeclaration(j, true);
                api += ";\n";
            }
            for (uint32_t j = 0; j < pType->GetChildFuncdefCount(); ++j) {
                api += "    funcdef ";
                api += pType->GetChildFuncdef(j)->GetFuncdefSignature()->GetDeclaration(false, true, true);
                api += ";\n";
            }
            api += "}\n";
            closeNamespace(pType->GetNamespace());
        }

        for (uint32_t i = 0; i < pEngine->GetTypedefCount(); ++i) {
            auto&& pType = pEngine->GetTypedefByIndex(i);
            openNamespace(pType->GetNamespace());
            api += "typedef ";
            api += pEngine->GetTypeDeclaration(pType->GetUnderlyingTypeId(), true);
            api += " ";
            api += pType->GetName();
            api += ";\n";
            closeNamespace(pType->GetNamespace());
        }
        for (uint32_t i = 0; i < pEngine->GetFuncdefCount(); ++i) {
            auto&& pType = pEngine->GetFuncdefByIndex(i);
            if (pType->GetParentType()) {
                continue;
            }
            openNamespace(pType->GetNamespace());
            api += "funcdef ";
            api += pType->GetFuncdefSignature()->GetDeclaration(false, true, true);
            api += ";\n";
            closeNamespace(pType->GetNamespace());
        }
        for (uint32_t i = 0; i < pEngine->GetGlobalFunctionCount(); ++i) {
            auto&& pFunction = pEngine->GetGlobalFunctionByIndex(i);
            openNamespace(pFunction->GetNamespace());
            api += pFunction->GetDeclaration(false, false, true);
            api += ";\n";
            closeNamespace(pFunction->GetNamespace());
        }
        for (uint32_t i = 0; i < pEngine->GetGlobalPropertyCount(); ++i) {
            const char* pName = nullptr;
            const char* pNamespace = nullptr;
            int32_t typeId = 0;
            bool isConst = false;
            pEngine->GetGlobalPropertyByIndex(i, &pName, &pNamespace, &typeId, &isConst);
            openNamespace(pNamespace);
            if (isConst) {
                api += "const ";
            }
            api += pEngine->GetTypeDeclaration(typeId, true);
            api += " ";
            api += pName;
            api += ";\n";
            closeNamespace(pNamespace);
        }
        api += behaviourDeclaration;

        return api;
    }

    SR_UTILS_NS::String BuildStandalone() {
        SR_TRACY_ZONE;

        auto&& pEngine = asCreateScriptEngine();
        if (!pEngine) {
            SR_ERROR("AngelScriptPredefined::BuildStandalone() : failed to create the AngelScript engine.");
            return SR_UTILS_NS::String();
        }

        AngelScriptSourceHelpers::ConfigureEngine(pEngine);

        SR_UTILS_NS::String api;
        {
            AngelScriptBindings bindings(pEngine);
            if (bindings.RegisterFactory()) {
                api = Build(pEngine, bindings, BuildBehaviourDeclaration());
            }
            else {
                SR_ERROR("AngelScriptPredefined::BuildStandalone() : API registration failed.");
            }
            pEngine->ShutDownAndRelease();
        }

        return api;
    }
}

#endif
