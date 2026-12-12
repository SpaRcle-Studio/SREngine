//
// Created by Monika on 03.02.2025.
//

#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>
#include <Engine/GUI/PropertyDrawers/PointerPropertyDrawer.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Serialization/SRASerialization.h>
#include <Utils/Common/StringUtils.h>
#include <Utils/Serialization/Serializable.h>
#include <Utils/Platform/Platform.h>

#include <Codegen/PointerPropertyDrawer.generated.hpp>

namespace SR_CORE_GUI_NS {
    PropertyDrawerFeedback PointerPropertyDrawer::Draw(const PropertyDrawerContext& context) {
        PropertyDrawerFeedback feedback;

        SR_UTILS_NS::Reflection::Value value = context.HasExplicitSetter() ? context.GetValue().Copy() : context.GetValue();
        SR_UTILS_NS::SRClass* pClassValue = value.GetSRClass();

        auto&& editorParams = context.GetEditorParams();

        SR_IMMEDIATE_GUI_NS::PushID(context.pUID);
        SR_IMMEDIATE_GUI_NS::PushID(context.GetPropertyName().ToCStr());

        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::ItemSpacing, SR_MATH_NS::FVector2());

        const SR_UTILS_NS::StringView typeName = value.GetTypeInfo().pNext[0] ? SR_UTILS_NS::StringView(value.GetTypeInfo().pNext[0]->name.ToStringView()) : SR_UTILS_NS::StringView();

        if (!m_openedByDefault) {
            m_isOpened |= context.openedByDefault;
            m_openedByDefault = true;
        }

        m_isOpened |= context.noHeader;

        if (context.pValue && !context.noHeader) {
            DrawFoldButton(m_isOpened, "", SR_MATH_NS::FVector2(30 * SR_IMMEDIATE_GUI_NS::GetDpiScale(), context.fieldHeight), SR_MATH_NS::FVector2(5, 5));
        }
        else if (!context.noHeader) {
            const SR_UTILS_NS::StringAtom displayName = context.GetPropertyDisplayName();
            DrawFoldButton(m_isOpened, displayName.c_str(), SR_MATH_NS::FVector2(SR_MAX(context.fieldTitleWidth, 0), context.fieldHeight), SR_MATH_NS::FVector2(1, 5));
        }

