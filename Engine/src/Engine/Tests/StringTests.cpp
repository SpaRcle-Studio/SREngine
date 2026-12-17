//
// Created by Monika on 17.12.2026.
//

#include <Engine/Tests/StringTests.h>

#include <Utils/Common/LexicalCast.h>
#include <Utils/Common/StringUtils.h>
#include <Utils/Common/ToString.h>
#include <Utils/Lexer/LexerUtils.h>
#include <Utils/Localization/Encoding.h>
#include <Utils/Types/UnicodeString.h>

#include <Codegen/StringTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult StringTest::Run() {
        SR_TRACY_ZONE;

        if (!TestComparison())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestFind())             { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestModification())     { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestOwnDataArguments()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestStringView())       { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestHash())             { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestPathHash())         { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestCodeUnitString())   { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestToString())         { return SR_UTILS_NS::TestExecutionResult::Error; }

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

        SR_UTILS_NS::String reserved;
        reserved.reserve(16);
        if (!reserved.empty() || reserved.c_str()[0] != '\0') {
            SR_ERROR("StringTest::TestModification() : reserve must leave an empty null-terminated string!");
            return false;
        }

        if (SR_UTILS_NS::String(3, '-') != "---" || !SR_UTILS_NS::String(0, '-').empty()) {
            SR_ERROR("StringTest::TestModification() : wrong string of repeated characters!");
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
        if (SR_UTILS_NS::StringView("\t\tab").find_first_not_of('\t') != 2 || view.find_first_not_of('a', 1) != 1 || SR_UTILS_NS::StringView("\t").find_first_not_of('\t') != SR_UTILS_NS::StringView::npos) {
            SR_ERROR("StringTest::TestStringView() : find_first_not_of returned a wrong position!");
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

        static constexpr SR_UTILS_NS::StringView constant = "text";
        static_assert(constant.size() == 4 && !constant.empty() && constant[1] == 'e' && constant == "text" && constant != "test");

        const SR_UTILS_NS::String null;
        const SR_UTILS_NS::StringView nullView = null;
        if (nullView.data() == nullptr || nullView != SR_UTILS_NS::StringView() || nullView < SR_UTILS_NS::StringView()) {
            SR_ERROR("StringTest::TestStringView() : a view of an empty string must be null-terminated and equal to an empty view!");
            return false;
        }

        const SR_UTILS_NS::StringView cyrillic = "\xD0\x96";
        if (!(SR_UTILS_NS::StringView("z") < cyrillic) || cyrillic < SR_UTILS_NS::StringView("z")) {
            SR_ERROR("StringTest::TestStringView() : characters must be compared as unsigned!");
            return false;
        }

        return true;
    }

    /// The values are stored in caches and assets: they must not depend on the platform or change between versions.
    bool StringTest::TestHash() const {
        static_assert(SR_UTILS_NS::ComputeHash(SR_UTILS_NS::StringView("foobar")) == 0x85944171f73967e8ULL);

        const SR_UTILS_NS::String text = "foobar";
        const SR_UTILS_NS::StringView view = text;
        if (SR_HASH_STR(text) != 0x85944171f73967e8ULL || SR_HASH_STR_VIEW(view) != 0x85944171f73967e8ULL || SR_HASH_STR("foobar") != 0x85944171f73967e8ULL) {
            SR_ERROR("StringTest::TestHash() : wrong hash of a string!");
            return false;
        }
        if (SR_HASH(text) != SR_HASH_STR(text) || SR_HASH(view) != SR_HASH_STR(text) || SR_UTILS_NS::StringAtom(view).GetHash() != SR_HASH_STR(text)) {
            SR_ERROR("StringTest::TestHash() : the hash must not depend on the string type!");
            return false;
        }
        if (SR_HASH_STR("") != 0xcbf29ce484222325ULL || SR_HASH(SR_UTILS_NS::String()) != SR_HASH_STR("") || SR_HASH(SR_UTILS_NS::StringView()) != SR_HASH_STR("")) {
            SR_ERROR("StringTest::TestHash() : wrong hash of an empty string!");
            return false;
        }
        if (SR_HASH_STR("\xD0\x96") != 0x0af5f207b744ebbbULL) {
            SR_ERROR("StringTest::TestHash() : wrong hash of a string with non-ASCII characters!");
            return false;
        }

        return true;
    }

    bool StringTest::TestPathHash() const {
        const uint64_t firstHash = SR_UTILS_NS::Path("dir/first").GetHash();
        const uint64_t secondHash = SR_UTILS_NS::Path("dir/second").GetHash();

        SR_UTILS_NS::Path path = "dir/first";
        if (path.GetHash() != firstHash || firstHash == secondHash) {
            SR_ERROR("StringTest::TestPathHash() : wrong hash of a path!");
            return false;
        }

        path = "dir/second";
        const bool isCharactersHashValid = path.GetHash() == secondHash;
        path = SR_UTILS_NS::String("dir/first");
        const bool isStringHashValid = path.GetHash() == firstHash;
        path = SR_UTILS_NS::StringView("dir/second");
        const bool isViewHashValid = path.GetHash() == secondHash;
        if (!isCharactersHashValid || !isStringHashValid || !isViewHashValid) {
            SR_ERROR("StringTest::TestPathHash() : the hash was not updated after an assignment!");
            return false;
        }

        path.GetInternalUnsafeString() = "dir/first";
        if (path.GetHash() != firstHash) {
            SR_ERROR("StringTest::TestPathHash() : the hash was not updated after a change of the internal string!");
            return false;
        }

        const SR_UTILS_NS::Path moved = std::move(path);
        if (moved.GetHash() != firstHash || path.GetHash() != SR_UTILS_NS::Path().GetHash()) {
            SR_ERROR("StringTest::TestPathHash() : wrong hash after a move!");
            return false;
        }

        return true;
    }

    bool StringTest::TestCodeUnitString() const {
        SR_UTILS_NS::WideString wide;
        if (!wide.empty() || wide.c_str()[0] != L'\0' || wide.begin() != wide.end() || wide != SR_UTILS_NS::WideString(L"")) {
            SR_ERROR("StringTest::TestCodeUnitString() : an empty string must be null-terminated!");
            return false;
        }

        wide = L"host";
        wide += L"/path";
        wide.push_back(L'?');
        if (wide != L"host/path?" || wide.size() != 10 || wide.c_str()[10] != L'\0' || wide.find(L'/') != 4 || wide.find(L'/', 5) != SR_UTILS_NS::WideString::npos) {
            SR_ERROR("StringTest::TestCodeUnitString() : wrong result of additions or find!");
            return false;
        }

        wide.erase(wide.begin() + 4, wide.begin() + 9);
        if (wide != L"host?" || wide.c_str()[5] != L'\0') {
            SR_ERROR("StringTest::TestCodeUnitString() : wrong result of erase!");
            return false;
        }

        const SR_UTILS_NS::String source = "Ab \xD0\x96 \xE2\x82\xAC \xF0\x9F\x98\x80";

        const SR_UTILS_NS::UnicodeString unicode = source;
        if (unicode.size() != 8 || unicode[3] != 0x0416 || unicode[5] != 0x20AC || unicode[7] != 0x1F600) {
            SR_ERROR("StringTest::TestCodeUnitString() : wrong code points, count: {}", unicode.size());
            return false;
        }

        SR_UTILS_NS::String restored;
        SR_UTILS_NS::Localization::UtfToUtf<char, char32_t>(restored, unicode.begin(), unicode.end());
        if (restored != source) {
            SR_ERROR("StringTest::TestCodeUnitString() : UTF-32 was not restored to the same text: {}", restored);
            return false;
        }

        SR_UTILS_NS::StringUtils::Instance().ConvertToWideString(source.data(), static_cast<uint32_t>(source.size()), wide);
        SR_UTILS_NS::StringUtils::Instance().ConvertToUTF8(wide.data(), static_cast<uint32_t>(wide.size()), restored);
        if (restored != source) {
            SR_ERROR("StringTest::TestCodeUnitString() : the wide string was not restored to the same text: {}", restored);
            return false;
        }

        return true;
    }

    bool StringTest::TestToString() const {
        if (SR_UTILS_NS::ToString(SR_INT32_MIN) != "-2147483648" || SR_UTILS_NS::ToString(SR_UINT64_MAX) != "18446744073709551615" || SR_UTILS_NS::ToString(static_cast<uint8_t>(65)) != "65") {
            SR_ERROR("StringTest::TestToString() : wrong integer!");
            return false;
        }
        if (SR_UTILS_NS::ToString(1.5f) != "1.500000" || SR_UTILS_NS::ToString(-0.25) != "-0.250000") {
            SR_ERROR("StringTest::TestToString() : wrong floating point number!");
            return false;
        }
        if (SR_MATH_NS::FVector2(1.f, -2.5f).ToString() != "(1.000000, -2.500000)" || SR_MATH_NS::IVector3(1, -2, 3).ToString() != "(1, -2, 3)") {
            SR_ERROR("StringTest::TestToString() : wrong vector!");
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

        const SR_UTILS_NS::StringView mixed = "-12.5px";
        if (!SR_MATH_NS::IsNumber(mixed.substr(0, 5)) || SR_MATH_NS::IsNumber(mixed) || SR_MATH_NS::IsNumber(SR_UTILS_NS::StringView())) {
            SR_ERROR("LexicalCastTest::TestViewBounds() : IsNumber must check exactly the characters of the view!");
            return false;
        }
        if (!SR_MATH_NS::IsIntegerNumber(mixed.substr(0, 3)) || SR_MATH_NS::IsIntegerNumber(mixed.substr(0, 5)) || SR_MATH_NS::IsIntegerNumber(SR_UTILS_NS::StringView())) {
            SR_ERROR("LexicalCastTest::TestViewBounds() : IsIntegerNumber must check exactly the characters of the view!");
            return false;
        }
        if (SR_UTILS_NS::LexerDetails::IsIdentifier("1abc") || !SR_UTILS_NS::LexerDetails::IsIdentifier("abc1")) {
            SR_ERROR("LexicalCastTest::TestViewBounds() : an identifier must not start with a digit!");
            return false;
        }

        return true;
    }
}
