//
// Created by Monika on 09.11.2023.
//

#ifndef SR_ENGINE_CORE_PROPERTY_DRAWER_H
#define SR_ENGINE_CORE_PROPERTY_DRAWER_H

#include <Engine/stdInclude.h>

#include <Utils/TypeTraits/SRClass.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Types/Optional.h>
#include <Utils/Math/Vector2.h>

namespace SR_UTILS_NS {
    class Component;
}

namespace SR_UTILS_NS::Reflection {
    class Value;
}

namespace SR_GRAPH_NS {
    class RenderContext;
}

namespace SR_CORE_GUI_NS {
    class EditorGUI;

    struct DrawPropertyContext {
        EditorGUI* pEditor = nullptr;
    };

    SR_MAYBE_UNUSED SR_UTILS_NS::StringAtom GetValueInspector(const SR_UTILS_NS::Reflection::Value& value);
    void RegisterTypePropertyDrawer(const SR_UTILS_NS::Reflection::TypeInfo* pType, SR_UTILS_NS::StringAtom drawer);

    struct PropertyDrawerContext {
        explicit PropertyDrawerContext(const SR_UTILS_NS::Reflection::Property& property)
            : pProperty(&property)
        { }

        explicit PropertyDrawerContext(SR_UTILS_NS::Reflection::Value* pValue)
            : pValue(pValue)
        { }

        bool noHeader = false;
        bool openedByDefault = false;
        bool isDebugMode = false;

        float_t lineHeight = 1.f;
        float_t spaceWidth = 1.f;

        float_t axisButtonWidth = 30.f;
        uint32_t maxPartsInLine = 3;

        float_t fieldTitleWidth = 90.f;
        float_t fieldWidth = 250.f;
        float_t fieldHeight = 0.f;

        SR_HTYPES_NS::Function<bool(SR_UTILS_NS::StringAtom)> isEnumValueAvailableCheckFn;

        SR_NODISCARD float_t GetArrowWidth() const { return lineHeight * 0.85f; }

        SR_NODISCARD SR_UTILS_NS::Reflection::Property const& GetProperty() const { SRAssert(pProperty); return *pProperty; }
        SR_NODISCARD SR_UTILS_NS::StringAtom GetPropertyName() const { return pProperty ? pProperty->GetName() : SR_UTILS_NS::StringAtom(); }
        SR_NODISCARD SR_UTILS_NS::StringAtom GetPropertyDisplayName() const { return pProperty ? pProperty->GetDisplayName() : customDisplayName; }
        SR_NODISCARD const SR_UTILS_NS::Reflection::EditorPropertyParams& GetEditorParams() const { return pProperty ? pProperty->GetEditorParams() : editorPropertyParams; }

        SR_NODISCARD SR_UTILS_NS::Reflection::Value GetValue() const;

        SR_NODISCARD bool HasExplicitSetter() const {
            return pProperty && pProperty->HasExplicitSetter();
        }

        SR_HTYPES_NS::Function<void(bool drag)> onBeforeChangeCallback;
        SR_HTYPES_NS::Function<void(SR_UTILS_NS::SRClass*, const SR_UTILS_NS::Reflection::Property&, const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom>&)> onPropertyChangedCallback;
        SR_HTYPES_NS::Function<void(SR_UTILS_NS::SRClass*, const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom>&)> onObjectChangedCallback;
        SR_HTYPES_NS::Function<bool(SR_UTILS_NS::SRClass*, const SR_UTILS_NS::Reflection::Property&, const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom>&)> isPropertyOverriddenCallback;
        SR_HTYPES_NS::Function<void(SR_UTILS_NS::SRClass*, const SR_UTILS_NS::Reflection::Property&, const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom>&)> revertPropertyCallback;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> propertyPath;
        SR_UTILS_NS::Reflection::EditorPropertyParams editorPropertyParams;
        SR_HTYPES_NS::Ref<SR_UTILS_NS::Component> pComponent;
        uint64_t propertyIndex = 0;
        SR_UTILS_NS::StringAtom customDisplayName;
        SR_UTILS_NS::Reflection::Value* pValue = nullptr;
        SR_UTILS_NS::Reflection::Property const* pProperty = nullptr;
        EditorGUI* pEditor = nullptr;
        SR_UTILS_NS::SRClass* pOwner = nullptr;
        void* pUID = nullptr;
    };

