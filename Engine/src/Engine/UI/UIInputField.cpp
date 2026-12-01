//
// Created by Monika on 01.12.2026.
//

#include <Engine/UI/UIInputField.h>

#include <Graphics/Font/Text.h>
#include <Graphics/Font/TextMesh.h>

#include <Utils/Input/InputSystem.h>

#include <Codegen/UIInputField.generated.hpp>

namespace SR_CORE_UI_NS {
    static constexpr float_t SR_INPUT_FIELD_REPEAT_DELAY = 0.4f;
    static constexpr float_t SR_INPUT_FIELD_REPEAT_INTERVAL = 0.04f;

    void UIInputField::OnEnable() {
        m_isDisplayDirty = true;
        Super::OnEnable();
    }

    void UIInputField::OnDisable() {
        DeactivateInput();
        Super::OnDisable();
    }

    void UIInputField::OnDestroy() {
        DeactivateInput();
        Super::OnDestroy();
    }

    void UIInputField::SetInputState(bool hovered, bool pressed, bool focused) {
        m_isHovered = hovered;
        Super::SetInputState(hovered, pressed, focused);
    }

    void UIInputField::PointerUp(const SR_UTILS_NS::PointerEvent& event, bool click) {
        if (click) {
            ActivateInput();
        }
    }

    void UIInputField::Submit() {
        ActivateInput();
    }

    void UIInputField::SetText(const SR_UTILS_NS::String& text) {
        if (m_text == text) {
            return;
        }

        m_text = text;
        if (m_text.size() > m_maxLength) {
            m_text.resize(GetPreviousCharPosition(m_maxLength + 1));
        }

        m_caret = m_text.size();
        m_isDisplayDirty = true;
    }

    void UIInputField::SetSubmitReceiver(const SR_HTYPES_NS::Ref<SR_UTILS_NS::Component>& pReceiver, SR_UTILS_NS::StringAtom method) {
        m_onSubmitEvents.clear();
        if (pReceiver) {
            auto&& event = m_onSubmitEvents.emplace_back();
            event.object.SetEntityId(pReceiver->GetEntityId());
            event.method = method;
        }
    }

    void UIInputField::ActivateInput() {
        if (m_isEditing || !IsActive() || !IsInteractable()) {
            return;
        }

        auto&& input = SR_UTILS_NS::Input::Instance();
        input.CaptureKeyboard(this);

        m_activationUpdateIndex = input.GetUpdateIndex();
        m_isEditing = true;
        m_caret = m_text.size();
        m_caretTime = 0.f;
        m_isCaretVisible = true;
        m_isDisplayDirty = true;
    }

    void UIInputField::DeactivateInput() {
        if (!m_isEditing) {
            return;
        }

        SR_UTILS_NS::Input::Instance().ReleaseKeyboard(this);

        m_isEditing = false;
        m_isCaretVisible = false;
        m_isDisplayDirty = true;
    }

    void UIInputField::Update(float_t dt) {
        if (m_isEditing) {
            auto&& input = SR_UTILS_NS::Input::Instance();
            if (input.GetUpdateIndex() != m_activationUpdateIndex) {
                if (input.GetMouseDown(SR_UTILS_NS::MouseCode::MouseLeft) && !m_isHovered) {
                    DeactivateInput();
                }
                else {
                    ProcessKeys(dt);
                }
            }

            UpdateCaretBlink(dt);
        }

        if (m_isDisplayDirty) {
            UpdateDisplay();
        }

        Super::Update(dt);
    }

    void UIInputField::ProcessKeys(float_t dt) {
        auto&& input = SR_UTILS_NS::Input::Instance();

        if (input.GetKeyDownRaw(SR_UTILS_NS::KeyCode::Escape)) {
            DeactivateInput();
            Cancel();
            return;
        }

        if (input.GetKeyDownRaw(SR_UTILS_NS::KeyCode::Enter)) {
            if (m_deactivateOnSubmit) {
                DeactivateInput();
            }
            InvokeEvents(m_onSubmitEvents);
            return;
        }

        if (!input.GetTextInput().empty()) {
            InsertText(input.GetTextInput().ToStringView());
        }

        if (IsKeyTriggered(SR_UTILS_NS::KeyCode::BackSpace, dt)) {
            EraseBackward();
        }
        else if (IsKeyTriggered(SR_UTILS_NS::KeyCode::Delete, dt)) {
            EraseForward();
        }
        else if (IsKeyTriggered(SR_UTILS_NS::KeyCode::LeftArrow, dt)) {
            m_caret = GetPreviousCharPosition(m_caret);
            m_caretTime = 0.f;
            m_isDisplayDirty = true;
        }
        else if (IsKeyTriggered(SR_UTILS_NS::KeyCode::RightArrow, dt)) {
            m_caret = GetNextCharPosition(m_caret);
            m_caretTime = 0.f;
            m_isDisplayDirty = true;
        }
        else if (input.GetKeyDownRaw(SR_UTILS_NS::KeyCode::Home)) {
            m_caret = 0;
            m_isDisplayDirty = true;
        }
        else if (input.GetKeyDownRaw(SR_UTILS_NS::KeyCode::End)) {
            m_caret = m_text.size();
            m_isDisplayDirty = true;
        }
    }

