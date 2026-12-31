// Are the game's files whole? See dt_game_files.h.
//
// This program runs one default.xex only (kGameSha1), and the package that one comes
// from has one set of data files: the table below. They are packed, so a file somebody changed on
// purpose has another size than the original. That is what tells damage from a change:
//   missing                                   damaged
//   the right size, another content           damaged
//   shorter, but it begins as the original    cut short: damaged
//   any other size                            not known: one line in the log, and the game starts
// It can be wrong about a changed file that came out at the original's size, or shorter with the same beginning.
// So the message names the way through, DT_ANY_GAME_FILES=1.
// Nothing is refused for a file that the game may never ask for (kMaybe).
// The songs are not looked at: players replace those.
// Before a start default.xex itself has to be that one too (WhyNot). Look does not ask for it: the set-up window and
// --prepare compare it themselves, with words of their own.
#include "dt_game_files.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/process_exit.h>
#include <rex/system.h>

#include "launcher/game_source.h"

namespace rex {
void ShowOrLogMessageBox(SimpleMessageBoxType type, std::string_view message);   // main.cpp
}

namespace dt_game_files {
namespace {

namespace fs = std::filesystem;

struct Known {
    const char* name;
    uint32_t size;
    uint64_t head;   // checksum of the first 64 bytes
    uint64_t all;
};

// Made by scripts/gen_game_file_table.py.
constexpr Known kFiles[] = {
    {"media/x360/REPLAY.farc", 4195, 0x41ADC7E70F46FD9Cull, 0xE97CD0BE8FCEBD75ull},
    {"media/x360/SYSTEM.farc", 4997, 0x70563F51320480E1ull, 0x0B350DB061F996ADull},
    {"media/x360/rom/fontmap.farc", 12836, 0x46243832590FFB62ull, 0xC947858A5CA886A7ull},
    {"media/x360/rom/string_array.farc", 17714, 0xC865FB540695C7F9ull, 0xF66BB63DB907DE3Full},
    {"media/x360/rom/auth2d/cmn_adv.farc", 10030, 0x0EF2DA3983E5984Eull, 0xC60B1BF3D4489169ull},
    {"media/x360/rom/auth2d/cmn_cmn.farc", 1828, 0xD44449ABD5E7D785ull, 0xA2A6B4A80ED1B6ADull},
    {"media/x360/rom/auth2d/cmn_game.farc", 9504, 0xF96F914EBDF40D0Dull, 0xD56D0AEC6D7D93F3ull},
    {"media/x360/rom/auth2d/cmn_rslt.farc", 15184, 0xF651FA8A8529EAD3ull, 0x301FFF422D7005CAull},
    {"media/x360/rom/auth2d/cmn_sel.farc", 5886, 0x260DB25A408FD6AEull, 0x0579B6A88798142Cull},
    {"media/x360/rom/auth2d/jpn_sel.farc", 10732, 0xD156CDE08C813FF0ull, 0x71556E1AFB5252C4ull},
    {"media/x360/rom/auth2d/n_adv.farc", 1720, 0xDF856D77CEDAAB9Bull, 0x9AE50E65D5217CC2ull},
    {"media/x360/rom/auth2d/n_buy.farc", 3084, 0x9F20378D2DDD7CCDull, 0xC114959BAFAA424Aull},
    {"media/x360/rom/auth2d/n_cmn.farc", 56990, 0x502CB67E468FD480ull, 0xB6C3F99FF905FA45ull},
    {"media/x360/rom/auth2d/n_info.farc", 1556, 0xB98E8611E86B4A7Bull, 0xEFAAEAA6A4525063ull},
    {"media/x360/rom/auth2d/st_adv.farc", 438, 0xA2AE40523D9F598Cull, 0xE75360DE62AC231Dull},
    {"media/x360/rom/auth2d/st_bgn.farc", 436, 0xA0EF52DDB9C210EBull, 0x6FF4C805935B34AEull},
    {"media/x360/rom/auth2d/st_exp.farc", 714, 0xC594A4A4448B634Aull, 0x20974FACEAA8E1BDull},
    {"media/x360/rom/auth2d/usa_adv.farc", 3964, 0x62501F1B1A27318Full, 0xD4EBB87CD4292872ull},
    {"media/x360/rom/auth2d/usa_game.farc", 18244, 0x2860C26C9A6B6E60ull, 0xA65F0BBF2723FE8Aull},
    {"media/x360/rom/auth2d/usa_rslt.farc", 528, 0x8643CB001AEFF8F7ull, 0xD21DBFCC3727253Cull},
    {"media/x360/rom/auth2d/usa_sel.farc", 10742, 0x06FCB8548C6A22E2ull, 0x2503648EDA62DC96ull},
    {"media/x360/rom/daytona_rom/rom_code1.bin", 87784, 0x834D01912091DADAull, 0xBB333FEE22B7D9DBull},
    {"media/x360/rom/daytona_rom/rom_code2.bin", 98978, 0x140BABB473A6AA91ull, 0x979ED981455B5A5Eull},
    {"media/x360/rom/daytona_rom/rom_copro.bin", 349420, 0xE173C10C8638ED08ull, 0xC080D34BBCE1D169ull},
    {"media/x360/rom/daytona_rom/rom_data.bin", 2654542, 0xF193D3A4F9543E86ull, 0x08551B2FDE4A7644ull},
    {"media/x360/rom/daytona_rom/rom_ep1.bin", 451106, 0xA9B1960F67223114ull, 0xE91288CF5222E85Eull},
    {"media/x360/rom/daytona_rom/rom_pol.bin", 2944572, 0x83D0AD0650BE3FCDull, 0xA056FC34B464CA25ull},
    {"media/x360/rom/daytona_rom/rom_tex.bin", 494692, 0xFD091EE6C8BCDC81ull, 0x97B7020C9D226ADFull},
    {"media/x360/rom/demo/demoA1.bin", 37488, 0xCAE032035FD7AD0Dull, 0xE474D8DB37AA3DB7ull},
    {"media/x360/rom/demo/demoA10.bin", 476052, 0xD5DCB9F73F5C7309ull, 0x3FC8CCF2A1D3C26Full},
    {"media/x360/rom/demo/demoA2.bin", 341500, 0xAFACBC1A25ECE23Cull, 0x90462FE469FF0A9Eull},
    {"media/x360/rom/demo/demoA3.bin", 906, 0x75151D38E0FB97FCull, 0xC77995D7781D9F90ull},
    {"media/x360/rom/demo/demoA4.bin", 12246, 0x76E327007D5AC9D4ull, 0xC29EA81F9C3CDDA4ull},
    {"media/x360/rom/demo/demoA5.bin", 12218, 0x5E1C1DBCD80BFCFCull, 0xFE4007B107EA73A8ull},
    {"media/x360/rom/demo/demoA6.bin", 13864, 0x492BC94151758B7Full, 0xCF371EBA1F05B71Eull},
    {"media/x360/rom/demo/demoA7.bin", 11128, 0x0FEDE2C23FE56B57ull, 0xECA2B36E8A7041A3ull},
    {"media/x360/rom/demo/demoA8.bin", 18574, 0xA0E6D2F8C0DAB7A0ull, 0x32EA2444E546D46Full},
    {"media/x360/rom/demo/demoA9.bin", 13108, 0x6FB1A6B4C7A608DDull, 0xAA9AE8E630893CE7ull},
    {"media/x360/rom/demo/demoB1.bin", 29510, 0xEF03ED795D668F9Cull, 0x274E94C9B4FA0ECEull},
    {"media/x360/rom/demo/demoB10.bin", 362858, 0xBB50C16C921F889Cull, 0x7AF99D969169A84Bull},
    {"media/x360/rom/demo/demoB2.bin", 28464, 0xE19CC23915261245ull, 0xE55E1435BD2FBC13ull},
    {"media/x360/rom/demo/demoB3.bin", 18470, 0x4AC37F4C719AC105ull, 0x4B3DD73C59A16D1Dull},
    {"media/x360/rom/demo/demoB4.bin", 28388, 0xCAEDB2A8F1CF5092ull, 0x21827E4318EB84D5ull},
    {"media/x360/rom/demo/demoB5.bin", 10304, 0x2D1EB21918B86248ull, 0x6CE1564D10CCA642ull},
    {"media/x360/rom/demo/demoB6.bin", 9732, 0x5C40AD6B40C05E14ull, 0xEC86478D88FDF237ull},
    {"media/x360/rom/demo/demoB7.bin", 9502, 0xFF364ABA37F9ED9Aull, 0x2438CAF19DA86615ull},
    {"media/x360/rom/demo/demoB8.bin", 16574, 0x4865810AEA6E89A9ull, 0xC35BB6CF20152159ull},
    {"media/x360/rom/demo/demoB9.bin", 9456, 0xD2C79D00D8094585ull, 0x92EC770FAD342F07ull},
    {"media/x360/rom/demo/demoE1.bin", 323530, 0xA93E39ACD423E2D9ull, 0xB7B8D5739E14F224ull},
    {"media/x360/rom/demo/demoE10.bin", 517502, 0x629120747F39454Full, 0x49EBC5F6662A3A70ull},
    {"media/x360/rom/demo/demoE2.bin", 29746, 0x23E8B96D3647FEA7ull, 0xC498E08F0F569056ull},
    {"media/x360/rom/demo/demoE3.bin", 16478, 0xCF8E28B804FB911Eull, 0xADF59622A741C21Aull},
    {"media/x360/rom/demo/demoE4.bin", 10646, 0x1D1B07C3436B9AF4ull, 0x732A98A9101337E3ull},
    {"media/x360/rom/demo/demoE5.bin", 21606, 0x1A3F5F0622384CB0ull, 0x0BB6190D2E1D0CD0ull},
    {"media/x360/rom/demo/demoE6.bin", 18442, 0xA4E3CD744D66452Cull, 0x1EA929A35292AFD5ull},
    {"media/x360/rom/demo/demoE7.bin", 20060, 0xE9CC574AD3D28177ull, 0x5090DAC6AA617B53ull},
    {"media/x360/rom/demo/demoE8.bin", 8306, 0xBA5730E631CFB545ull, 0x768E8B134564D2D1ull},
    {"media/x360/rom/demo/demoE9.bin", 19986, 0x4006A4ECB39DF866ull, 0xB670C5FC3C8D29A1ull},
    {"media/x360/rom/fv_rom/rom_ep2.bin", 248632, 0xA01791EB22654918ull, 0x3234EE4B94574C20ull},
    {"media/x360/rom/sound/csb/SE.csb", 8384906, 0x34884E0434DB73EBull, 0xF3EBAA18DC39BFC0ull},
    {"media/x360/rom/sprite/cmn_adv.farc", 71674, 0x805480C5F331FA47ull, 0xD12A73192394E426ull},
    {"media/x360/rom/sprite/cmn_cmn.farc", 1173266, 0xADF920A0A1588271ull, 0x8CD71FEF9862C5AEull},
    {"media/x360/rom/sprite/cmn_game.farc", 92292, 0x92E0355AA088E549ull, 0x58FE401A2EC83062ull},
    {"media/x360/rom/sprite/cmn_rslt.farc", 126928, 0x8493B61A29465354ull, 0xB038C6EB138EC02Bull},
    {"media/x360/rom/sprite/cmn_sel.farc", 209424, 0x547F69AAA1212C1Dull, 0xB9BCCEB58577D18Full},
    {"media/x360/rom/sprite/fnt_24_chn.farc", 1251388, 0xBB8F51F98FE40DB8ull, 0x7C74AA87B2C7876Cull},
    {"media/x360/rom/sprite/fnt_ascii.farc", 87958, 0x231E3F7032F9F331ull, 0x092152AD2785FA13ull},
    {"media/x360/rom/sprite/jpn_sel.farc", 201550, 0x3085C2308D683F8Full, 0xEA6CBBA0853DE16Aull},
    {"media/x360/rom/sprite/n_adv.farc", 182478, 0x62DA4B1199E419A0ull, 0x67F661B9A09D9B4Full},
    {"media/x360/rom/sprite/n_buy.farc", 815416, 0x829FFD4742F0DEEDull, 0xE5C2418B1D579761ull},
    {"media/x360/rom/sprite/n_cmn.farc", 740960, 0x3AC1AA249D49E1A8ull, 0xBA2E6626A096C369ull},
    {"media/x360/rom/sprite/n_info.farc", 375882, 0xF00A4A4E8BD24A8Bull, 0xCE0201A0B4FF4D3Dull},
    {"media/x360/rom/sprite/st_adv.farc", 932310, 0x0517C551B485B881ull, 0xFCA52DCBEFFCD4B9ull},
    {"media/x360/rom/sprite/st_bgn.farc", 591754, 0xA33BA08C2E37A12Eull, 0x0EB31A64891FABE6ull},
    {"media/x360/rom/sprite/st_exp.farc", 1307626, 0xEB425BE1BC4AA8F5ull, 0x8CC3FDC3638306ADull},
    {"media/x360/rom/sprite/usa_adv.farc", 152040, 0xE00FC63AF88B95CCull, 0xB13F4AFEAEB2A354ull},
    {"media/x360/rom/sprite/usa_game.farc", 896184, 0xE978B8032CDD63E9ull, 0x365504ECB22F526Dull},
    {"media/x360/rom/sprite/usa_rslt.farc", 13022, 0x8C964DD6DDECC063ull, 0xE64DF32BD6D219D4ull},
    {"media/x360/rom/sprite/usa_sel.farc", 210842, 0x811A25BEACABCBDAull, 0xE3097EAAF04A4593ull},
};

// Not opened in the runs that were looked at, and nothing says when they are: the Japanese texts, the shop, ...
constexpr const char* kMaybe[] = {
    "media/x360/REPLAY.farc",
    "media/x360/rom/auth2d/jpn_sel.farc",
    "media/x360/rom/auth2d/n_buy.farc",
    "media/x360/rom/auth2d/n_info.farc",
    "media/x360/rom/daytona_rom/rom_code2.bin",
    "media/x360/rom/sprite/jpn_sel.farc",
    "media/x360/rom/sprite/n_buy.farc",
    "media/x360/rom/sprite/n_info.farc",
};

constexpr size_t kHead = 64;

// The one of scripts/gen_game_file_table.py: fast, not for security.
uint64_t Checksum(const char* data, size_t size) {
    uint64_t h = size;
    for (size_t i = 0; i < size; i += 8) {
        uint64_t word = 0;
        std::memcpy(&word, data + i, size - i < 8 ? size - i : 8);
        h = (h ^ word) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
    }
    return h;
}

std::string Lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return text;
}

// The files under media/x360 by their names in lower case (the game does not mind the case).
// False when the folder cannot be read to its end: then nothing is known, and `unread` is the subfolder it stopped at.
bool List(const fs::path& root, std::map<std::string, fs::path>& files, fs::path& unread) {
    std::error_code ec;
    fs::path at = root / "media" / "x360";   // the entry looked at last: a folder that cannot be opened is found out behind it
    fs::recursive_directory_iterator it(at, fs::directory_options::follow_directory_symlink, ec);
    if (ec == std::errc::no_such_file_or_directory) return true;
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        at = it->path();
        std::string name = Lower(rex::path_to_utf8(at.lexically_relative(root)));
        std::replace(name.begin(), name.end(), '\\', '/');
        files.emplace(std::move(name), at);
    }
    if (!ec) return true;
    REXLOG_WARN("game files: not looked at, the folder cannot be listed ({})", ec.message());
    std::error_code e2;
    if (fs::is_regular_file(at, e2)) at = at.parent_path();
    unread = at.lexically_relative(root);
    return false;
}