    struct PropertyDrawerFeedback {
        bool isChanged = false;
        bool isDrag = false;
        bool isOverrideReverted = false;
    };

    /// @abstract @noCopyable @noMovable @dontScript
    class PropertyDrawerBase : public SR_UTILS_NS::SRClass, public SR_HTYPES_NS::RefObject<PropertyDrawerBase> {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<PropertyDrawerBase>;

        PropertyDrawerBase() { }

        virtual PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) { return {}; }

    protected:
        static void SetValue(const PropertyDrawerContext& context, const PropertyDrawerFeedback& feedback, const SR_UTILS_NS::Reflection::Value& value);

        static void SetReflectedValue(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback, const SR_UTILS_NS::Reflection::Value& value, bool drag = false);

        static void BeginChange(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback, bool drag = false);

        SR_NODISCARD static const SR_UTILS_NS::Reflection::Value& GetPropertyResetValue(const PropertyDrawerContext& context);

        /// контекстное меню (Copy/Paste) по ПКМ на заголовке свойства, вызывать сразу после кнопки с именем
        void DrawTitleContextMenu(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback);
        virtual void CustomTitleContextMenu(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback) { }

        /// кнопка с именем свойства: нажатие записывает в value копию значения сброса, true - значение сброшено
        bool DrawResetTitle(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback, SR_UTILS_NS::Reflection::Value& value);
        bool DrawResetTitle(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback, SR_UTILS_NS::Reflection::Value& value, const SR_MATH_NS::FVector2& size);

        /// кнопки раскрытия остаются доступными и у свойства только для чтения
        static void DrawFoldArrow(bool isOpened, const SR_MATH_NS::FVector2& offset);
        static bool DrawFoldButton(bool& isOpened, const char* label, const SR_MATH_NS::FVector2& size, const SR_MATH_NS::FVector2& arrowOffset);
        bool DrawFoldTitle(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback, bool& isOpened, const SR_MATH_NS::FVector2& size, const SR_MATH_NS::FVector2& arrowOffset);

        SR_NODISCARD const SR_HTYPES_NS::Ref<SR_GRAPH_NS::RenderContext>& GetRenderContext() const;

        SR_UTILS_NS::Optional<uint64_t> SearchComboBox(const PropertyDrawerContext& context,
                            const SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom>& types,
                            bool& comboOpened,
                            SR_UTILS_NS::Optional<SR_UTILS_NS::StringAtom> activeType,
                            SR_UTILS_NS::StringView defaultValue);

    private:
        mutable SR_HTYPES_NS::Ref<SR_GRAPH_NS::RenderContext> m_context;
        SR_UTILS_NS::String m_searchBuffer;

    };

    class StructPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        PropertyDrawerFeedback DrawMath(const PropertyDrawerContext& context);

        const SR_UTILS_NS::Reflection::TypeInfo* m_pType = nullptr;
        SR_UTILS_NS::Vector<PropertyDrawerBase::Ptr> m_drawers;
        SR_UTILS_NS::Vector<const SR_UTILS_NS::Reflection::TypeInfo*> m_drawerTypes;
        bool m_isOpened = false;
        bool m_openedByDefault = false;
    };

    class QuaternionPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        PropertyDrawerBase::Ptr m_anglesDrawer;
    };

    class BoolPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<BoolPropertyDrawer>;
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;
    };

    class NumericPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<NumericPropertyDrawer>;
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;
    };

    class AABBPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<AABBPropertyDrawer>;
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        void DrawEditBoundsButton(const PropertyDrawerContext& context);

    };

    class FColorPropertyDrawer : public PropertyDrawerBase {
    SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<FColorPropertyDrawer>;
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    };

    class OptionalPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<OptionalPropertyDrawer>;
    public:
        ~OptionalPropertyDrawer() override;

    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        PropertyDrawerBase::Ptr m_valueDrawer;
        SR_UTILS_NS::Optional<PropertyDrawerContext> m_valueContext;

    };

}

#endif //SR_ENGINE_CORE_PROPERTY_DRAWER_H
