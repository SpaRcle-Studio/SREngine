//
// Created by Monika on 01.12.2026.
//

#ifndef SR_ENGINE_UI_INPUT_FIELD_H
#define SR_ENGINE_UI_INPUT_FIELD_H

#include <Engine/UI/UIControl.h>

#include <Utils/Input/KeyCodes.h>

namespace SR_CORE_UI_NS {
    /// Поле ввода строки. Редактирование начинается кликом, Enter на выбранном поле или ActivateInput и
    /// заканчивается Escape (события onCancel), кликом мимо поля или Enter (onSubmit) при deactivateOnSubmit.
    /// Пока поле редактируется, клавиатура захвачена (Input::CaptureKeyboard): игра и навигация UI клавиш не видят.
    /// Значение показывается в TextMesh или Text (textComponent), каретка - символом в тексте.
    /// @category(UI)
    class UIInputField : public UIControl {
        SR_CLASS()
        using Super = UIControl;
    public:
        SR_NODISCARD bool IsUpdatable() const noexcept override { return true; }
        void Update(float_t dt) override;

        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;

        void SetInputState(bool hovered, bool pressed, bool focused) override;
        void PointerUp(const SR_UTILS_NS::PointerEvent& event, bool click) override;
        void Submit() override;

        /// @method
        void SetText(const SR_UTILS_NS::String& text);
        /// @method @evaluate
        SR_NODISCARD const SR_UTILS_NS::String& GetText() const noexcept { return m_text; }

        /// @method
        void ActivateInput();
        /// @method
        void DeactivateInput();
        /// @method @evaluate
        SR_NODISCARD bool IsEditing() const noexcept { return m_isEditing; }

        /// @method
        void SetSubmitReceiver(const SR_HTYPES_NS::Ref<SR_UTILS_NS::Component>& pReceiver, SR_UTILS_NS::StringAtom method);

    private:
        void ProcessKeys(float_t dt);
        void InsertText(SR_UTILS_NS::StringView text);
        void EraseBackward();
        void EraseForward();
        void OnUserEdit();
        void UpdateCaretBlink(float_t dt);
        void UpdateDisplay();

        /// Нажатие или автоповтор удерживаемой клавиши
        SR_NODISCARD bool IsKeyTriggered(SR_UTILS_NS::KeyCode key, float_t dt);
        /// Позиции соседних символов UTF-8 от байтовой позиции
        SR_NODISCARD SR_UTILS_NS::SizeType GetPreviousCharPosition(SR_UTILS_NS::SizeType position) const;
        SR_NODISCARD SR_UTILS_NS::SizeType GetNextCharPosition(SR_UTILS_NS::SizeType position) const;

    private:
        /// @property @setter(SetText)
        SR_UTILS_NS::String m_text;
        /// @property @tooltip(TextMesh or Text component that shows the value)
        SR_UTILS_NS::EntityRef<SR_UTILS_NS::Component> m_textComponent;
        /// @property @tooltip(Enabled while the value is empty and the field is not being edited)
        SR_UTILS_NS::EntityRef<SR_UTILS_NS::SceneObject> m_placeholder;
        /// @property @tooltip(Maximum length in bytes of UTF-8)
        uint32_t m_maxLength = 256;
        /// @property @tooltip(Stop editing after Enter)
        bool m_deactivateOnSubmit = true;
        /// @property @tooltip(Caret blink period, seconds. 0 - no blinking)
        float_t m_caretBlinkPeriod = 1.f;
        /// @property @tooltip(Enter while editing)
        SR_UTILS_NS::Vector<UIButtonEvent> m_onSubmitEvents;
        /// @property @tooltip(Every edit made by the user, not by SetText)
        SR_UTILS_NS::Vector<UIButtonEvent> m_onValueChangedEvents;

        SR_UTILS_NS::String m_displayText;
        SR_UTILS_NS::SizeType m_caret = 0;
        float_t m_caretTime = 0.f;
        SR_UTILS_NS::KeyCode m_repeatKey = SR_UTILS_NS::KeyCode::MouseLeft;
        float_t m_repeatTime = 0.f;
        /// Ввод кадра, в котором началось редактирование, принадлежит тому, кто его начал (клавиша открытия)
        uint64_t m_activationUpdateIndex = 0;
        bool m_isEditing = false;
        bool m_isHovered = false;
        bool m_isCaretVisible = false;
        bool m_isDisplayDirty = true;

    };
}

#endif // SR_ENGINE_UI_INPUT_FIELD_H
