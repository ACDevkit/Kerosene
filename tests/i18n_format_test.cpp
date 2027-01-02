// Kerosene - the real locale loader with two in-memory files. A translation that loses
// every placeholder must fall back to English just like one with the wrong placeholder.
//
//   cl /std:c++17 /EHsc /MT /utf-8 /W4 /WX /wd4324 /D_CRT_SECURE_NO_WARNINGS /Isrc /Isdk\vicehook\inc tests\i18n_format_test.cpp
#define NOMINMAX
#define VICEHOOK_BUILDING
#include "../src/i18n.cpp"

#include <cstdio>

namespace util {
void log(const char*, ...) {}
std::wstring dataDir() { return L""; }
std::wstring toWide(const std::string& s) { return {s.begin(), s.end()}; }
std::string toUtf8(const std::wstring&) { return {}; }
std::string upper(std::string s) { return s; }
std::string trim(const std::string& s) { return s; }
bool Ini::load(const std::wstring&) { return false; }
std::string Ini::get(const std::string&, const std::string& def) const { return def; }
std::vector<std::string> readLines(const std::wstring& path) {
    if (path == L"locales\\en-US.ini") return {
        "text.1F78D90E823ED056=%d outfit slots",
        "text.0A9CDF61BDB4A892=Body Shape: %s",
        "text.8FA7D64D12447AAA=%d%%",
        "name.test.literal=100% is enough",
        "name.test.wrong=Count: %d",
    };
    if (path == L"locales\\zh-CN.ini") return {
        "text.1F78D90E823ED056=服装栏位",
        "text.0A9CDF61BDB4A892=体型：%s",
        "text.8FA7D64D12447AAA=",
        "name.test.literal=足够了",
        "name.test.wrong=数量：%s",
        "name.test.extra=额外",
        "name.test.unknown=%d",
    };
    return {};
}
}  // namespace util

int main() {
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { std::printf("FAIL  %s\n", what); ++failed; }
    };
    i18n::setLanguage("zh-CN");
    check(i18n::tr("%d outfit slots") == "%d outfit slots", "missing count");
    check(i18n::tr("%d%%") == "%d%%", "empty translation of a percentage");
    check(i18n::tr("Body Shape: %s") == "体型：%s", "matching format");
    check(i18n::name("test", "literal", "100% is enough") == "足够了", "percent in prose");
    check(i18n::name("test", "wrong", "Count: %d") == "Count: %d", "different conversion");
    check(i18n::name("test", "extra", "Extra") == "额外", "plain text without an English entry");
    check(i18n::name("test", "unknown", "Unknown") == "Unknown", "format without an English entry");
    std::printf("Locale formats: %d failed\n", failed);
    return failed ? 1 : 0;
}
