// Kerosene unloaded with its Anywhere menus in use (0.15.5): the passers-by's hooks are taken out once, by whoever is last
// (src/npcclothes/leaving.h), and what else they changed in the game goes back in the unload handler (src/here_shop.cpp).
// MSVC: cl /nologo /std:c++17 /EHsc /W4 /WX tests\unload_test.cpp /Fe:build\unload_test.exe
// g++:  g++ -std=c++17 -Wall -Wextra -Werror -pthread tests/unload_test.cpp -o build/unload_test
#include "../src/npcclothes/leaving.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

static int g_fail = 0, g_pass = 0;
#define CHECK(c, what) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL: %s\n", what); } } while (0)

static std::string bodyOf(const char* file, const std::string& head) {  // of a function that starts in column 0
    std::string text;
    for (const char* up : {"", "../", "../../"}) {
        std::ifstream f(std::string(up) + file, std::ios::binary);
        if (f) { text.assign(std::istreambuf_iterator<char>(f), {}); break; }
    }
    const size_t at = text.find(head), end = text.find("\n}", at);
    return at == std::string::npos ? "" : text.substr(at, end - at);
}

int main() {
    {
        Leaving l;
        CHECK(!l.over() && !l.stop, "the thread is done and nobody unloads: the hooks stay in");
        CHECK(l.asked() && l.stop, "then Kerosene is unloaded: the handler takes them out");
        CHECK(!l.asked(), "once");
    }
    {
        Leaving l;
        CHECK(!l.asked() && l.stop, "unloaded while the thread still puts them in: not under its hands");
        CHECK(l.over(), "the thread takes them out on its way out");
    }
    int wrong = 0;
    for (int i = 0; i < 4000; ++i) {  // both at the same moment
        Leaving l;
        std::atomic<int> out{0};
        std::thread t([&] { if (l.over()) ++out; });
        if (l.asked()) ++out;
        t.join();
        wrong += out != 1;
    }
    CHECK(wrong == 0, "both at the same moment: one of them, never none and never both");

    const std::string here = bodyOf("src/here_shop.cpp", "void hereUnload() {");
    CHECK(here.find("barberSync::remove();") != std::string::npos, "the unload handler takes the shops' exit hook out");
    CHECK(here.find("herePrices::restore();") != std::string::npos, "and gives the prices back");
    CHECK(here.find("nhook::shutdown();") != std::string::npos, "and the game's native handlers");
    CHECK(bodyOf("src/npcclothes.cpp", "void stop() {").find("takeOut()") != std::string::npos, "and the passers-by's hooks go, with the turn");
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
