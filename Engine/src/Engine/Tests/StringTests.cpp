//
// Created by Monika on 17.12.2026.
//

#include <Engine/Tests/StringTests.h>

#include <Utils/Common/LexicalCast.h>

#include <Codegen/StringTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult StringTest::Run() {
        SR_TRACY_ZONE;

        if (!TestComparison())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestFind())             { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestModification())     { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestOwnDataArguments()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestStringView())       { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool StringTest::TestComparison() const {
        const SR_UTILS_NS::String null;
        SR_UTILS_NS::String cleared = "text";
        cleared.clear();

        if (!(null == "") || null != "" || !(null == cleared) || !(null == cleared.view()) || !(cleared == null.view())) {
            SR_ERROR("StringTest::TestComparison() : empty strings must be equal regardless of the allocated buffer!");
            return false;
        }
        if (null < cleared || cleared < null) {
            SR_ERROR("StringTest::TestComparison() : equal empty strings must not be ordered!");
            return false;
        }

        const SR_UTILS_NS::String shorter = "ab";
        const SR_UTILS_NS::String longer = "abc";
        const SR_UTILS_NS::String greater = "b";
        if (!(shorter < longer) || longer < shorter || !(longer < greater) || !(greater > longer) || !(null < shorter)) {
            SR_ERROR("StringTest::TestComparison() : the order is not lexicographical!");
            return false;
        }

        if (shorter == longer || shorter == "abc" || !(longer == "abc")) {
            SR_ERROR("StringTest::TestComparison() : wrong equality of non-empty strings!");
            return false;
        }

        return true;
    }

    bool StringTest::TestFind() const {
        const SR_UTILS_NS::String text = "dir/sub\\file.tar.gz";

        if (text.find('/') != 3 || text.find('.', 13) != 16 || text.find("ub") != 5 || text.find(".", 13) != 16) {
            SR_ERROR("StringTest::TestFind() : find returned a wrong position!");
            return false;
        }
        if (text.find('?') != SR_UTILS_NS::String::npos || text.find("file", 9) != SR_UTILS_NS::String::npos || text.find('d', 100) != SR_UTILS_NS::String::npos) {
            SR_ERROR("StringTest::TestFind() : find must return npos when nothing is found!");
            return false;
        }
        if (text.find_first_of("\\/") != 3 || text.find_first_of("\\/", 4) != 7) {
            SR_ERROR("StringTest::TestFind() : find_first_of returned a wrong position!");
            return false;
        }
        if (text.find_last_of("\\/") != 7 || text.find_last_of("\\/", 6) != 3 || text.find_last_of('.') != 16 || text.rfind('.') != 16 || text.rfind('.', 15) != 12) {
            SR_ERROR("StringTest::TestFind() : the search from the end returned a wrong position!");
            return false;
        }
        if (!text.starts_with("dir") || text.starts_with("sub") || !text.ends_with(".gz") || text.ends_with(".tar") || !text.contains("file")) {
            SR_ERROR("StringTest::TestFind() : wrong starts_with, ends_with or contains!");
            return false;
        }
        if (text.substr(4, 3) != "sub" || text.substr(16) != ".gz" || !text.substr(100).empty()) {
            SR_ERROR("StringTest::TestFind() : wrong substr!");
            return false;
        }

        return true;
    }

    bool StringTest::TestModification() const {
        SR_UTILS_NS::String text;

        (void)text.insert(0, "");
        if (!text.empty()) {
            SR_ERROR("StringTest::TestModification() : insert of an empty string must not change the string!");
            return false;
        }

        for (uint32_t i = 0; i < 100; ++i) {
            text += 'a';
            text += "bc";
        }
        if (text.size() != 300 || text.substr(297) != "abc" || text.c_str()[300] != '\0') {
            SR_ERROR("StringTest::TestModification() : wrong content after a series of additions!");
            return false;
        }

        text = "0123456789";
        (void)text.insert(5, "-");
        text.erase(0, 1);
        text.erase(8);
        if (text != "1234-567") {
            SR_ERROR("StringTest::TestModification() : wrong content after insert and erase: {}", text);
            return false;
        }

        text.erase(100);
        text.erase(text.size(), 1);
        if (text != "1234-567") {
            SR_ERROR("StringTest::TestModification() : erase past the end must not change the string!");
            return false;
        }

        text.resize(10, '+');
        text.shrink_to_fit();
        if (text != "1234-567++" || text.capacity() != 10) {
            SR_ERROR("StringTest::TestModification() : wrong content after resize and shrink_to_fit: {}", text);
            return false;
        }

        SR_UTILS_NS::String grown;
        uint32_t reallocations = 0;
        for (uint32_t i = 0; i < 1000; ++i) {
            const auto capacity = grown.capacity();
            grown.resize(grown.size() + 1, 'a');
            reallocations += grown.capacity() != capacity ? 1 : 0;
        }
        if (grown.size() != 1000 || grown.find_first_of('a') != 0 || grown.back() != 'a' || reallocations > 16) {
            SR_ERROR("StringTest::TestModification() : wrong result of a series of resizes, reallocations: {}!", reallocations);
            return false;
        }

        SR_UTILS_NS::String moved = std::move(text);
        if (moved != "1234-567++" || !text.empty()) {
            SR_ERROR("StringTest::TestModification() : wrong result of a move!");
            return false;
        }

        return true;
    }

    bool StringTest::TestOwnDataArguments() const {
        SR_UTILS_NS::String text = "abcd";
        for (uint32_t i = 0; i < 5; ++i) {
            text += text;
        }
        if (text.size() != 128 || !text.starts_with("abcdabcd") || !text.ends_with("abcdabcd")) {
            SR_ERROR("StringTest::TestOwnDataArguments() : wrong result of adding a string to itself!");
            return false;
        }

        text = "key=value";
        text.shrink_to_fit();
        text.append(text.begin() + 3, text.end());
        if (text != "key=value=value") {
            SR_ERROR("StringTest::TestOwnDataArguments() : wrong result of adding a part of the string to itself: {}", text);
            return false;
        }

        text = text.ToStringView().substr(4, 5);
        if (text != "value") {
            SR_ERROR("StringTest::TestOwnDataArguments() : wrong result of assigning a part of the string to itself: {}", text);
            return false;
        }

        (void)text.insert(1, text.ToStringView());
        if (text != "vvaluealue") {
            SR_ERROR("StringTest::TestOwnDataArguments() : wrong result of inserting the string into itself: {}", text);
            return false;
        }

        return true;
    }

    bool StringTest::TestStringView() const {
        const SR_UTILS_NS::StringView view = "a,b,c";
        const SR_UTILS_NS::String comma = ",";

        if (view.find(comma, 2) != 3 || view.find(comma.view(), 2) != 3 || view.find(comma.ToStringView(), 2) != 3 || view.find(",", 2) != 3 || view.find(',', 2) != 3) {
            SR_ERROR("StringTest::TestStringView() : find must start from the given position for every argument type!");
            return false;
        }
        if (view.find_last_of(";,") != 3 || view.find_last_of(";,", 2) != 1 || view.find_last_of(',') != 3) {
            SR_ERROR("StringTest::TestStringView() : find_last_of returned a wrong position!");
            return false;
        }

        SR_UTILS_NS::StringView prefix = view;
        SR_UTILS_NS::StringView suffix = view;
        prefix.erase(0, 2);
        suffix.erase(3);
        if (prefix != "b,c" || suffix != "a,b") {
            SR_ERROR("StringTest::TestStringView() : wrong result of erase: {}, {}", prefix, suffix);
            return false;
        }

        if (view.substr(2, 1) != "b" || !view.substr(10).empty() || !view.starts_with("a,") || !view.ends_with(",c")) {
            SR_ERROR("StringTest::TestStringView() : wrong substr, starts_with or ends_with!");
            return false;
        }

        return true;
    }

    SR_UTILS_NS::TestExecutionResult LexicalCastTest::Run() {
        SR_TRACY_ZONE;

        if (!TestIntegers())      { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestFloatingPoint()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestViewBounds())    { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool LexicalCastTest::TestIntegers() const {
        if (SR_UTILS_NS::LexicalCast<int32_t>("-2147483648") != SR_INT32_MIN || SR_UTILS_NS::LexicalCast<int32_t>(" +42px") != 42) {
            SR_ERROR("LexicalCastTest::TestIntegers() : wrong int32_t!");
            return false;
        }
        if (SR_UTILS_NS::LexicalCast<uint32_t>("4294967295") != SR_UINT32_MAX || SR_UTILS_NS::LexicalCast<uint32_t>("-1") != SR_UINT32_MAX) {
            SR_ERROR("LexicalCastTest::TestIntegers() : wrong uint32_t!");
            return false;
        }
        if (SR_UTILS_NS::LexicalCast<uint64_t>("18446744073709551615") != SR_UINT64_MAX || SR_UTILS_NS::LexicalCast<int64_t>("-9223372036854775807") != -9223372036854775807) {
            SR_ERROR("LexicalCastTest::TestIntegers() : wrong 64-bit integer!");
            return false;
        }

        uint16_t value = 0;
        if (SR_UTILS_NS::Details::ParseInteger<uint16_t>("65536", value) || SR_UTILS_NS::Details::ParseInteger<uint16_t>("", value) || SR_UTILS_NS::Details::ParseInteger<uint16_t>("px", value)) {
            SR_ERROR("LexicalCastTest::TestIntegers() : a value out of range and text without digits must not be parsed!");
            return false;
        }

        return true;
    }

    bool LexicalCastTest::TestFloatingPoint() const {
        if (!SR_EQUALS(SR_UTILS_NS::LexicalCast<float_t>("-1.5f"), -1.5f) || !SR_EQUALS(SR_UTILS_NS::LexicalCast<double_t>("2.5e2"), 250.0)) {
            SR_ERROR("LexicalCastTest::TestFloatingPoint() : wrong floating point number!");
            return false;
        }

        float_t value = 0.f;
        if (SR_UTILS_NS::Details::ParseFloatingPoint<float_t>("", value) || SR_UTILS_NS::Details::ParseFloatingPoint<float_t>("px", value)) {
            SR_ERROR("LexicalCastTest::TestFloatingPoint() : text without digits must not be parsed!");
            return false;
        }

        return true;
    }

    bool LexicalCastTest::TestViewBounds() const {
        const SR_UTILS_NS::StringView digits = "123456";

        if (SR_UTILS_NS::LexicalCast<int32_t>(digits.substr(1, 2)) != 23 || SR_UTILS_NS::LexicalCast<uint64_t>(digits.substr(0, 3)) != 123) {
            SR_ERROR("LexicalCastTest::TestViewBounds() : an integer was read past the end of the view!");
            return false;
        }
        if (!SR_EQUALS(SR_UTILS_NS::LexicalCast<float_t>(digits.substr(2, 2)), 34.f)) {
            SR_ERROR("LexicalCastTest::TestViewBounds() : a floating point number was read past the end of the view!");
            return false;
        }

        return true;
    }
}