// What is wrong with it for sure, or nullptr. One that cannot be read is not wrong for sure: it goes into `unread`.
const char* WhatIsWrong(const Known& known, const std::map<std::string, fs::path>& files, std::vector<char>& data,
                        fs::path& unread) {
    const auto found = files.find(Lower(known.name));
    if (found == files.end()) return "is missing";
    std::ifstream in(found->second, std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
    if (size == known.size) {
        data.resize(size_t(size));
        in.seekg(0);
        if (in.read(data.data(), size)) {
            return Checksum(data.data(), data.size()) == known.all ? nullptr : "is damaged";
        }
    } else if (size == 0) {
        return "is empty";
    } else if (size > 0 && size < known.size) {
        data.resize(size < std::streamoff(kHead) ? size_t(size) : kHead);
        in.seekg(0);
        if (in.read(data.data(), std::streamsize(data.size())) &&
            (data.size() < kHead || Checksum(data.data(), kHead) == known.head)) {
            return "is cut short";
        }
    }
    REXLOG_WARN("game files: {} is not the original ({} bytes, not {}) or cannot be read; if the game stops or crashes, "
                "unpack the game again", known.name, size, known.size);
    if (!in && unread.empty()) unread = known.name;
    return nullptr;
}

// The game's program file itself, before a start. One that is not there or cannot be read is no damage: the start goes on
// and says what it makes of it.
std::optional<Damage> LookAtProgram(const fs::path& root) {
    std::error_code ec;
    if (!fs::is_regular_file(root / "default.xex", ec)) return std::nullopt;
    const std::string sha1 = daytona::launcher::Sha1OfFile(root / "default.xex");
    if (sha1 == kGameSha1) return std::nullopt;
    if (sha1.empty()) {
        REXLOG_WARN("game files: default.xex not looked at, it cannot be read");
        return std::nullopt;
    }
    REXLOG_ERROR("game files: default.xex is damaged or is not the game this program runs (its SHA-1 is {}, not {})", sha1,
                 kGameSha1);
    if (AnyAllowed()) {
        REXLOG_WARN("game files: let through all the same, by DT_ANY_GAME_FILES=1 (default.xex)");
        return std::nullopt;
    }
    return Damage{"default.xex", "is damaged or is not the game this program runs", 1};
}

}  // namespace