        const SR_HTYPES_NS::RefAccessor refAccessor = value.GetRefAccessor();
        if (!refAccessor) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f), "PointerPropertyDrawer::Draw() : value is not a smart pointer!");
            SR_IMMEDIATE_GUI_NS::PopStyleVar();
            SR_IMMEDIATE_GUI_NS::PopID();
            SR_IMMEDIATE_GUI_NS::PopID();
            return feedback;
        }

        if (!context.noHeader) {
            SR_IMMEDIATE_GUI_NS::SameLine();

            if (m_default.empty()) {
                m_default = "{} (nullptr)"_format(typeName);
            }

            if (m_typeNames.empty()) {
                if (!editorParams.IsNotNull()) {
                    m_typeNames.emplace_back("(nullptr)");
                }

                auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(typeName);
                if (pMeta && !pMeta->IsAbstract() && !pMeta->IsHidden()) {
                    m_typeNames.emplace_back(pMeta->GetFactoryName());
                }

                for (auto&& type : SR_UTILS_NS::Factory::Instance().GetInheritances(typeName)) {
                    if (auto&& pInheritedMeta = SR_UTILS_NS::Factory::Instance().GetType(type); pInheritedMeta && pInheritedMeta->IsHidden()) {
                        continue;
                    }
                    m_typeNames.emplace_back(type);
                }
            }

            SR_UTILS_NS::Optional<SR_UTILS_NS::StringAtom> activeType;
            if (pClassValue) {
                const SR_UTILS_NS::SRClassMeta* pMeta = pClassValue->GetMeta();
                SRAssert(pMeta);
                activeType = pMeta->GetFactoryName();
            }

            /// оставляет ширину элемента в стеке, её снимает PopItemWidth ниже
            SR_UTILS_NS::Optional<uint64_t> selectedIndex = SearchComboBox(context, m_typeNames, m_comboOpened, activeType, SR_UTILS_NS::StringView(m_default));

            if (SR_IMMEDIATE_GUI_NS::BeginPopupContextItem("PointerPropertyContextMenu")) {
                auto&& pSerializable = dynamic_cast<SR_UTILS_NS::Serializable*>(pClassValue);

                static const SR_UTILS_NS::SerializationId serializeId = SR_UTILS_NS::SerializationId::Create("PointerPropertyDrawerClipboard");

                CustomContextMenu(context, pClassValue);

                if (pSerializable && SR_IMMEDIATE_GUI_NS::MenuItem("Copy")) {
                    SR_UTILS_NS::SRASerializer serializer;

                    serializer.BeginObject(serializeId);

                    SR_UTILS_NS::Serialization::Save(serializer, pSerializable->GetMeta()->GetFactoryName(), SR_UTILS_NS::SerializationId::Create("type"));
                    SR_UTILS_NS::Serialization::Save(serializer, *pSerializable, SR_UTILS_NS::SerializationId::Create("data"));

                    serializer.EndObject();

                    SR_UTILS_NS::String encoded;
                    SR_UTILS_NS::StringUtils::Instance().Base64Encode(serializer.ToString(), encoded);
                    SR_PLATFORM_NS::TextToClipboard(serializeId.ToString() + encoded);
                }

                if (auto&& clipboard = SR_PLATFORM_NS::GetClipboardText(); clipboard.starts_with(serializeId.GetName())) {
                    if (SR_IMMEDIATE_GUI_NS::MenuItem("Paste (replace)")) {
                        clipboard.erase(0, strlen(serializeId.GetName()));
                        SR_UTILS_NS::SRADeserializer deserializer;
                        SR_UTILS_NS::String decoded;
                        SR_UTILS_NS::StringUtils::Instance().Base64Decode(clipboard, decoded);
                        if (deserializer.LoadFromString(decoded)) {
                            if (deserializer.BeginObject(serializeId)) {
                                SR_UTILS_NS::StringAtom loadTypeName;
                                if (SR_UTILS_NS::Serialization::Load(deserializer, loadTypeName, SR_UTILS_NS::SerializationId::Create("type"))) {
                                    if (m_typeNames.find(loadTypeName) != m_typeNames.end()) {
                                        SR_UTILS_NS::SRClass* pNewValue = SR_UTILS_NS::Factory::Instance().CreateBase(loadTypeName);
                                        if (pNewValue && SR_UTILS_NS::Serialization::Load(deserializer, *dynamic_cast<SR_UTILS_NS::Serializable*>(pNewValue), SR_UTILS_NS::SerializationId::Create("data"))) {
                                            BeginChange(context, feedback);
                                            OnObjectReplaced(pClassValue, pNewValue);
                                            refAccessor.AssignSRClass(pNewValue);
                                            pClassValue = value.GetSRClass();
                                        }
                                    }
                                    else {
                                        SR_WARN("PointerPropertyDrawer::Draw() : type \"{}\" not compatible with current property drawer!", loadTypeName);
                                    }
                                }
                                deserializer.EndObject();
                            }
                        }
                    }
                }

                SR_IMMEDIATE_GUI_NS::EndPopup();
            }

            SR_IMMEDIATE_GUI_NS::PopItemWidth();

            if (selectedIndex && !feedback.isChanged) {
                SRClass* pNew = nullptr;

                if (m_typeNames[selectedIndex.value()] == "(nullptr)") {
                    BeginChange(context, feedback);
                    OnObjectReplaced(pClassValue, nullptr);
                    pNew = nullptr;
                }
                else if (pClassValue) {
                    if (m_typeNames[selectedIndex.value()] != pClassValue->GetMeta()->GetFactoryName()) {
                        BeginChange(context, feedback);
                        pNew = SR_UTILS_NS::Factory::Instance().CreateBase(m_typeNames[selectedIndex.value()]);
                        OnObjectReplaced(pClassValue, pNew);
                    }
                }
                else {
                    BeginChange(context, feedback);
                    pNew = SR_UTILS_NS::Factory::Instance().CreateBase(m_typeNames[selectedIndex.value()]);
                    OnObjectReplaced(pClassValue, pNew);
                }

                if (feedback.isChanged) {
                    refAccessor.AssignSRClass(pNew);
                }

                pClassValue = value.GetSRClass();
            }
        }

        if (!pClassValue && context.noHeader) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f), "PointerPropertyDrawer::Draw() : value is nullptr!");
        }
        else if (m_isOpened && pClassValue) {
            const SR_UTILS_NS::StringAtom factoryName = pClassValue->GetMeta()->GetFactoryName();
            if (m_lastTypeName != factoryName) {
                m_lastTypeName = factoryName;

                if (auto&& inspectorName = pClassValue->GetMeta()->GetInspectorName(); !inspectorName.empty()) {
                    m_objectDrawer = SR_UTILS_NS::Factory::Instance().Create<ObjectPropertyDrawer>(inspectorName);
                }
                if (!m_objectDrawer) {
                    m_objectDrawer = SRNew<ObjectPropertyDrawer>();
                }
            }

            if (!context.pValue && !context.noHeader) {
                SR_IMMEDIATE_GUI_NS::Dummy(SR_MATH_NS::FVector2(context.GetArrowWidth(), 5.0f * SR_IMMEDIATE_GUI_NS::GetDpiScale()));
                SR_IMMEDIATE_GUI_NS::SameLine();
            }

            PropertyDrawerContext propertyContext = context;

            /// данные Value должны указывать на объект его собственного типа, а не на подобъект SRClass
            auto&& valueRef = pClassValue->GetMeta()->Cast(SR_UTILS_NS::Reflection::Value::CreateRef(*pClassValue));
            SRAssert(valueRef.IsValid());

            propertyContext.pValue = &valueRef;
            float_t totalWidth = (context.fieldWidth + context.fieldTitleWidth);
            totalWidth -= ((!context.pValue && !context.noHeader) ? context.GetArrowWidth() : 0.f);
            propertyContext.fieldWidth = totalWidth * 0.7f;
            propertyContext.fieldTitleWidth = totalWidth * 0.3f;
            propertyContext.pProperty = nullptr;
            propertyContext.pOwner = pClassValue;
            propertyContext.noHeader = true;

            SR_IMMEDIATE_GUI_NS::BeginGroup();
            PropertyDrawerFeedback propertyFeedback = m_objectDrawer->Draw(propertyContext);
            SR_IMMEDIATE_GUI_NS::EndGroup();

            if (propertyFeedback.isChanged) {
                feedback.isChanged = true;
            }
        }

        SR_IMMEDIATE_GUI_NS::PopStyleVar();

        SR_IMMEDIATE_GUI_NS::PopID();
        SR_IMMEDIATE_GUI_NS::PopID();

        SetValue(context, feedback, value);

        return feedback;
    }
}
