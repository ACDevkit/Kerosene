// Discord desktop RPC over a local pipe. Only the menu's owner ticks this, on the UI fiber.
// https://docs.discord.com/developers/topics/rpc
#include "workshop.h"  // the existing JSON reader and writer

#include <cstring>
#include <ctime>

namespace discordPresence {
namespace {
bool g_enabled = true;

#ifdef _WIN32
// Public application ID used by Kerosene Multi for the fork preview. Confirm with the maintainer before release.
constexpr char kClientId[] = "1584092694882418691";
constexpr char kTitle[] = "Grand Theft Auto VI";
constexpr char kKerosene[] = "https://kerosene.gg/Kerosene-K-512.png";
constexpr char kGameIcon[] = "https://logos-world.net/wp-content/uploads/2024/10/Gta-6-Logo.png";

// Fixed public artwork only. Discord fetches the images and places the small badge at the lower right.
// Keep each launcher's branding tied to a known version. Never turn an executable path into a URL.
const char* launcherIcon(std::string_view layer) {
    if (layer == "LarpCity" || layer == "larp (CNF)" || layer == "Larp")
        return "https://git.larpcity.xyz/api/v1/repos/larpcity/larp/raw/apps/launcher/assets/"
               "badge-256.png?ref=ebb48959a3fd4e74c106b553cb2f05758caab261";
    if (layer == "Vodka")
        return "https://git.gtahub.st/api/v1/repos/github/git.vodka.build--skuza--vodka/raw/"
               "launcher/src-tauri/icons/icon.png?ref=330ec3044bb28214297d22537148ecd81efd78fd";
    if (layer == "SHADDER (larp)")
        return "https://raw.githubusercontent.com/shadder6/SHADDER/e138276cfdd5c07e180d91d4556ef5abef6020ec/"
               "shadder-launcher/assets/shadder_logo_transparent.png";
    return kGameIcon;
}

std::string displayName(std::string_view layer) {
    if (layer == "larp (CNF)") return "Larp (CNF)";
    if (layer == "Vodka") return "VODKA";
    if (layer == "darner") return "Darner";
    return std::string(layer);
}

std::string details(std::string_view layer) {
    if (layer.empty()) return "Playing with Kerosene";
    return "Playing " + displayName(layer) + " with Kerosene";
}

std::string activity(std::string_view layer, std::time_t start) {
    using V = json::Value;
    V args = V::object();
    args.set("pid", V::number(GetCurrentProcessId()));
    if (start) {
        V& card = args.set("activity", V::object());
        card.set("type", V::number(0));  // Playing
        card.set("name", V::string(kTitle));
        card.set("details", V::string(details(layer)));
        card.set("timestamps", V::object()).set("start", V::number(double(start)));
        V& art = card.set("assets", V::object());
        art.set("large_image", V::string(launcherIcon(layer)));
        art.set("large_text", V::string(layer.empty() ? kTitle : displayName(layer)));
        art.set("small_image", V::string(kKerosene));
        art.set("small_text", V::string("Kerosene"));
        V button = V::object();
        button.set("label", V::string("Get Kerosene"));
        button.set("url", V::string("https://kerosene.gg"));
        card.set("buttons", V::array()).arr.push_back(std::move(button));
    } else {
        args.set("activity", V{});  // clear
    }
    V request = V::object();
    request.set("cmd", V::string("SET_ACTIVITY"));
    request.set("args", std::move(args));
    request.set("nonce", V::string(start ? "show" : "clear"));
    return json::write(request, false);
}

// Some versions of Multi publish even in solo mode. Yield while its switch is on.
// Check only its public switch, never parse lobby fields or change another addon's settings.
bool multiOwnsSwitch(FILE* f) {
    char line[192] = {};
    for (int i = 0; i < 4 && fgets(line, sizeof line, f); ++i) {
        if (line[0] == '#') continue;
        return std::string_view(line, strcspn(line, "\r\n")) != "discord_rpc=0";
    }
    return true;
}

bool multiSharing() {
    if (!GetModuleHandleW(L"Multi.asi")) return false;
    static const std::wstring path = util::moduleDir() + L"Multi\\status.ini";
    FILE* f = _wfopen(path.c_str(), L"rt");
    if (!f) return true;  // e.g. Multi just started
    const bool sharing = multiOwnsSwitch(f);
    fclose(f);
    return sharing;
}

enum : uint32_t { Handshake = 0, Frame = 1, Ping = 3, Pong = 4 };
struct Header { uint32_t op, size; };  // Windows is little-endian
static_assert(sizeof(Header) == 8);

struct Session {
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    enum { Waiting, Sent, Active } phase = Waiting;
    double next = 0, deadline = 0;
    std::time_t start = 0;

