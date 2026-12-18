//
// Created by Monika on 11.12.2026.
//

#include <Engine/Tests/LocalizationTests.h>

#include <Graphics/Font/RichText.h>

#include <Utils/Localization/LocalizationCatalog.h>

#include <Codegen/LocalizationTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult LocalizationTest::Run() {
        SR_TRACY_ZONE;

        bool isSuccess = TestMessages();
        isSuccess = TestPlural() && isSuccess;
        isSuccess = TestRichText() && isSuccess;
        return isSuccess ? SR_UTILS_NS::TestExecutionResult::Success : SR_UTILS_NS::TestExecutionResult::Error;
    }

    bool LocalizationTest::Check(const SR_UTILS_NS::Localization::LocalizationCatalog& catalog, SR_UTILS_NS::StringView pattern,
        std::span<const SR_UTILS_NS::Localization::MessageArgument> arguments, SR_UTILS_NS::StringView expected) const
    {
        SR_UTILS_NS::String result;
        SR_UTILS_NS::Localization::MessageFormatter(catalog, arguments).Append(pattern, result);
        if (result.ToStringView() == expected) {
            return true;
        }
        SR_ERROR("LocalizationTest::Check() : '{}' gives '{}', expected '{}'", pattern, result, expected);
        return false;
    }

    bool LocalizationTest::TestMessages() const {
        SR_UTILS_NS::Localization::LocalizationCatalog english;
        SR_UTILS_NS::Localization::LocalizationCatalog russian;

        SR_UTILS_NS::Localization::LanguageInfo language;
        language.code = "en";
        language.groupSeparator = ",";
        english.SetLanguage(language);
        language.code = "ru";
        language.decimalSeparator = ",";
        language.groupSeparator = " ";
        russian.SetLanguage(language);
        russian.SetFallback(&english);

        if (!english.AddMessages(R"({ "item": { "stick": "Stick" }, "only": { "english": "English {item}" } })", "en") ||
            !russian.AddMessages(R"({ "item": { "stick": "Палка", "stick.acc": "палку", "stick.gender": "f", "stone": "Камень" }, "add": "Добавить {item.acc}",
                "pair": "{first} и {second}", "pair.acc": "{first.acc} и {second.acc}", "pair.gender": "{first.gender}" })", "ru")) {
            return false;
        }

        const std::array<SR_UTILS_NS::Localization::MessageArgument, 8> arguments = {{
            { "item", "@item.stick" }, { "stone", "@item.stone" }, { "name", "Igor" }, { "distance", "1384400.25" }, { "broken", "@nothing" },
            { "pair", "@pair(first=@item.stick,second=@item.stone)" },
            { "nested", "@pair(first=@pair(first=@item.stone,second=1),second=@item.stick)" },
            { "brokenPair", "@nothing(first=1)" }
        }};

        bool isSuccess = Check(russian, "{name}: {item}", arguments, "Igor: Палка");
        isSuccess = Check(russian, "{@add}!", arguments, "Добавить палку!") && isSuccess;
        isSuccess = Check(russian, "{@only.english}", arguments, "English Палка") && isSuccess;
        isSuccess = Check(russian, "{stone.acc}", arguments, "Камень") && isSuccess;
        isSuccess = Check(russian, "{item.gender, select, f{погасла} other{погас}}", arguments, "погасла") && isSuccess;
        isSuccess = Check(russian, "{stone.gender, select, f{погасла} other{погас}}", arguments, "погас") && isSuccess;
        isSuccess = Check(russian, "{pair}, {pair.acc}, {name}", arguments, "Палка и Камень, палку и Камень, Igor") && isSuccess;
        isSuccess = Check(russian, "{nested}", arguments, "Камень и 1 и Палка") && isSuccess;
        isSuccess = Check(russian, "{pair.gender, select, f{погасла} other{погас}}", arguments, "погасла") && isSuccess;
        isSuccess = Check(russian, "{brokenPair}", arguments, "@nothing(first=1)") && isSuccess;
        isSuccess = Check(russian, "{distance, number, 1} / {distance, number}", arguments, "1 384 400,2 / 1 384 400,25") && isSuccess;
        isSuccess = Check(english, "{distance, number, 0}", arguments, "1,384,400") && isSuccess;
        isSuccess = Check(russian, "\\{name\\} {unknown} {broken} # }", arguments, "{name} {unknown} @nothing # }") && isSuccess;
        return isSuccess;
    }

    bool LocalizationTest::TestPlural() const {
        SR_UTILS_NS::Localization::LanguageInfo language;
        language.code = "ru";
        language.decimalSeparator = ",";

        SR_UTILS_NS::Localization::LocalizationCatalog russian;
        russian.SetLanguage(language);

        static constexpr SR_UTILS_NS::StringView PATTERN = "{count, plural, =0{пусто} one{# камень} few{# камня} many{# камней} other{# камня}}";
        static constexpr std::array<std::array<SR_UTILS_NS::StringView, 2>, 9> CASES = {{
            {{ "0", "пусто" }}, {{ "1", "1 камень" }}, {{ "3", "3 камня" }}, {{ "5", "5 камней" }}, {{ "11", "11 камней" }},
            {{ "14", "14 камней" }}, {{ "21", "21 камень" }}, {{ "1002", "1 002 камня" }}, {{ "1.5", "1,5 камня" }}
        }};

        bool isSuccess = true;
        for (auto&& item : CASES) {
            const std::array<SR_UTILS_NS::Localization::MessageArgument, 1> arguments = {{ { "count", item[0] } }};
            isSuccess = Check(russian, PATTERN, arguments, item[1]) && isSuccess;
        }
        return isSuccess;
    }

    bool LocalizationTest::TestRichText() const {
        SR_UTILS_NS::String text;
        SR_UTILS_NS::Vector<SR_GTYPES_NS::TextStyle> styles;
        SR_UTILS_NS::Vector<SR_GTYPES_NS::RichTextMarker> markers;

        SR_GTYPES_NS::RichText::Parse("Жми <b>[E]</b>,<w=0.25> a << b < c <color=#ff0000><i>да", text, styles, markers);

        if (text != "Жми [E], a < b < c да") {
            SR_ERROR("LocalizationTest::TestRichText() : wrong text '{}'", text);
            return false;
        }

        if (styles.size() != 3 || markers.size() != 1) {
            SR_ERROR("LocalizationTest::TestRichText() : {} styles and {} markers", styles.size(), markers.size());
            return false;
        }

        const bool isBold = styles[0].bold && styles[0].begin == 4 && styles[0].end == 7;
        const bool isColored = SR_EQUALS(styles[1].color.x, 1.f) && SR_EQUALS(styles[1].color.y, 0.f) && styles[1].begin == 19 && styles[1].end == 21;
        const bool isMarked = markers[0].name == "w" && markers[0].value == "0.25" && markers[0].begin == 8 && markers[0].end == 8;
        if (!isBold || !isColored || !styles[2].italic || !isMarked) {
            SR_ERROR("LocalizationTest::TestRichText() : wrong ranges: bold {}-{}, color {}-{}, marker {}", styles[0].begin, styles[0].end, styles[1].begin, styles[1].end, markers[0].begin);
            return false;
        }
        return true;
    }
}
