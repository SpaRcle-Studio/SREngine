//
// Created by Monika on 22.08.2026.
//

#include <Engine/GUI/FluxEditor/FluxNodeLayout.h>

#include <Utils/Common/EnumReflector.h>
#include <Utils/FileSystem/Path.h>
#include <Utils/Reflection/Method.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Value.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/TypeTraits/Factory.h>

namespace SR_CORE_GUI_NS {
    namespace {
        FluxPinLayout& AddPin(SR_UTILS_NS::Vector<FluxPinLayout>& pins, SR_UTILS_NS::StringView name, const bool isFlow = false) {
            auto&& pin = pins.emplace_back();
            pin.name = name;
            pin.isFlow = isFlow;
            return pin;
        }

        /// Количество пинов аргументов вызова. Если метод не найден, то показываем занятые пины плюс
        /// один свободный, чтобы можно было подключить следующий аргумент
        SR_NODISCARD uint32_t GetArgumentsCount(const SR_FLUX_NS::FluxGraph& graph, const uint32_t nodeId, const uint32_t firstArgumentPin) {
            const auto& node = *graph.GetNode(nodeId);

            if (auto&& pMethod = node.GetCallable().FindMethodMeta()) {
                return pMethod->GetParamsCount();
            }

            const uint32_t maxPin = graph.GetMaxInputPin(nodeId);
            return maxPin >= firstArgumentPin ? (maxPin - firstArgumentPin) + 2 : 1;
        }

        /// Тип класса, зарегистрированного в фабрике. Нужен редактору, чтобы подсветить совместимость пинов
        SR_NODISCARD const SR_UTILS_NS::Reflection::TypeInfo* GetClassTypeInfo(const SR_UTILS_NS::StringAtom className) {
            SR_UTILS_NS::Reflection::TypeInfoKey key;
            key.kind = SR_UTILS_NS::Reflection::TypeKind::Object;
            key.name = className;
            auto&& pTypeInfo = SR_UTILS_NS::Reflection::ResolveTypeInfo(key);
            return pTypeInfo->IsResolved() ? pTypeInfo : nullptr;
        }

        void AddArgumentPins(SR_UTILS_NS::Vector<FluxPinLayout>& pins, const SR_UTILS_NS::Reflection::Method* pMethod) {
            if (!pMethod) {
                return;
            }
            for (uint32_t i = 0; i < pMethod->GetParamsCount(); ++i) {
                AddPin(pins, pMethod->GetParam(i).name.ToStringView()).pTypeInfo = pMethod->GetParam(i).pTypeInfo;
            }
        }

        /// Аргумент, принимаемый по неконстантной ссылке, вызов может изменить, поэтому узел
        /// публикует его новое значение отдельным выходным пином. Порядок обязан совпадать
        /// с GetFluxOutArgumentPin, иначе редактор и компилятор разойдутся в нумерации
        /// переменные объявлены в графе-владельце, тела функций работают с ними же
        SR_NODISCARD const SR_UTILS_NS::Reflection::Value* FindVariable(const SR_FLUX_NS::FluxGraph& root, const SR_UTILS_NS::StringAtom name) {
            auto&& variables = root.GetVariables();
            auto&& pIt = variables.find(name);
            return pIt != variables.end() ? &pIt->second : nullptr;
        }

        void AddParameterPins(SR_UTILS_NS::Vector<FluxPinLayout>& pins, const SR_UTILS_NS::Vector<SR_FLUX_NS::FluxFunctionParameter>& parameters) {
            for (auto&& parameter : parameters) {
                auto&& value = parameter.GetValue();
                AddPin(pins, parameter.GetName().ToStringView()).pTypeInfo = value.IsValid() ? &value.GetTypeInfo() : nullptr;
            }
        }

        void AddNativePins(SR_UTILS_NS::Vector<FluxPinLayout>& pins, const SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& nativePins) {
            for (auto&& nativePin : nativePins) {
                AddPin(pins, nativePin.name.ToStringView(), nativePin.isFlow).pTypeInfo = nativePin.pTypeInfo;
            }
        }