    ~Session() { close(); }  // older ViceHook without a pre-unload callback: just close the handle
    void close() {
        if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
        phase = Waiting;
    }

    bool send(uint32_t op, const std::string& body) {
        const Header header{op, uint32_t(body.size())};
        std::string packet(reinterpret_cast<const char*>(&header), sizeof header);
        packet += body;
        DWORD written = 0;
        return WriteFile(pipe, packet.data(), DWORD(packet.size()), &written, nullptr) && written == packet.size();
    }

    void stop(bool clear) {
        if (clear && phase != Waiting) send(Frame, activity("", 0));
        close();
        next = 0;
        start = 0;
    }

    bool connect(const std::wstring& prefix) {
        for (int i = 0; i < 10; ++i) {
            pipe = CreateFileW((prefix + std::to_wstring(i)).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) continue;
            DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
            if (SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr) &&
                send(Handshake, std::string("{\"v\":1,\"client_id\":\"") + kClientId + "\"}")) return true;
            close();
        }
        return false;
    }

    // One complete frame per poll. A split header or payload stays in the pipe until the rest arrives.
    bool poll(double now) {
        Header h{};
        DWORD bytes = 0, available = 0;
        if (!PeekNamedPipe(pipe, &h, sizeof h, &bytes, &available, nullptr)) return false;
        if (!available) return true;
        if (bytes == sizeof h && h.size > 65536) return false;
        if (bytes < sizeof h || available < sizeof h + h.size) {
            if (phase == Active && deadline == 0) deadline = now + 5;
            return true;
        }
        std::string packet(sizeof h + h.size, '\0');
        if (!ReadFile(pipe, packet.data(), DWORD(packet.size()), &bytes, nullptr) || bytes != packet.size()) return false;
        if (phase == Active) deadline = 0;
        packet.erase(0, sizeof h);
        if (h.op == Ping) return send(Pong, packet);
        if (h.op == Pong) return true;
        if (h.op != Frame) return false;
        json::Value reply;
        if (!json::parse(packet, &reply) || reply.s("evt") == "ERROR") return false;
        if (phase == Waiting && reply.s("evt") == "READY") {
            // Multi can start between the last ownership check and Discord's reply.
            if (multiSharing()) return false;
            if (!send(Frame, activity(ui::presenceLayer(), start))) return false;
            phase = Sent;
            deadline = now + 5;
        } else if (phase == Sent && reply.s("cmd") == "SET_ACTIVITY" && reply.s("nonce") == "show") {
            phase = Active;
            deadline = 0;
            // An acknowledgement confirms delivery, not rendering. Don't log Discord's user or asset data.
            const auto* data = reply.get("data");
            const std::string name = data ? data->s("name") : "";
            util::log("Discord RPC: activity accepted (title: %s)",
                      name.empty() ? "not returned" : name == kTitle ? "matched" : "different");
        }
        return true;
    }

    void tick(double now, const wchar_t* prefix) {
        if (now < next) return;
        if (!start) start = std::time(nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            if (!connect(prefix)) {
                next = now + 10;
                return;
            }
            deadline = now + 5;
        }
        if ((deadline && now >= deadline) || !poll(now)) {
            close();
            next = now + 10;
            return;
        }
        next = now + (phase == Active ? 0.5 : 0.1);
    }
};
Session g_session;
double g_checkMulti = 0;
bool g_multi = false;
#endif
}  // namespace

bool& enabled() { return g_enabled; }

void yieldToOwner() {
#ifdef _WIN32
    g_session.stop(false);  // don't clear an activity the new owner may already have set
    g_checkMulti = 0;
    g_multi = false;
#endif
}

void stop() {
#ifdef _WIN32
    g_session.stop(g_session.phase != Session::Waiting && !multiSharing());
    g_checkMulti = 0;
    g_multi = false;
#endif
}

void tick(double now) {
#ifdef _WIN32
    if (!g_enabled) {
        if (g_session.start || g_checkMulti) stop();
        return;
    }
    if (now >= g_checkMulti) {
        g_checkMulti = now + 2;
        const bool wasMulti = g_multi;
        g_multi = multiSharing();
        if (g_multi) {
            if (!wasMulti) util::notify("Discord Rich Presence paused while Multiplayer's Discord option is on");
            g_session.stop(false);
        } else if (wasMulti) {
            // Multi clears its own card on its next one-second tick. Let that finish first.
            g_session.next = now + 2;
        }
    }
    if (!g_multi) g_session.tick(now, LR"(\\?\pipe\discord-ipc-)");
#else
    (void)now;  // Linux menu simulator
#endif
}
}  // namespace discordPresence