bool AnyAllowed() {
    const char* const any = std::getenv("DT_ANY_GAME_FILES");
    return any != nullptr && *any == '1';
}

std::optional<Damage> Look(const fs::path& root, fs::path* unread) {
    fs::path nobody_asked;
    if (unread == nullptr) unread = &nobody_asked;
    std::error_code ec;
    if (!fs::is_regular_file(root / "default.xex", ec)) return std::nullopt;
    const auto begun = std::chrono::steady_clock::now();
    Damage damage;
    // (A name that is not valid UTF-16, which Windows allows, makes path_to_utf8 throw.)
    try {
        std::map<std::string, fs::path> files;
        if (!List(root, files, *unread)) return std::nullopt;
        std::vector<char> data;
        for (const Known& known : kFiles) {
            const char* const wrong = WhatIsWrong(known, files, data, *unread);
            if (wrong == nullptr) continue;
            if (std::any_of(std::begin(kMaybe), std::end(kMaybe),
                            [&](const char* name) { return std::strcmp(name, known.name) == 0; })) {
                REXLOG_WARN("game files: {} {}; the game may not need it", known.name, wrong);
                continue;
            }
            REXLOG_ERROR("game files: {} {}", known.name, wrong);
            if (damage.count++ == 0) {
                damage.file = known.name;
                damage.wrong = wrong;
            }
        }
    } catch (const std::exception& error) {
        REXLOG_WARN("game files: not looked at to the end ({})", error.what());
        return std::nullopt;
    }
    const auto took = std::chrono::steady_clock::now() - begun;
    REXLOG_WARN("game files: looked at in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(took).count());
    if (damage.count == 0) return std::nullopt;
    if (AnyAllowed()) {
        REXLOG_WARN("game files: let through all the same, by DT_ANY_GAME_FILES=1 ({} not as the original)", damage.count);
        return std::nullopt;
    }
    return damage;
}

std::optional<Refusal> WhyNot(const fs::path& root) {
    // The program file first: the data files are known for that one only.
    std::optional<Damage> damage = LookAtProgram(root);
    const bool program = damage.has_value();
    const char* const which = program ? "the game's program file " : "a file of the game ";
    if (!damage) damage = Look(root);
    if (!damage) return std::nullopt;
    std::string what = std::string("Daytona USA did not start: ") + which + damage->wrong + ".\n\n" + damage->file + "\nin " +
                       rex::path_to_utf8(root) + "\n";
    if (damage->count > 1) what += "(and " + std::to_string(damage->count - 1) + " more: the log names them)\n";
    const std::string all_the_same = "\n\nIf you changed this file yourself, or want to start all the same: start the "
                                     "game with DT_ANY_GAME_FILES=1 in the environment, at every start.";
    // Another default.xex may also come out of the player's own package: then unpacking it again is no help.
    std::string box_other, page_other;
    if (program) {
        const std::string other = "then says that your game files are another version, this program is not made for them";
        box_other = "\n\nIf the set-up window " + other + ". To start all the same, give default.xex its name back first.";
        page_other = "\n\nIf this window " + other + ".";
    }
    Refusal refusal;
    refusal.box = what + "\nUnpack the game again: rename the file default.xex in that folder and start the game. Its set-up "
                  "window then opens and takes your game package. The files that were there are kept (in a folder named "
                  "game.before, if they were replaced). Your settings and saves stay." + box_other + all_the_same;
    refusal.page = what + "\nAdd your game files again with the button below, and install them: your game package, or the "
                   "folder it was unpacked to. The files that are there now are kept (in a folder named game.before, if they "
                   "are replaced). Your settings and saves stay." + page_other + all_the_same;
    REXLOG_WARN("game files: the game does not start. Unpack it again, or start it with DT_ANY_GAME_FILES=1 in the "
                "environment, if you changed the file yourself");
    return refusal;
}

void EndWith(const Refusal& why) {
    rex::ShowOrLogMessageBox(rex::SimpleMessageBoxType::Error, why.box);
    rex::FlushAndEndProcess(kDamaged);
}

void EndIfDamaged(const fs::path& root) {
    if (const std::optional<Refusal> why = WhyNot(root)) EndWith(*why);
}

static std::atomic<bool> g_disc_error{false};
void NoteDiscError() { g_disc_error.store(true); }
bool DiscErrorSeen() { return g_disc_error.load(); }

}  // namespace dt_game_files