    bool UIInputField::IsKeyTriggered(SR_UTILS_NS::KeyCode key, float_t dt) {
        auto&& input = SR_UTILS_NS::Input::Instance();

        if (input.GetKeyDownRaw(key)) {
            m_repeatKey = key;
            m_repeatTime = -SR_INPUT_FIELD_REPEAT_DELAY;
            return true;
        }

        if (m_repeatKey != key || !input.GetKeyRaw(key)) {
            return false;
        }

        m_repeatTime += dt;
        if (m_repeatTime < SR_INPUT_FIELD_REPEAT_INTERVAL) {
            return false;
        }

        m_repeatTime -= SR_INPUT_FIELD_REPEAT_INTERVAL;
        return true;
    }

    void UIInputField::InsertText(SR_UTILS_NS::StringView text) {
        SR_UTILS_NS::String filtered;
        for (SR_UTILS_NS::SizeType i = 0; i < text.size(); ++i) {
            const auto&& symbol = static_cast<uint8_t>(text[i]);
            if (symbol >= 32 && symbol != 127) {
                filtered.push_back(text[i]);
            }
        }

        if (filtered.empty() || m_text.size() + filtered.size() > m_maxLength) {
            return;
        }

        m_text.insert(m_caret, filtered.ToStringView());
        m_caret += filtered.size();
        OnUserEdit();
    }

    void UIInputField::EraseBackward() {
        if (m_caret == 0) {
            return;
        }

        const SR_UTILS_NS::SizeType previous = GetPreviousCharPosition(m_caret);
        m_text.erase(previous, m_caret - previous);
        m_caret = previous;
        OnUserEdit();
    }

    void UIInputField::EraseForward() {
        if (m_caret >= m_text.size()) {
            return;
        }

        m_text.erase(m_caret, GetNextCharPosition(m_caret) - m_caret);
        OnUserEdit();
    }

    void UIInputField::OnUserEdit() {
        m_caretTime = 0.f;
        m_isCaretVisible = true;
        m_isDisplayDirty = true;
        InvokeEvents(m_onValueChangedEvents);
    }

    void UIInputField::UpdateCaretBlink(float_t dt) {
        if (m_caretBlinkPeriod <= 0.f) {
            if (!m_isCaretVisible) {
                m_isCaretVisible = true;
                m_isDisplayDirty = true;
            }
            return;
        }

        m_caretTime += dt;
        while (m_caretTime >= m_caretBlinkPeriod) {
            m_caretTime -= m_caretBlinkPeriod;
        }

        const bool isVisible = m_caretTime < m_caretBlinkPeriod * 0.5f;
        if (isVisible != m_isCaretVisible) {
            m_isCaretVisible = isVisible;
            m_isDisplayDirty = true;
        }
    }

    void UIInputField::UpdateDisplay() {
        m_isDisplayDirty = false;

        if (auto pPlaceholder = m_placeholder.Get()) {
            pPlaceholder->SetEnabled(m_text.empty() && !m_isEditing);
        }

        auto pComponent = m_textComponent.Get();
        if (!pComponent) {
            return;
        }

        m_displayText = m_text;
        if (m_isEditing && m_isCaretVisible) {
            m_displayText.insert(SR_MIN(m_caret, m_text.size()), "|");
        }

        if (auto&& pTextMesh = dynamic_cast<SR_GTYPES_NS::TextMesh*>(pComponent.Get())) {
            pTextMesh->SetText(m_displayText.ToStringView());
        }
        else if (auto&& pText = dynamic_cast<SR_GTYPES_NS::Text*>(pComponent.Get())) {
            pText->SetText(m_displayText.ToStringView());
        }
        else {
            SR_WARN("UIInputField::UpdateDisplay() : text component must be TextMesh or Text, got {}", pComponent->GetMeta()->GetFactoryName());
        }
    }

    SR_UTILS_NS::SizeType UIInputField::GetPreviousCharPosition(SR_UTILS_NS::SizeType position) const {
        position = SR_MIN(position, m_text.size());
        while (position > 0) {
            --position;
            /// продолжения многобайтового символа - 10xxxxxx
            if ((static_cast<uint8_t>(m_text[position]) & 0xC0) != 0x80) {
                break;
            }
        }
        return position;
    }

    SR_UTILS_NS::SizeType UIInputField::GetNextCharPosition(SR_UTILS_NS::SizeType position) const {
        if (position >= m_text.size()) {
            return m_text.size();
        }

        ++position;
        while (position < m_text.size() && (static_cast<uint8_t>(m_text[position]) & 0xC0) == 0x80) {
            ++position;
        }
        return position;
    }
}
