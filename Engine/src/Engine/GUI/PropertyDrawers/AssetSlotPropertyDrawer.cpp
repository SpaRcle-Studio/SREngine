//
// Created by Monika on 30.11.2026.
//

#include <Engine/GUI/PropertyDrawers/AssetSlotPropertyDrawer.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Resources/AssetSlot.h>
#include <Utils/FileSystem/FileDialog.h>
#include <Utils/FileSystem/VFS.h>

#include <Codegen/AssetSlotPropertyDrawer.generated.hpp>

namespace SR_CORE_GUI_NS {
    PropertyDrawerFeedback AssetSlotPropertyDrawer::Draw(const PropertyDrawerContext& context) {
        PropertyDrawerFeedback feedback;

        SR_UTILS_NS::Reflection::Value value = context.GetValue();

        SR_IMMEDIATE_GUI_NS::PushID(context.pUID);
        SR_IMMEDIATE_GUI_NS::PushID(context.GetPropertyName().c_str());

        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::ItemSpacing, SR_MATH_NS::FVector2());

        auto&& pWindow = SR_IMMEDIATE_GUI_NS::GetCurrentWindow();
        auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList(pWindow);
        const auto cursorPos = SR_IMMEDIATE_GUI_NS::GetWindowCursorPos(pWindow);

        static const SR_UTILS_NS::StringAtom hideAssetDataTag = "hideAssetData";
        const bool canOpen = !context.pProperty || !context.pProperty->HasTag(hideAssetDataTag);

        const auto direction = m_isOpened ? SR_IMMEDIATE_GUI_NS::Direction::Down : SR_IMMEDIATE_GUI_NS::Direction::Right;
        const float_t arrowWidth = canOpen ? context.GetArrowWidth() * 1.15f : 0.f;
        const SR_MATH_NS::FVector2 arrowButtonSize = { arrowWidth, context.fieldHeight };

        if (canOpen) {
            const SR_MATH_NS::FVector2 arrowPos = cursorPos + SR_MATH_NS::FVector2(5, 5);
            SR_IMMEDIATE_GUI_NS::RenderArrow(pDrawList, arrowPos, SR_IMMEDIATE_GUI_NS::GetColorU32(SR_IMMEDIATE_GUI_NS::StyleColor::Text), direction, 1.f);

            auto&& stackSize = SR_IMMEDIATE_GUI_NS::BeginForceEnabled();
            if (SR_IMMEDIATE_GUI_NS::Button("", arrowButtonSize)) {
                m_isOpened = !m_isOpened;
            }
            SR_IMMEDIATE_GUI_NS::EndForceEnabled(stackSize);
            SR_IMMEDIATE_GUI_NS::SameLine();
        }

        if (!context.pValue || !context.GetPropertyDisplayName().empty()) {
            const SR_MATH_NS::FVector2 buttonSize = SR_MATH_NS::FVector2(SR_MAX(context.fieldTitleWidth - arrowButtonSize.x, 0.f), context.fieldHeight);

            if (SR_IMMEDIATE_GUI_NS::Button(context.GetPropertyDisplayName().c_str(), buttonSize)) {
                if (context.pProperty) {
                    BeginChange(context, feedback);
                    value = context.GetProperty().GetResetValue() ? context.GetProperty().GetResetValue() : context.GetProperty().GetDefaultValue();
                    value = value.Copy();
                }
            }
            DrawTitleContextMenu(context, feedback);

            SR_IMMEDIATE_GUI_NS::SameLine();
        }

