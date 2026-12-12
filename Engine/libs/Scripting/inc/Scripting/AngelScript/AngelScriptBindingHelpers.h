//
// Created by Codex on 13.11.2026.
//

#ifndef SR_ENGINE_SCRIPTING_ANGELSCRIPTBINDINGHELPERS_H
#define SR_ENGINE_SCRIPTING_ANGELSCRIPTBINDINGHELPERS_H

#if defined(SR_ENGINE_ANGELSCRIPT_SUPPORT)

#include <Scripting/AngelScript/AngelScriptBindings.h>

namespace SR_SCRIPTING_NS::AngelScriptBindingHelpers {
    /// аргументы InvokeDirect хранятся на стеке
    static constexpr uint32_t DirectCallMaxParams = 16;
    static constexpr uint32_t DirectCallTemporarySize = 16;

    void Exception(const char* pMessage);
    void RejectTemplate(asIScriptGeneric* pCall);
    void ValidateReference(asIScriptGeneric* pCall);
    void ConstructReference(asIScriptGeneric* pCall);
    bool Primitive(const SR_UTILS_NS::Reflection::TypeInfo& info);
    bool ContainsScriptType(const SR_UTILS_NS::Reflection::TypeInfo& info);
    bool ContainsRuntimeStorage(const SR_UTILS_NS::Reflection::TypeInfo& info);
    asQWORD MathScalarFlags(const SR_UTILS_NS::Reflection::TypeInfo& info);
    SR_UTILS_NS::String PrimitiveName(const SR_UTILS_NS::Reflection::TypeInfo& info);
    SR_UTILS_NS::String StorageIdentifier(const SR_UTILS_NS::Reflection::TypeInfo& info);
    bool HasBorrowedView(const SR_UTILS_NS::Reflection::TypeInfo& info);
    SR_UTILS_NS::String Identifier(const SR_UTILS_NS::Reflection::TypeInfo& info);
    /// Встроенный скалярный тип для примитивного typeId AngelScript, nullptr для остальных
    const SR_UTILS_NS::Reflection::TypeInfo* GetPrimitiveTypeInfo(int32_t typeId);
    /// Число нативного enum по размеру из TypeInfo, без поиска рефлектора. false - тип не разрешён
    bool ReadNativeEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, const void* pNative, int64_t& number);
    bool WriteNativeEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, int64_t number, void* pNative);
    /// enum из скриптового представления (int32 или int64) в нативное хранилище
    bool ReadEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, const void* pScript, void* pNative);
    /// enum из нативного хранилища в скриптовое представление (int32 или int64)
    bool WriteEnum(const SR_UTILS_NS::Reflection::TypeInfo& info, const void* pNative, void* pScript);
    void AddRef(asIScriptGeneric* pCall);
    void Release(asIScriptGeneric* pCall);
    SR_UTILS_NS::Reflection::Value ShareObject(SR_UTILS_NS::SRClass* pObject);
    void Construct(asIScriptGeneric* pCall);
    void ConstructValue(asIScriptGeneric* pCall);
    void CopyConstructValue(asIScriptGeneric* pCall);
    void ListConstructValue(asIScriptGeneric* pCall);
    void ConstructStringValue(asIScriptGeneric* pCall);
    void ConvertToStringView(asIScriptGeneric* pCall);
    void DestructValue(asIScriptGeneric* pCall);
    void AssignValue(asIScriptGeneric* pCall);
    void Assign(asIScriptGeneric* pCall);
    void Cast(asIScriptGeneric* pCall);
    void MathComponent(asIScriptGeneric* pCall);
    void Invoke(asIScriptGeneric* pCall);
    /// Invoke без Reflection::Value для методов, отобранных AngelScriptBindings::IsDirectCall
    void InvokeDirect(asIScriptGeneric* pCall);
    void GetProperty(asIScriptGeneric* pCall);
    void SetProperty(asIScriptGeneric* pCall);
    void Container(asIScriptGeneric* pCall);
    void Wrapper(asIScriptGeneric* pCall);
    void SingletonInstance(asIScriptGeneric* pCall);
    /// bool GetComponent(?&out) / GetOrCreateComponent(?&out): тип компонента - тип переданного хендла
    void GetComponentByHandle(asIScriptGeneric* pCall);
    void GetOrCreateComponentByHandle(asIScriptGeneric* pCall);
}

#endif

#endif
