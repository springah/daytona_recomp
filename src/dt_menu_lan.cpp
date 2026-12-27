// Daytona USA -- the settings menu's page "Local network play" (dt_menu_lan.h).
//
// Off, there is only the switch. On, the name and the address in use; addresses and ports, which nobody
// needs as long as the two find each other, are one step further.

#include "dt_menu_lan.h"

#include "dt_lan.h"

#include <rex/cvar.h>
#include <rex/system/lan.h>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <utility>

namespace dt_menu {

namespace {

namespace lan = rex::system::lan;
using pmenu::Row;
using pmenu::Setting;
using pmenu::rexglue::Base;
using pmenu::rexglue::HostSetting;
using pmenu::rexglue::OfCvar;
using pmenu::rexglue::Pick;
using pmenu::rexglue::Slide;
using pmenu::rexglue::Toggle;

constexpr const char* kPeer = "lan_peer";
constexpr std::array<const char*, 4> kPart{"lan_peer_1", "lan_peer_2", "lan_peer_3", "lan_peer_4"};
constexpr std::array<const char*, 4> kPartLabel{"First number", "Second number", "Third number", "Fourth number"};

// The setting itself and then lan::Refresh, which waits while the game has its network open.
HostSetting OfNetwork(Setting s, const char* cvar) {
    s.apply = [cvar](const std::string& value) {
        rex::cvar::SetFlagByName(cvar, value);
        lan::Refresh();
    };
    return OfCvar(std::move(s), cvar);
}

std::unique_ptr<pmenu::Page> AddressPage(pmenu::Menu& menu) {
    return std::make_unique<pmenu::RowsPage>("The other player's address", [&menu] {
        std::vector<Row> rows;
        for (const char* id : kPart) rows.push_back(Row::setting(id));
        const auto text = [&menu] {
            std::string all;
            for (const char* id : kPart) all += (all.empty() ? "" : ".") + menu.model().get(id);
            return all;
        };
        Row use = Row::action("Address " + text(), "Use it", [&menu, text] {
            const std::string address = text();
            if (!lan::IsPrivate(lan::ParseAddress(address))) {
                menu.notice("Not a home address",
                            address + " cannot be used. Those at home start with 192.168, with 10, or with 172.16 to 172.31.");
                return;
            }
            const std::vector<uint32_t> own = lan::OwnAddresses();
            if (std::find(own.begin(), own.end(), lan::ParseAddress(address)) != own.end()) {
                menu.notice("That is this PC", address + " is this PC's own address. The other PC shows its own on its page.");
                return;
            }
            menu.model().set(kPeer, address);
            menu.pop();
        });
        use.help = "The other PC shows its address on its own page Local network play.";
        rows.push_back(std::move(use));
        return rows;
    });
}

std::unique_ptr<pmenu::Page> AdvancedPage(pmenu::Menu& menu) {
    return std::make_unique<pmenu::RowsPage>("Addresses and ports", [&menu] {
        pmenu::Model& model = menu.model();
        std::vector<Row> rows;
        rows.push_back(Row::setting("lan_address"));
        const std::string peer = model.get(kPeer);
        Row other = Row::open_page("Other player's address", [&menu] {
            // It starts from the address typed before, or from this PC's own network.
            uint32_t from = lan::ParseAddress(menu.model().get(kPeer));
            if (const auto play = lan::Current(); from == 0 && play && lan::IsPrivate(play->address)) from = play->address;
            if (from == 0) from = 0xC0A80101;   // 192.168.1.1
            for (int i = 0; i < 4; ++i) menu.model().set(kPart[i], std::to_string(from >> (24 - 8 * i) & 255));
            return AddressPage(menu);
        });
        other.help = peer.empty() ? "Not needed as long as the two find each other. Else type it here, and this PC's address there."
                                  : "Now " + peer + ". Only this PC is asked for a race, and only its packets are taken.";
        rows.push_back(std::move(other));
        if (!peer.empty()) {
            rows.push_back(Row::action("Forget the address", "Find it by itself", [&model] { model.set(kPeer, ""); }));
        }
        rows.push_back(Row::setting("lan_port_offset"));
        return rows;
    });
}

}  // namespace

std::vector<HostSetting> LanSettings() {
    std::vector<HostSetting> all;
    all.push_back(OfNetwork(Toggle(Base("lan", "Play on the home network",
                                        "Races with a PC or Steam Deck on your own network, from the game's Multiplayer menu. "
#ifdef _WIN32
                                        "If the Windows firewall asks, allow it; public networks only if your home is set as Public."
#else
                                        "Never over the internet."
#endif
                                        ,
                                        "Network", "lan"),
                                   "false"),
                            "net_lan"));
    {
        std::vector<pmenu::Choice> names{{"", "Player and a number"}};
        for (int i = 1; i <= 8; ++i) names.push_back({"Player " + std::to_string(i), ""});
        Setting s = Pick(Base("lan_name", "Your name",
                              "What the other players see. For a name of your own, write it into daytona.ini: lan_name, under "
                              "[Network].",
                              "Network", "lan_name"),
                         std::move(names), "");
        s.keep_unlisted = true;
        all.push_back(OfNetwork(std::move(s), "net_lan_name"));
    }
    {
        std::vector<pmenu::Choice> own{{"auto", "By itself"}};
        for (uint32_t address : lan::OwnAddresses()) own.push_back({lan::AddressText(address), ""});
        Setting s = Pick(Base("lan_address", "This PC's address",
                              "Pick one when this PC is on two networks, by cable and by Wi-Fi, and the wrong one is used.",
                              "Network", "lan_address"),
                         std::move(own), "auto");
        s.keep_unlisted = true;
        all.push_back(OfNetwork(std::move(s), "net_lan_address"));
    }
    {
        Setting s = Pick(Base(kPeer, "Other player", "", "Network", "lan_peer"), {{"", "Found by itself"}}, "");
        s.keep_unlisted = true;
        all.push_back(OfNetwork(std::move(s), "net_lan_peers"));
    }
    {
        Setting s = Pick(Base("lan_port_offset", "Ports",
                              "The UDP ports used. Change them only when another program has them, and on every PC alike.",
                              "Network", "lan_port_offset"),
                         {{"20000", "21000 to 21002"}, {"30000", "31000 to 31002"}, {"40000", "41000 to 41002"}}, "30000");
        s.keep_unlisted = true;
        s.unlisted_label = [](const std::string& v) { return "1000 to 1002, and " + v; };
        all.push_back(OfNetwork(std::move(s), "net_lan_port_offset"));
    }
    // The four numbers while an address is typed. Not kept in the file.
    for (size_t i = 0; i < kPart.size(); ++i) {
        all.push_back({Slide(Base(kPart[i], kPartLabel[i], "", "", ""), 0, 255, 1, "", "0"),
                       [] { return std::string("0"); }, nullptr});
    }
    return all;
}

std::vector<Row> LanRows(pmenu::Menu& menu, const std::string& version) {
    std::vector<Row> rows;
    rows.push_back(Row::setting("lan"));
    if (!menu.model().get_bool("lan")) return rows;
    rows.push_back(Row::setting("lan_name"));
    Row now = Row::text("Now", [] { return dt_lan::Now(); });
    now.takes_cursor = true;
    now.help = "Everybody needs version " + version + ". Such a race has no pause: to leave it, quit the game here.";
    rows.push_back(std::move(now));
    rows.push_back(Row::open_page("Addresses and ports", [&menu] { return AdvancedPage(menu); }));
    return rows;
}

void FollowLan(pmenu::Menu& menu) {
    const std::string text = dt_lan::TakeRefusal();
    if (text.empty()) return;
    // (The other one asks for a race once a second.)
    using clock = std::chrono::steady_clock;
    static clock::time_point last{};
    const clock::time_point now = clock::now();
    if (last != clock::time_point{} && now - last < std::chrono::seconds(30)) return;
    last = now;
    menu.notice("Not the same version", text, pmenu::Icon(), 12.0f);
}

}  // namespace dt_menu