        if (auto&& pSlot = dynamic_cast<SR_UTILS_NS::AssetSlot*>(value.GetSRClass())) {
            DrawSource(context, *pSlot, feedback);

            if (canOpen && m_isOpened) {
                DrawData(context, *pSlot, feedback);
            }
        }
        else {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.f, 0.f, 0.f, 1.f), "Failed to map asset slot value!");
        }

        SetValue(context, feedback, value);

        if (feedback.isChanged && context.onObjectChangedCallback) {
            if (auto&& pChangedSlot = context.GetValue().GetSRClass()) {
                context.onObjectChangedCallback(pChangedSlot, context.propertyPath);
            }
        }

        SR_IMMEDIATE_GUI_NS::PopStyleVar();

        SR_IMMEDIATE_GUI_NS::PopID();
        SR_IMMEDIATE_GUI_NS::PopID();

        return feedback;
    }

    void AssetSlotPropertyDrawer::DrawSource(const PropertyDrawerContext& context, SR_UTILS_NS::AssetSlot& slot, PropertyDrawerFeedback& feedback) {
        static constexpr std::array<const char*, 3> modeNames = { "None", "File", "Embedded" };

        const float_t modeWidth = context.fieldWidth * 0.3f;
        const float_t buttonWidth = context.fieldWidth * 0.15f;
        const auto mode = slot.GetMode();

        SR_IMMEDIATE_GUI_NS::PushItemWidth(modeWidth);

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("##AssetSlotMode", modeNames[static_cast<uint8_t>(mode)])) {
            if (SR_IMMEDIATE_GUI_NS::Selectable(modeNames[0], mode == SR_UTILS_NS::AssetSlotMode::None) && mode != SR_UTILS_NS::AssetSlotMode::None) {
                BeginChange(context, feedback);
                slot.Reset();
            }

            if (SR_IMMEDIATE_GUI_NS::Selectable(modeNames[1], mode == SR_UTILS_NS::AssetSlotMode::File) && mode != SR_UTILS_NS::AssetSlotMode::File) {
                if (auto&& path = PickFile(slot, false); !path.IsEmpty()) {
                    BeginChange(context, feedback);
                    slot.SetFile(path);
                }
            }

            if (SR_IMMEDIATE_GUI_NS::Selectable(modeNames[2], mode == SR_UTILS_NS::AssetSlotMode::Embedded) && mode != SR_UTILS_NS::AssetSlotMode::Embedded) {
                BeginChange(context, feedback);
                slot.MakeEmbedded();
            }

            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        SR_IMMEDIATE_GUI_NS::PopItemWidth();
        SR_IMMEDIATE_GUI_NS::SameLine();

        static SR_UTILS_NS::String formatted;
        formatted.clear();

        if (mode == SR_UTILS_NS::AssetSlotMode::File) {
            const float_t pathWidth = SR_MAX(context.fieldWidth - modeWidth - buttonWidth * 2.f, 0.f);
            const bool isLoaded = slot.GetAsset().Valid();

            SR_UTILS_NS::FormatTo(formatted, " {}", slot.GetPath());
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
            SR_IMMEDIATE_GUI_NS::ButtonColoredText(formatted.c_str(), isLoaded ? SR_MATH_NS::FColor(1.f, 1.f, 1.f, 1.f) : SR_MATH_NS::FColor(1.f, 0.f, 0.f, 1.f), SR_MATH_NS::FVector2(pathWidth, context.fieldHeight));
            SR_IMMEDIATE_GUI_NS::EndDisabled();
            SR_IMMEDIATE_GUI_NS::SameLine();

            if (SR_IMMEDIATE_GUI_NS::Button("...", SR_MATH_NS::FVector2(buttonWidth, context.fieldHeight))) {
                if (auto&& path = PickFile(slot, false); !path.IsEmpty()) {
                    BeginChange(context, feedback);
                    slot.SetFile(path);
                }
            }
            SR_IMMEDIATE_GUI_NS::SameLine();

            if (!isLoaded) {
                SR_IMMEDIATE_GUI_NS::BeginDisabled();
            }
            if (SR_IMMEDIATE_GUI_NS::Button("Save", SR_MATH_NS::FVector2(buttonWidth, context.fieldHeight))) {
                if (!slot.SaveFile()) {
                    SR_ERROR("AssetSlotPropertyDrawer::DrawSource() : failed to save asset \"{}\"!", slot.GetPath());
                }
            }
            if (!isLoaded) {
                SR_IMMEDIATE_GUI_NS::EndDisabled();
            }
        }
        else if (mode == SR_UTILS_NS::AssetSlotMode::Embedded) {
            const float_t labelWidth = SR_MAX(context.fieldWidth - modeWidth - buttonWidth * 2.f, 0.f);

            SR_UTILS_NS::FormatTo(formatted, " {}", SR_UTILS_NS::Reflection::MakeDisplayName(slot.GetDataType()));
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
            SR_IMMEDIATE_GUI_NS::ButtonColoredText(formatted.c_str(), SR_MATH_NS::FColor(0.6f, 0.8f, 1.f, 1.f), SR_MATH_NS::FVector2(labelWidth, context.fieldHeight));
            SR_IMMEDIATE_GUI_NS::EndDisabled();
            SR_IMMEDIATE_GUI_NS::SameLine();

            if (SR_IMMEDIATE_GUI_NS::Button("Export", SR_MATH_NS::FVector2(buttonWidth * 2.f, context.fieldHeight))) {
                if (auto&& path = PickFile(slot, true); !path.IsEmpty()) {
                    BeginChange(context, feedback);
                    slot.ExportToFile(path);
                }
            }
        }
        else {
            SR_UTILS_NS::FormatTo(formatted, " Is not set ({})", SR_UTILS_NS::Reflection::MakeDisplayName(slot.GetAssetType()));
            SR_IMMEDIATE_GUI_NS::BeginDisabled();
            SR_IMMEDIATE_GUI_NS::ButtonColoredText(formatted.c_str(), SR_MATH_NS::FColor(1.f, 1.f, 0.f, 1.f), SR_MATH_NS::FVector2(SR_MAX(context.fieldWidth - modeWidth, 0.f), context.fieldHeight));
            SR_IMMEDIATE_GUI_NS::EndDisabled();
        }
    }

    void AssetSlotPropertyDrawer::DrawData(const PropertyDrawerContext& context, SR_UTILS_NS::AssetSlot& slot, PropertyDrawerFeedback& feedback) {
        auto&& pData = slot.GetDataBase();
        if (!pData) {
            return;
        }

        const SR_UTILS_NS::StringAtom dataType = pData->GetMeta()->GetFactoryName();
        if (m_lastDataType != dataType || !m_dataDrawer) {
            m_lastDataType = dataType;
            m_dataDrawer = nullptr;

            if (auto&& inspectorName = pData->GetMeta()->GetInspectorName(); !inspectorName.empty()) {
                m_dataDrawer = SR_UTILS_NS::Factory::Instance().Create<ObjectPropertyDrawer>(inspectorName);
            }

            if (!m_dataDrawer) {
                m_dataDrawer = SRNew<ObjectPropertyDrawer>();
            }
        }

        SR_UTILS_NS::SRClass* pClassValue = pData;
        auto&& valueRef = SR_UTILS_NS::Reflection::Value::CreateRef(*pClassValue);

        PropertyDrawerContext dataContext = context;
        dataContext.pValue = &valueRef;
        dataContext.pProperty = nullptr;
        dataContext.pOwner = pClassValue;
        dataContext.noHeader = true;

        /// Данные файла общие для всех владельцев: правки сохраняются кнопкой Save, а не в сцену.
        /// Встроенные данные переопределяются в префабе целым слотом (Draw): значения свойств вроде
        /// векторов Ref не сериализуются как переопределение отдельного свойства.
        dataContext.onPropertyChangedCallback = nullptr;
        dataContext.onObjectChangedCallback = nullptr;
        dataContext.isPropertyOverriddenCallback = nullptr;
        dataContext.revertPropertyCallback = nullptr;

        const float_t totalWidth = context.fieldWidth + context.fieldTitleWidth;
        dataContext.fieldWidth = totalWidth * 0.7f;
        dataContext.fieldTitleWidth = totalWidth * 0.3f;

        SR_IMMEDIATE_GUI_NS::BeginGroup();
        const PropertyDrawerFeedback dataFeedback = m_dataDrawer->Draw(dataContext);
        SR_IMMEDIATE_GUI_NS::EndGroup();

        if (dataFeedback.isChanged) {
            feedback.isChanged = true;
        }

        if (dataFeedback.isDrag) {
            feedback.isDrag = true;
        }
    }

    SR_UTILS_NS::Path AssetSlotPropertyDrawer::PickFile(const SR_UTILS_NS::AssetSlot& slot, bool save) {
        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(slot.GetAssetType());
        if (!pMeta) {
            SR_ERROR("AssetSlotPropertyDrawer::PickFile() : unknown asset type \"{}\"!", slot.GetAssetType());
            return SR_UTILS_NS::Path();
        }

        const SR_UTILS_NS::StringAtom filterName = SR_UTILS_NS::Reflection::MakeDisplayName(slot.GetAssetType());
        const SR_UTILS_NS::StringAtom filterValue = pMeta->GetExtension();

        auto&& resourcesPath = SR_UTILS_NS::ResourceManager::Instance().GetResPath();

        SR_UTILS_NS::Path path = save
            ? SR_UTILS_NS::FileDialog::Instance().SaveDialog(resourcesPath, { { filterName, filterValue } })
            : SR_UTILS_NS::FileDialog::Instance().OpenDialog(resourcesPath, { { filterName, filterValue } });

        if (path.IsEmpty()) {
            return path;
        }

        SR_UTILS_NS::VFS::Instance().UnResolvePath(path);
        path = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetCachePath());
        path = path.RemoveSubPath(resourcesPath);

        return path;
    }

    void AssetSlotPropertyDrawer::BeginChange(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback) {
        if (context.onBeforeChangeCallback) {
            context.onBeforeChangeCallback(false);
        }
        feedback.isChanged = true;
    }
}
