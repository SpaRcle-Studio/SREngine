//
// Created by Monika on 22.12.2026.
//

#include <Engine/Automation/AutomationCommands.h>
#include <Engine/Automation/Automation.h>
#include <Engine/Engine.h>

#include <Graphics/Render/RenderContext.h>
#include <Graphics/Settings/ActiveGraphicsSettings.h>

#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Value.h>

namespace SR_CORE_NS::AutomationCommands {
    static constexpr double_t AUTOMATION_GRAPHICS_SETTINGS_TIMEOUT = 30.0;

    /// Reflection::SerializeValue не поддерживает Optional: пустое - null, иначе простой вид значения
    static SR_UTILS_NS::JsonValue DescribeValue(const SR_UTILS_NS::Reflection::Value& value) {
        if (value.IsValid() && value.GetTypeInfo().kind == SR_UTILS_NS::Reflection::TypeKind::Optional) {
            auto&& optional = value.AsOptional();
            if (!optional.HasValue()) {
                return SR_UTILS_NS::JsonValue();
            }
            return DescribeValue(optional.CopyValue());
        }

        auto&& entry = AutomationJson::MakeObject();
        SetValueJson(entry, value);
        auto&& plain = AutomationJson::Find(entry.View(), "value");
        return plain.IsValid() ? plain.Clone() : SR_UTILS_NS::JsonValue();
    }

    static SR_UTILS_NS::String ApplyValue(const SR_UTILS_NS::JsonValueView& plain, SR_UTILS_NS::Reflection::Value& value) {
        if (value.GetTypeInfo().kind != SR_UTILS_NS::Reflection::TypeKind::Optional) {
            return ApplyJson(plain, SR_UTILS_NS::JsonValueView(), value);
        }

        auto&& optional = value.AsOptional();
        if (!plain.IsValid() || plain.GetKind() == SR_UTILS_NS::JsonValueKind::Null) {
            optional.Reset();
            return SR_UTILS_NS::String();
        }

        SR_UTILS_NS::Reflection::Value item = optional.CopyValue();
        if (const auto error = ApplyJson(plain, SR_UTILS_NS::JsonValueView(), item); !error.empty()) {
            return error;
        }
        return optional.SetValue(item.AsRef()) ? SR_UTILS_NS::String() : "the optional value cannot be assigned";
    }

    /// По свойствам, а не сериализацией: Serializable пишет только отличия от значений по умолчанию
    static SR_UTILS_NS::JsonValue DescribeGraphicsSettings(SR_GRAPH_NS::ActiveGraphicsSettings settings) {
        auto&& values = AutomationJson::MakeObject();
        settings.GetMeta()->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
            values.Set(property.GetName().ToStringView(), DescribeValue(property.Get(&settings)));
        });

        auto&& result = AutomationJson::MakeObject();
        result.Set("value", values);
        return result;
    }

    /// Пустая строка - успех
    static SR_UTILS_NS::String ApplyGraphicsSettings(const SR_UTILS_NS::JsonValueView& plain, SR_GRAPH_NS::ActiveGraphicsSettings& settings) {
        if (!plain.IsValid() || plain.GetKind() != SR_UTILS_NS::JsonValueKind::Object) {
            return "value must be an object of ActiveGraphicsSettings fields";
        }

        for (uint32_t i = 0; i < plain.GetCount(); ++i) {
            const SR_UTILS_NS::String name = plain.GetKey(i);
            auto&& pProperty = settings.GetMeta()->FindProperty(SR_UTILS_NS::StringAtom(name));
            if (!pProperty) {
                return "ActiveGraphicsSettings has no field '{}'"_format(name);
            }

            SR_UTILS_NS::Reflection::Value value = pProperty->Get(&settings).Copy();
            if (const auto error = ApplyValue(AutomationJson::Find(plain, name), value); !error.empty()) {
                return "{}: {}"_format(name, error);
            }
            pProperty->Set(&settings, value);
        }

        return SR_UTILS_NS::String();
    }

    void RegisterRender(Automation& automation) {
        automation.RegisterCommand(AutomationCommand {
            "render.settings",
            "Graphics settings (ActiveGraphicsSettings fields) with changes not applied yet, as plain JSON in value",
            "",
            [](AutomationCall& call, Engine& engine) {
                call.Succeed(DescribeGraphicsSettings(engine.GetGraphicsSettings()));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "render.settings.set",
            "Changes graphics settings as the settings window does, without saving them to the user file; completes when they are applied "
            "(changed shaders and techniques are rebuilt in the following frames, wait.idle after it). The settings before Automation return "
            "when the last connection that changed them closes",
            "value: json - fields of ActiveGraphicsSettings to change, as render.settings returns; timeout: number - seconds, default 30",
            [](AutomationCall& call, Engine& engine) {
                if (!engine.GetRenderContext()) {
                    call.Fail("the engine has no render context");
                    return;
                }

                SR_GRAPH_NS::ActiveGraphicsSettings settings = engine.GetGraphicsSettings();
                if (const auto error = ApplyGraphicsSettings(call.GetParam("value"), settings); !error.empty()) {
                    call.Fail(error);
                    return;
                }

                Automation::Instance().ChangeGraphicsSettings(call.GetClient(), engine, settings);

                call.Wait([](AutomationCall& call, Engine& engine) {
                    if (!engine.HasPendingGraphicsSettings()) {
                        call.Succeed(DescribeGraphicsSettings(engine.GetGraphicsSettings()));
                    }
                }, AUTOMATION_GRAPHICS_SETTINGS_TIMEOUT);
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "render.macros",
            "Shader macros of the render context: graphics settings, presets and debug views (SR_DEBUG_MOTION_VECTORS, SR_DEFINE_WIREFRAME...)",
            "",
            [](AutomationCall& call, Engine& engine) {
                auto&& pRenderContext = engine.GetRenderContext();
                if (!pRenderContext) {
                    call.Fail("the engine has no render context");
                    return;
                }

                auto&& macros = AutomationJson::MakeArray();
                for (auto&& macro : pRenderContext->GetShaderMacros()) {
                    auto&& entry = AutomationJson::MakeObject();
                    entry.Set("name", AutomationJson::MakeString(macro.define.ToStringView()));
                    entry.Set("value", AutomationJson::MakeString(macro.value));
                    macros.Append(entry);
                }

                auto&& result = AutomationJson::MakeObject();
                result.Set("macros", macros);
                call.Succeed(std::move(result));
            }
        });

        automation.RegisterCommand(AutomationCommand {
            "render.macro",
            "Defines or removes a shader macro of the render context and reloads shaders, as the editor Options menu does; wait.idle after it. "
            "Macros of graphics settings are set again by render.settings.set. The previous state returns when the last connection that changed "
            "macros closes",
            "name: string; enabled: bool - default true",
            [](AutomationCall& call, Engine& engine) {
                if (!engine.GetRenderContext()) {
                    call.Fail("the engine has no render context");
                    return;
                }

                const SR_UTILS_NS::String name = call.GetString("name");
                if (name.empty()) {
                    call.Fail("name is required");
                    return;
                }

                Automation::Instance().ChangeShaderMacro(call.GetClient(), engine, SR_UTILS_NS::StringAtom(name), call.GetBool("enabled", true));
                call.Succeed();
            }
        });
    }
}