        void AddOutArgumentPins(SR_UTILS_NS::Vector<FluxPinLayout>& pins, const SR_UTILS_NS::Reflection::Method* pMethod) {
            if (!pMethod) {
                return;
            }
            for (uint32_t i = 0; i < pMethod->GetParamsCount(); ++i) {
                if (!pMethod->IsOutputParam(i)) {
                    continue;
                }
                AddPin(pins, pMethod->GetParam(i).name.ToStringView()).pTypeInfo = pMethod->GetParam(i).pTypeInfo;
            }
        }
    }

    void BuildFluxNodeLayout(SR_FLUX_NS::FluxGraph& graph, const SR_FLUX_NS::FluxGraph& root, const uint32_t nodeId, FluxNodeLayout& layout) {
        SR_TRACY_ZONE;

        layout.title.clear();
        layout.inputs.clear();
        layout.outputs.clear();

        auto&& pNode = graph.GetNode(nodeId);
        if (!pNode) {
            SRHalt("BuildFluxNodeLayout() : node {} not found!", nodeId);
            return;
        }

        const auto callable = pNode->GetCallable();
        const SR_UTILS_NS::StringAtom name = pNode->GetName();

        switch (pNode->GetType()) {
            case SR_FLUX_NS::FluxGraphNodeType::Event: {
                if (name.empty()) {
                    layout.title = "Event (no name)";
                }
                else {
                    SR_UTILS_NS::FormatTo(layout.title, "Event: {}", name);
                }
                AddPin(layout.outputs, "Exec", true);
                /// сигнатура события неизвестна, поэтому показываем занятые пины плюс один свободный
                const uint32_t maxPin = graph.GetMaxOutputPin(nodeId);
                for (uint32_t i = 1; i <= maxPin + 1; ++i) {
                    AddPin(layout.outputs, "Arg");
                }
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Invoke:
            case SR_FLUX_NS::FluxGraphNodeType::Evaluate: {
                auto&& pMethod = callable.FindMethodMeta();
                pNode->SetType(pMethod ? (pMethod->IsEvaluate() ? SR_FLUX_NS::FluxGraphNodeType::Evaluate : SR_FLUX_NS::FluxGraphNodeType::Invoke) : pNode->GetType());

                if (pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::Invoke) {
                    AddPin(layout.inputs, "Exec", true);
                }
                SR_UTILS_NS::FormatTo(layout.title, "{}.{}", callable.object, callable.function);
                if (!SR_UTILS_NS::GetSingletonManager()->GetSingletonMeta(callable.object.GetHash())) {
                    AddPin(layout.inputs, "Object").pTypeInfo = GetClassTypeInfo(callable.object);
                }
                AddArgumentPins(layout.inputs, pMethod);

                if (pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::Invoke) {
                    AddPin(layout.outputs, "Exec", true);
                    if (!pMethod || pMethod->HasReturn()) {
                        AddPin(layout.outputs, "Return").pTypeInfo = pMethod ? pMethod->GetReturnType() : nullptr;
                    }
                }
                else if (!pMethod || pMethod->HasReturn()) {
                    AddPin(layout.outputs, "Result").pTypeInfo = pMethod ? pMethod->GetReturnType() : nullptr;
                }
                AddOutArgumentPins(layout.outputs, pMethod);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Constant: {
                SR_UTILS_NS::FormatTo(layout.title, "Const: {}", GetFluxValueTypeName(pNode->GetConstant()));
                AddPin(layout.outputs, "Value").pTypeInfo = &pNode->GetConstant().GetTypeInfo();
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::ReadVariable: {
                SR_UTILS_NS::FormatTo(layout.title, "Get: {}", name);
                auto&& pVariable = FindVariable(root, name);
                AddPin(layout.outputs, "Value").pTypeInfo = pVariable ? &pVariable->GetTypeInfo() : nullptr;
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::WriteVariable: {
                SR_UTILS_NS::FormatTo(layout.title, "Set: {}", name);
                AddPin(layout.inputs, "Exec", true);
                auto&& pVariable = FindVariable(root, name);
                AddPin(layout.inputs, "Value").pTypeInfo = pVariable ? &pVariable->GetTypeInfo() : nullptr;
                AddPin(layout.outputs, "Exec", true);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Branch: {
                layout.title = "Branch";
                AddPin(layout.inputs, "Exec", true);
                AddPin(layout.inputs, "Condition").pTypeInfo = SR_UTILS_NS::Reflection::TypeOf<bool>();
                AddPin(layout.outputs, "True", true);
                AddPin(layout.outputs, "False", true);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::While: {
                layout.title = "While";
                AddPin(layout.inputs, "Exec", true);
                AddPin(layout.inputs, "Condition").pTypeInfo = SR_UTILS_NS::Reflection::TypeOf<bool>();
                AddPin(layout.outputs, "Body", true);
                AddPin(layout.outputs, "Completed", true);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::For: {
                layout.title = "For";
                auto&& pIntTypeInfo = SR_UTILS_NS::Reflection::TypeOf<int32_t>();
                AddPin(layout.inputs, "Exec", true);
                AddPin(layout.inputs, "First").pTypeInfo = pIntTypeInfo;
                AddPin(layout.inputs, "Last").pTypeInfo = pIntTypeInfo;
                AddPin(layout.inputs, "Step").pTypeInfo = pIntTypeInfo;
                AddPin(layout.outputs, "Body", true);
                AddPin(layout.outputs, "Completed", true);
                AddPin(layout.outputs, "Index").pTypeInfo = pIntTypeInfo;
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Cast: {
                if (name.empty()) {
                    layout.title = "Cast To (no type)";
                }
                else {
                    SR_UTILS_NS::FormatTo(layout.title, "Cast To {}", name);
                }
                AddPin(layout.inputs, "Exec", true);
                /// исходный объект может быть любого типа, поэтому пин не типизирован
                AddPin(layout.inputs, "Object");
                AddPin(layout.outputs, "Exec", true);
                AddPin(layout.outputs, "Cast Failed", true);
                AddPin(layout.outputs, "As Object").pTypeInfo = GetClassTypeInfo(name);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::ReadProperty:
            case SR_FLUX_NS::FluxGraphNodeType::WriteProperty: {
                const bool isWrite = pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::WriteProperty;
                SR_UTILS_NS::FormatTo(layout.title, "{} {}.{}", isWrite ? "Set" : "Get", callable.object, callable.function);

                const SR_UTILS_NS::Reflection::Property* pProperty = nullptr;
                if (auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(callable.object)) {
                    pProperty = pMeta->FindProperty(callable.function);
                }
                auto&& pDefaultValue = pProperty ? &pProperty->GetDefaultValue() : nullptr;
                auto&& pValueType = pDefaultValue && pDefaultValue->IsValid() ? &pDefaultValue->GetTypeInfo() : nullptr;

                if (isWrite) {
                    AddPin(layout.inputs, "Exec", true);
                }
                AddPin(layout.inputs, "Object").pTypeInfo = GetClassTypeInfo(callable.object);
                if (isWrite) {
                    AddPin(layout.inputs, "Value").pTypeInfo = pValueType;
                    AddPin(layout.outputs, "Exec", true);
                    AddPin(layout.outputs, "Object").pTypeInfo = GetClassTypeInfo(callable.object);
                }
                else {
                    AddPin(layout.outputs, "Value").pTypeInfo = pValueType;
                }
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Sequence:
            case SR_FLUX_NS::FluxGraphNodeType::ParallelSequence: {
                const bool isParallel = pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::ParallelSequence;
                layout.title = isParallel ? "Parallel Sequence" : "Sequence";
                AddPin(layout.inputs, "Exec", true);
                /// количество шагов не ограничено, поэтому показываем занятые пины плюс один
                /// свободный, чтобы можно было подключить следующий шаг
                const uint32_t maxPin = graph.GetMaxOutputPin(nodeId);
                for (uint32_t i = 0; i <= maxPin + 1; ++i) {
                    AddPin(layout.outputs, isParallel ? "Branch" : "Then", true);
                }
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::Native: {
                auto&& pNative = pNode->GetNative();
                if (!pNative) {
                    layout.title = "Native (no class)";
                    break;
                }
                layout.title = pNative->GetTitle().ToStringView();
                SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin> inputs;
                SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin> outputs;
                pNative->GetPins(inputs, outputs);
                AddNativePins(layout.inputs, inputs);
                AddNativePins(layout.outputs, outputs);
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::FunctionEntry:
            case SR_FLUX_NS::FluxGraphNodeType::FunctionReturn: {
                const bool isEntry = pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::FunctionEntry;
                auto&& pFunction = root.FindFunctionByGraph(&graph);
                SR_UTILS_NS::FormatTo(layout.title, "{}: {}", isEntry ? "Entry" : "Return", pFunction ? pFunction->GetName() : SR_UTILS_NS::StringAtom("(not a function)"));
                if (isEntry) {
                    AddPin(layout.outputs, "Exec", true);
                    if (pFunction) {
                        AddParameterPins(layout.outputs, pFunction->GetInputs());
                    }
                }
                else {
                    AddPin(layout.inputs, "Exec", true);
                    if (pFunction) {
                        AddParameterPins(layout.inputs, pFunction->GetOutputs());
                    }
                }
                break;
            }
            case SR_FLUX_NS::FluxGraphNodeType::CallFunction: {
                auto&& pFunction = root.FindFunction(name);
                SR_UTILS_NS::FormatTo(layout.title, "Call: {}", name.empty() ? SR_UTILS_NS::StringAtom("(no function)") : name);
                AddPin(layout.inputs, "Exec", true);
                AddPin(layout.outputs, "Exec", true);
                if (pFunction) {
                    AddParameterPins(layout.inputs, pFunction->GetInputs());
                    AddParameterPins(layout.outputs, pFunction->GetOutputs());
                }
                break;
            }
            default:
                layout.title = "Unknown";
                break;
        }
    }

    SR_UTILS_NS::String GetFluxValuePreview(const SR_UTILS_NS::Reflection::Value& value) {
        if (!value.IsValid()) {
            return "none";
        }

        auto&& typeInfo = value.GetTypeInfo();

        switch (typeInfo.kind) {
            case SR_UTILS_NS::Reflection::TypeKind::String:
                return SR_FORMAT("\"{}\"", *value.Cast<SR_UTILS_NS::String>());
            case SR_UTILS_NS::Reflection::TypeKind::StringAtom:
                return SR_FORMAT("\"{}\"", value.Cast<SR_UTILS_NS::StringAtom>()->ToStringView());
            case SR_UTILS_NS::Reflection::TypeKind::Path:
                return SR_FORMAT("\"{}\"", value.Cast<SR_UTILS_NS::Path>()->View());
            case SR_UTILS_NS::Reflection::TypeKind::Bool:
                return *value.Cast<bool>() ? "true" : "false";
            case SR_UTILS_NS::Reflection::TypeKind::Float:
                return SR_FORMAT("{}", *value.Cast<float_t>());
            case SR_UTILS_NS::Reflection::TypeKind::Double:
                return SR_FORMAT("{}", *value.Cast<double_t>());
            case SR_UTILS_NS::Reflection::TypeKind::Int32:
                return SR_FORMAT("{}", *value.Cast<int32_t>());
            case SR_UTILS_NS::Reflection::TypeKind::Int64:
                return SR_FORMAT("{}", *value.Cast<int64_t>());
            case SR_UTILS_NS::Reflection::TypeKind::UInt32:
                return SR_FORMAT("{}", *value.Cast<uint32_t>());
            case SR_UTILS_NS::Reflection::TypeKind::UInt64:
                return SR_FORMAT("{}", *value.Cast<uint64_t>());
            default:
                break;
        }

        return SR_UTILS_NS::String(typeInfo.name.ToStringView());
    }

    SR_UTILS_NS::StringAtom GetFluxValueTypeName(const SR_UTILS_NS::Reflection::Value& value) {
        return value.IsValid() ? value.GetTypeInfo().name : SR_UTILS_NS::StringAtom();
    }
}
