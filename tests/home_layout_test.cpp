// Category Customization's rules (src/home_layout.h): the order of the Main Menu's rows with categories that come and go, moving
// one, the icon files' names, and the typed characters that are kept.
#include "../src/home_layout.h"

#include <cstdio>
#include <string>
#include <vector>

int main() {
    using namespace homelayout;
    using List = std::vector<std::string>;
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        failed += !ok;
    };
    // The icon files' names
    check(slug("Player") == "player" && slug("Search All") == "search_all" && slug("NPC Inspector") == "npc_inspector", "names in lower case with underscores");
    check(slug("Creator & Freecam") == "creator_freecam", "& leaves one underscore");
    check(slug("  A -- 2 ") == "a_2" && slug("&").empty(), "no underscore at either end");

    // Typed characters
    check(cleanChars(">") == ">" && cleanChars("[*]") == "[*]" && cleanChars("%s#") == "%s#", "ordinary characters stay, % # [ too");
    check(cleanChars("a|b=c") == "abc", "| and = are taken out");
    check(cleanChars("\r\n\t\x01\x7F").empty() && cleanChars("\n>\r") == ">", "line breaks, tabs and control characters too");
    check(cleanChars("  > ") == ">" && cleanChars("   ").empty(), "no spaces at the ends");
    check(cleanChars("a b") == "a b" && cleanChars("a  b") == "a", "a space inside stays, never at the end once cut");
    check(cleanChars("abcdef") == "abc", "three characters at most");
    check(cleanChars("\xC2\xBB\xE2\x98\x85\xF0\x9F\x9A\x97x") == "\xC2\xBB\xE2\x98\x85\xF0\x9F\x9A\x97", "counted as characters, not bytes");
    check(cleanChars("\xE2\x80\x8B\xE2\x80\xAE>\xEF\xBB\xBF") == ">", "zero-width and direction marks are taken out");
    check(cleanChars("\xFF\xC2>") == ">" && cleanChars("\xC0\xAF") == "" && cleanChars("\xE2\x98") == "", "bytes that aren't UTF-8 are taken out");

    // The order
    const List usual{"Search", "Player", "Weapons", "Workshop", "Addons", "Settings"};
    check(merge({}, usual) == usual, "nothing saved: the usual order");
    const List mine{"Settings", "Weapons", "Player", "Search", "Workshop", "Addons"};
    check(merge(mine, usual) == mine, "every row saved: exactly that order");
    check(merge({"Settings", "Player", "Weapons", "Search", "Workshop"}, usual) == List({"Settings", "Player", "Weapons", "Search", "Workshop", "Addons"}),
          "Addons turns up: after Workshop, wherever that is");
    check(merge({"Player", "Weapons"}, {"New", "Player", "Newer", "Weapons"}) == List({"New", "Player", "Newer", "Weapons"}), "new rows go where they usually are");
    check(merge({"Weapons", "", "Player", "Weapons"}, {"Player", "Weapons"}) == List({"Weapons", "Player"}), "blanks and doubles are dropped");
    check(merge({"Addons", "Player"}, {"Player", "Settings"}) == List({"Addons", "Player", "Settings"}), "a row that isn't there now keeps its place");

    List o{"A", "B", "C", "D"};
    check(moveTo(o, "C", "B") && o == List({"A", "C", "B", "D"}), "up one");
    check(moveTo(o, "A", "C") && o == List({"C", "A", "B", "D"}), "down one");
    check(moveTo(o, "D", "C") && o == List({"D", "C", "A", "B"}), "to the top");
    check(moveTo(o, "D", "B") && o == List({"C", "A", "B", "D"}), "to the bottom");
    check(!moveTo(o, "D", "D") && !moveTo(o, "D", "Z") && !moveTo(o, "Z", "D"), "nowhere to go: nothing moves");

    printf("%s\n", failed ? "FAILED" : "all passed");
    return failed ? 1 : 0;
}
