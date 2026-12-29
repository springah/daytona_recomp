// Daytona USA -- drawing more often than the game steps: more than 60 pictures a second at the
// game's own speed. The setting is daytona.ini's [Display] refresh_rate (dt_fps_blend.h); 60, the
// default, leaves everything as it was.
//
// The game advances one fixed step per vblank. Its frame function is
//   sub_8219B320 { sub_8219B1D0 (update: pads, cars, physics); sub_8219ADF8 (draw + present) }
// and the draw half can run more than once per update (measured 2026-12-07: picture and game
// speed unchanged). What it draws in 3D comes from a Sega Model 2 style DISPLAY LIST that the
// arcade code fills during the update and a command interpreter (sub_82197558, reached from the
// draw half through sub_821EAF80 -> sub_82198278) turns into polygons:
//
//   list memory   0x82E28E40, 32768 words (big-endian u32)
//   start address [0x82E48E40 + 8] & 0x7FFFC (a byte offset into the list memory)
//   a word with bit 31 set is a jump to word ((w >> 2) & 0x3FFFF); 32768 and up ends the list
//   otherwise the command is (w >> 23) & 0x1F, followed by its arguments:
//     1 object (4 words: 2 texture addresses, object address, count)   11 matrix (12 floats:
//     3x3 rotation, then translation)   12 translation (3 floats)   15 end   (the rest: see Walk)
//
// Every object is drawn with the matrix in force when its command comes, and that matrix is
// already camera-relative. So an in-between picture is the same list with each matrix moved
// part of the way from the one the same object had a step earlier. Finding "the same object"
// is the work: see BuildPatchesByMovement (the scenery all moves by the camera's movement, which
// then says where each repeated object was a step ago). The sky is not in the list: it is a
// picture placed from two scroll registers, blended the same way (see Scroll).
//
// Paced mode: one picture per vblank at the display's rate, one update per 1/60 s, each picture
// the last finished step moved back by what is still owed. Costs half a step to a step of delay.
// The HUD and anything else 2D still step at 60.
//
// The draw half ends with a third call to every running screen (sub_821FDF40: slot +20 of each,
// after update +12 and draw +16), and that one belongs to the STEP, not to the picture: counts go
// down there, a list that the next update fills again is emptied. So it is held back while more
// than one picture is drawn of a step, and made once, just before the next update.
//
// Developer switches (environment, read once). A player uses the setting, not these:
//   DT_BLEND=0           the mode off whatever the setting says
//   DT_RATE_FLIP=<s>     the mode off and on again every s seconds (tests changing it live)
//   DT_DOUBLE_DRAW=<n>   n extra draws per update (use with DT_PLUME_VBLANKHZ = 60 * (1 + n))
//   DT_BLEND=1           blend the display list for the extra draws (without it they repeat)
//   DT_BLEND=1 with DT_PLUME_VBLANKHZ=<display rate above 60> and no DT_DOUBLE_DRAW: the paced
//                        mode, one blended picture per vblank at any rate (100, 120, 144 ...)
//   DT_BLEND_CHECK=1     (paced mode) measure the in-between pictures against a real step, see
//                        CheckAgainstMiddleStep; logs every 300 steps
//   DT_BLEND_NO_SKY=1    leave the sky's scroll registers alone (the sky then steps at 60)
//   DT_BLEND_SKY_PUSH=<n> test: every picture's sky n pixels sideways
//   DT_BLEND_BY_ORDER=1  the first, simpler pairing (by order of appearance) instead of by movement
//   DT_BLEND_LOG=1       log what the list held and how the pairing went, every 300 steps

#include "dt_fps_blend.h"

#include "daytona_init.h"
#include "dt_freeze.h"
#include "dt_guest_mem.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef near   // two words this file uses as names
#undef far
#else
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>
#endif

#include <algorithm>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

constexpr uint32_t kListMemory = 0x82E28E40u;
constexpr uint32_t kGeoObject = 0x82E48E40u;
constexpr uint32_t kListWords = 32768;

struct MatrixRef {
    uint32_t word = 0;        // index of the first float in the list memory
    uint32_t count = 0;       // 12 (matrix) or 3 (translation)
    uint64_t key = 0;         // 0 = no object followed; else (kind, object address, occurrence)
    uint64_t identity = 0;    // 0 = no object followed; else the object's own and texture addresses
};

// One object command and the matrix it is drawn with. Several objects can follow one matrix (the
// scenery: one matrix, many pieces of track), and which piece comes first changes as the track
// streams by, so a matrix is known by ALL its objects, not by the first.
struct ObjectUse {
    uint32_t matrix_word;
    uint64_t identity;
};

struct Snapshot {
    bool valid = false;
    uint32_t start = 0;
    std::vector<uint32_t> words;
    std::vector<MatrixRef> refs;
    std::vector<ObjectUse> uses;   // every object command with the matrix in force
    std::vector<uint64_t> loads;   // what it loads (commands 4 to 6): command, address and count
    std::string end_reason;
    uint32_t commands = 0;
    uint32_t op_count[32] = {};
};

struct Patch {
    uint32_t word;
    uint32_t count;
    float from[12];
    float to[12];
};

Snapshot g_prev;
Snapshot g_cur;
Snapshot g_two_back;      // DT_BLEND_CHECK only
std::vector<Patch> g_patches;
uint32_t g_steps = 0;

int EnvInt(const char* name, int lo, int hi) {
    const char* v = std::getenv(name);
    const int n = v ? std::atoi(v) : 0;
    return std::clamp(n, lo, hi);
}

float AsFloat(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

uint32_t AsBits(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}

// Copy the list memory and walk it the way the game's interpreter does, noting where the
// matrices are and which object each one is for.
void Capture(Snapshot& s, const uint8_t* base) {
    s.valid = false;
    s.refs.clear();
    s.uses.clear();
    s.loads.clear();
    uint32_t matrix_in_force = 0;
    s.commands = 0;
    s.end_reason.clear();
    std::fill(std::begin(s.op_count), std::end(s.op_count), 0u);
    if (!dt_guest_mem::Readable(kListMemory, kListWords * 4) || !dt_guest_mem::Readable(kGeoObject, 16)) {
        s.end_reason = "list memory not there";
        return;
    }
    s.words.resize(kListWords);
    for (uint32_t i = 0; i < kListWords; ++i) {
        uint32_t v;
        std::memcpy(&v, base + kListMemory + i * 4, 4);
        s.words[i] = std::byteswap(v);
    }
    uint32_t start_word;
    std::memcpy(&start_word, base + kGeoObject + 8, 4);
    const uint32_t address = std::byteswap(start_word) & 0x7FFFCu;
    if (address == 0x7FFFCu || address >= 0x20000u) {
        s.end_reason = "no list this step";
        return;
    }
    s.start = address >> 2;
    s.valid = true;

    std::unordered_map<uint64_t, uint32_t> seen;   // (kind, object address) -> how many so far
    std::vector<size_t> pending;                    // refs waiting for their object command
    uint32_t idx = s.start;
    auto arg = [&](uint32_t n) { return idx + n < kListWords ? s.words[idx + n] : 0u; };
    for (uint32_t guard = 0; guard < 200000; ++guard) {
        if (idx >= kListWords) {
            s.end_reason = "ran off the list memory";
            return;
        }
        const uint32_t w = s.words[idx];
        if (w & 0x80000000u) {
            idx = (w >> 2) & 0x3FFFFu;
            if (idx >= kListWords) {
                s.end_reason = "jump out (normal end)";
                return;
            }
            continue;
        }
        const uint32_t op = (w >> 23) & 0x1Fu;
        ++s.commands;
        ++s.op_count[op];
        uint32_t args = 0;
        switch (op) {
            case 0: args = 0; break;
            case 1:
            case 17: {  // object: texture point address, texture header address, object address, count
                const uint32_t object = arg(3);
                for (size_t p : pending) {
                    MatrixRef& r = s.refs[p];
                    const uint64_t base_key = (static_cast<uint64_t>(r.count) << 56) | (static_cast<uint64_t>(object) << 16);
                    const uint32_t nth = seen[base_key]++;
                    r.key = base_key | (nth & 0xFFFFu) | (1ull << 63);
                    r.identity = ((static_cast<uint64_t>(arg(2)) << 32) ^ object ^
                                  (static_cast<uint64_t>(arg(1)) * 0x9E3779B97F4A7C15ull)) | 1ull;
                }
                pending.clear();
                if (matrix_in_force != 0) {
                    s.uses.push_back({matrix_in_force, ((static_cast<uint64_t>(arg(2)) << 32) ^ object ^
                                                        (static_cast<uint64_t>(arg(1)) * 0x9E3779B97F4A7C15ull)) | 1ull});
                }
                args = 4;
                break;
            }
            case 2:
            case 18: {  // direct data: 9-word records while the word 8 past the record start has a low bit set
                uint32_t at = idx;
                while (at + 8 < kListWords && (s.words[at + 8] & 3u) != 0) at += 9;
                if (at + 8 >= kListWords) {
                    s.end_reason = "direct data ran off the list memory";
                    return;
                }
                args = (at + 10) - idx;
                break;
            }
            case 3: args = 6; break;                 // window
            case 4: args = 2 + arg(2); break;        // texture data: address, count, data
            case 5: args = 2 + arg(2); break;        // polygon data: address, count, data
            case 6: args = 2 + 2 * arg(2); break;    // texture parameters: index, count, 2 words each
            case 7: args = 1; break;                 // mode
            case 8: args = 1; break;                 // z-sort mode
            case 9: args = 2; break;                 // focal distance
            case 10: args = 3; break;                // light source
            case 11:                                 // matrix: 3x3 then translation
                pending.push_back(s.refs.size());
                s.refs.push_back({idx + 1, 12, 0});
                matrix_in_force = idx + 1;
                args = 12;
                break;
            case 12:                                 // translation only
                pending.push_back(s.refs.size());
                s.refs.push_back({idx + 1, 3, 0});
                matrix_in_force = 0;                 // a matrix with its place replaced: not handled
                args = 3;
                break;
            case 13: args = 3; break;                // data memory push
            case 14: args = 33 + 3 * arg(33); break; // test
            case 15:
            case 19:
            case 21:
                s.end_reason = "end command";
                return;
            case 16: args = 1; break;                // dummy
            case 20: args = 2 + arg(2); break;       // log data
            case 22: args = 1; break;                // level of detail (one float)
            default: {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "command %u at word %u not understood", op, idx);
                s.end_reason = buf;
                return;
            }
        }
        if (args > kListWords) {
            s.end_reason = "argument count out of range";
            return;
        }
        if (op >= 4 && op <= 6) {
            s.loads.push_back(static_cast<uint64_t>(op) << 60 | static_cast<uint64_t>(arg(1)) << 28 | (arg(2) & 0xFFFFFFFu));
        }
        idx += 1 + args;
    }
    s.end_reason = "too many commands";
}

// Does this step's list load something the last step's did not? What a list loads stays in the
// interpreter's memory, and the game sends most of it only once, at its start: 48 blocks of 2048 words of
// texture and polygon data, one block a step. (In a race one small block is loaded again every step.)
bool LoadsSomethingNew(const Snapshot& prev, const Snapshot& cur) {
    return std::any_of(cur.loads.begin(), cur.loads.end(), [&prev](uint64_t load) {
        return std::find(prev.loads.begin(), prev.loads.end(), load) == prev.loads.end();
    });
}

void WriteFloats(uint8_t* base, uint32_t word, uint32_t count, const float* values) {
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t be = std::byteswap(AsBits(values[i]));
        std::memcpy(base + kListMemory + (word + i) * 4, &be, 4);
    }
}

// Pair each matrix of this step with the same object's matrix a step earlier, by order of
// appearance. The fallback for when the camera's own movement cannot be worked out.
void BuildPatchesByOrder(const Snapshot& prev, const Snapshot& cur, bool log) {
    g_patches.clear();
    if (!prev.valid || !cur.valid) return;
    std::unordered_map<uint64_t, uint32_t> where;
    where.reserve(prev.refs.size());
    for (const MatrixRef& r : prev.refs) {
        if (r.key != 0) where.emplace(r.key, r.word);
    }
    uint32_t unmatched = 0, turned = 0;
    std::vector<float> moves;
    for (const MatrixRef& r : cur.refs) {
        auto it = r.key != 0 ? where.find(r.key) : where.end();
        if (it == where.end()) {
            ++unmatched;
            continue;
        }
        Patch p{r.word, r.count, {}, {}};
        float turn = 0.0f, move = 0.0f;
        for (uint32_t i = 0; i < r.count; ++i) {
            p.from[i] = AsFloat(prev.words[it->second + i]);
            p.to[i] = AsFloat(cur.words[r.word + i]);
            const float d = std::fabs(p.to[i] - p.from[i]);
            if (r.count == 12 && i < 9) turn = std::max(turn, d);
            else move = std::max(move, d);
        }
        if (!(turn <= 0.35f) || !std::isfinite(move)) {   // a different view of it: a cut, or not the same thing
            ++turned;
            continue;
        }
        moves.push_back(move);
        g_patches.push_back(p);
    }
    // Something paired with the wrong instance jumps far more than the scene moves as a whole.
    float median = 0.0f, largest = 0.0f;
    uint32_t jumped = 0;
    if (!moves.empty()) {
        std::vector<float> sorted = moves;
        std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
        median = sorted[sorted.size() / 2];
        largest = *std::max_element(moves.begin(), moves.end());
        const float limit = 6.0f * median + 0.5f;
        size_t kept = 0;
        for (size_t i = 0; i < g_patches.size(); ++i) {
            if (moves[i] > limit) {
                ++jumped;
                continue;
            }
            g_patches[kept++] = g_patches[i];
        }
        g_patches.resize(kept);
    }
    if (log) {
        std::string ops;
        for (uint32_t op = 0; op < 32; ++op) {
            if (cur.op_count[op] == 0) continue;
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%u:%u ", op, cur.op_count[op]);
            ops += buf;
        }
        REXLOG_WARN("fps-blend: step {}: list from word {}, {} commands ({}), ended by: {}; {} matrices, "
                    "{} blended, {} with no partner, {} turned too far, {} jumped; move median {:.3f} largest {:.3f}",
                    g_steps, cur.start, cur.commands, ops, cur.end_reason, cur.refs.size(), g_patches.size(),
                    unmatched, turned, jumped, median, largest);
        for (size_t i = 0; i < cur.refs.size() && i < 3; ++i) {
            const MatrixRef& r = cur.refs[i];
            std::string values;
            for (uint32_t k = 0; k < r.count; ++k) {
                char buf[24];
                std::snprintf(buf, sizeof(buf), "%.3f ", AsFloat(cur.words[r.word + k]));
                values += buf;
            }
            REXLOG_WARN("fps-blend:   matrix {} at word {} key {:016X}: {}", i, r.word, r.key, values);
        }
    }
}

// ── Pairing by movement ──────────────────────────────────────────────────────
// A matrix is camera-relative: M = View * World. For anything standing still, last step's
// matrix is D * M with the same D for all of them: D is how the camera moved. So:
//   1. objects that appear once in both steps are paired directly, and the D most of them agree
//      on is the camera's movement (a large one is a cut: no blending that step);
//   2. everything else is paired with the instance of the same object that sits where a known
//      movement predicts: the camera's for scenery, a car's own for its wheels;
//   3. what is left takes the nearest instance under the camera's movement (a moving car), and
//      its movement joins the known ones.
struct Rigid {
    float r[9];
    float t[3];
};

Rigid LoadRigid(const std::vector<uint32_t>& words, uint32_t word, bool columns) {
    Rigid m;
    for (int i = 0; i < 9; ++i) m.r[columns ? (i % 3) * 3 + i / 3 : i] = AsFloat(words[word + i]);
    for (int i = 0; i < 3; ++i) m.t[i] = AsFloat(words[word + 9 + i]);
    return m;
}

bool NearRotation(const Rigid& m) {
    for (int row = 0; row < 3; ++row) {
        const float len = m.r[row * 3] * m.r[row * 3] + m.r[row * 3 + 1] * m.r[row * 3 + 1] +
                          m.r[row * 3 + 2] * m.r[row * 3 + 2];
        if (!(std::fabs(len - 1.0f) < 0.02f)) return false;
    }
    return std::isfinite(m.t[0]) && std::isfinite(m.t[1]) && std::isfinite(m.t[2]);
}

// D with prev = D * cur (cur's rotation taken as a pure rotation).
Rigid Movement(const Rigid& prev, const Rigid& cur) {
    Rigid d;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            d.r[i * 3 + j] = prev.r[i * 3] * cur.r[j * 3] + prev.r[i * 3 + 1] * cur.r[j * 3 + 1] +
                             prev.r[i * 3 + 2] * cur.r[j * 3 + 2];
        }
    }
    for (int i = 0; i < 3; ++i) {
        d.t[i] = prev.t[i] - (d.r[i * 3] * cur.t[0] + d.r[i * 3 + 1] * cur.t[1] + d.r[i * 3 + 2] * cur.t[2]);
    }
    return d;
}

// Where `cur` was a step ago if it moved by `d`: the translation of d * cur.
void Predict(const Rigid& d, const Rigid& cur, float out[3]) {
    for (int i = 0; i < 3; ++i) {
        out[i] = d.r[i * 3] * cur.t[0] + d.r[i * 3 + 1] * cur.t[1] + d.r[i * 3 + 2] * cur.t[2] + d.t[i];
    }
}

float Apart(const float a[3], const float b[3]) {
    return std::max({std::fabs(a[0] - b[0]), std::fabs(a[1] - b[1]), std::fabs(a[2] - b[2])});
}

bool SameMovement(const Rigid& a, const Rigid& b) {
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(a.r[i] - b.r[i]) > 0.02f) return false;
    }
    return Apart(a.t, b.t) < 0.15f;
}

// The scenery all moves by exactly the camera's movement (to rounding), which tells it from a
// loose crowd of things that each barely moved (the player's own car, seen from behind it).
bool SameMovementExact(const Rigid& a, const Rigid& b) {
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(a.r[i] - b.r[i]) > 0.004f) return false;
    }
    return Apart(a.t, b.t) < 0.05f;
}

struct Item {
    uint32_t word;
    uint64_t identity;
    Rigid m;
    bool rotation;      // a plain rotation, usable for working out a movement
    bool used = false;
};

std::vector<Item> Items(const Snapshot& s, bool columns) {
    std::vector<Item> out;
    for (const ObjectUse& u : s.uses) {
        Item it{u.matrix_word, u.identity, LoadRigid(s.words, u.matrix_word, columns), false};
        it.rotation = NearRotation(it.m);
        out.push_back(it);
    }
    return out;
}

bool g_last_was_cut = false;   // set by BuildPatchesByMovement
uint32_t g_cuts = 0;           // steps of the mode's own pairing that were camera cuts

// Returns false when the camera's movement could not be worked out (caller falls back).
bool BuildPatchesByMovement(const Snapshot& prev, const Snapshot& cur, bool log, std::vector<Patch>& out,
                            Rigid* camera_out = nullptr) {
    out.clear();
    if (!prev.valid || !cur.valid) return true;

    // The nine numbers are the rotation's COLUMNS (x' = m0*x + m3*y + m6*z + m9, as on the arcade
    // board). Read as rows they nearly fit while the camera barely turns, and give a camera
    // movement that is off for far objects.
    std::vector<Item> best_prev = Items(prev, true);
    std::vector<Item> best_cur = Items(cur, true);

    // Candidate movements: from every object that is there once in both steps.
    std::vector<Rigid> best_moves;
    {
        std::unordered_map<uint64_t, int> count_p, count_c;
        for (const Item& it : best_prev) ++count_p[it.identity];
        for (const Item& it : best_cur) ++count_c[it.identity];
        for (const Item& ci : best_cur) {
            if (!ci.rotation || count_c[ci.identity] != 1 || count_p[ci.identity] != 1) continue;
            for (const Item& pi : best_prev) {
                if (pi.identity == ci.identity && pi.rotation) best_moves.push_back(Movement(pi.m, ci.m));
            }
        }
    }
    if (best_moves.empty()) return false;

    // The camera's movement is the candidate that explains the most of the whole list (the
    // scenery, repeated objects included). A car's own parts also move as one, exactly, so
    // counting only the single objects that agree can pick a car instead.
    Rigid camera = best_moves[0];
    size_t best_agree = 0;
    for (size_t i = 0; i < best_moves.size(); ++i) {
        bool seen = false;
        for (size_t j = 0; j < i && !seen; ++j) seen = SameMovementExact(best_moves[i], best_moves[j]);
        if (seen) continue;
        size_t n = 0;
        for (const Item& ci : best_cur) {
            float where[3];
            Predict(best_moves[i], ci.m, where);
            const float reach = 0.03f + 0.0005f * std::max({std::fabs(where[0]), std::fabs(where[1]),
                                                          std::fabs(where[2])});
            for (const Item& pi : best_prev) {
                if (pi.identity == ci.identity && Apart(where, pi.m.t) < reach) {
                    ++n;
                    break;
                }
            }
        }
        if (n > best_agree) {
            best_agree = n;
            camera = best_moves[i];
        }
    }
    if (log) {
        for (size_t i = 0; i < best_moves.size() && i < 40; ++i) {
            const Rigid& d = best_moves[i];
            float turn_i = 0.0f;
            for (int k = 0; k < 9; ++k) turn_i = std::max(turn_i, std::fabs(d.r[k] - (k % 4 == 0 ? 1.0f : 0.0f)));
            REXLOG_WARN("fps-blend:   single object {}: moved {:.3f} {:.3f} {:.3f}, turned {:.4f}{}", i, d.t[0],
                        d.t[1], d.t[2], turn_i, SameMovementExact(d, camera) ? "  (with the camera group)" : "");
        }
    }

    // A cut: the camera did not move there, it was put there.
    float turn = 0.0f;
    for (int i = 0; i < 9; ++i) turn = std::max(turn, std::fabs(camera.r[i] - (i % 4 == 0 ? 1.0f : 0.0f)));
    const float travel = std::max({std::fabs(camera.t[0]), std::fabs(camera.t[1]), std::fabs(camera.t[2])});
    const bool cut = turn > 0.35f || travel > 8.0f;
    if (camera_out != nullptr) *camera_out = camera;
    g_last_was_cut = cut;

    // Every single object's own movement is known from the start (the camera's first): parts that
    // ride on it pair exactly.
    std::vector<Rigid> known{camera};
    for (const Rigid& d : best_moves) {
        bool have = false;
        for (const Rigid& k : known) have = have || SameMovement(k, d);
        if (!have && known.size() < 96) known.push_back(d);
    }
    uint32_t rigid = 0, nearest = 0, unmatched = 0, kept_rotation = 0;
    std::unordered_map<uint32_t, uint32_t> paired_with;   // this step's matrix -> last step's
    if (!cut) {
        std::unordered_map<uint64_t, int> count_c;
        for (const Item& it : best_cur) ++count_c[it.identity];
        std::vector<size_t> order(best_cur.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return count_c[best_cur[a].identity] < count_c[best_cur[b].identity];
        });
        for (size_t oi : order) {
            const Item& ci = best_cur[oi];
            // Its matrix was paired through another of its objects: use up this object's partner.
            const auto done = paired_with.find(ci.word);
            if (done != paired_with.end()) {
                for (Item& pi : best_prev) {
                    if (!pi.used && pi.identity == ci.identity && pi.word == done->second) {
                        pi.used = true;
                        break;
                    }
                }
                continue;
            }
            float best = 1e9f, best_camera = 1e9f;
            Item* hit = nullptr;
            Item* hit_camera = nullptr;
            for (Item& pi : best_prev) {
                if (pi.used || pi.identity != ci.identity) continue;
                for (size_t k = 0; k < known.size(); ++k) {
                    float where[3];
                    Predict(known[k], ci.m, where);
                    const float apart = Apart(where, pi.m.t);
                    if (apart < best) {
                        best = apart;
                        hit = &pi;
                    }
                    if (k == 0 && apart < best_camera) {
                        best_camera = apart;
                        hit_camera = &pi;
                    }
                }
            }
            Item* take = nullptr;
            // The camera's movement first: for a row of the same post, another known movement (a
            // car's) can put one post nearer its neighbour than the camera's puts it on itself.
            if (hit_camera != nullptr && best_camera < 0.2f) {
                take = hit_camera;
                ++rigid;
            } else if (hit != nullptr && best < 0.2f) {
                take = hit;
                ++rigid;
            } else if (hit_camera != nullptr && best_camera < 2.5f) {
                take = hit_camera;
                ++nearest;
                if (ci.rotation && take->rotation && known.size() < 96) {
                    const Rigid own = Movement(take->m, ci.m);
                    bool have = false;
                    for (const Rigid& k : known) have = have || SameMovement(k, own);
                    if (!have) known.push_back(own);
                }
            }
            if (take == nullptr) continue;
            take->used = true;
            paired_with[ci.word] = take->word;
            Patch p{ci.word, 12, {}, {}};
            float spin = 0.0f;
            for (uint32_t i = 0; i < 12; ++i) {
                p.from[i] = AsFloat(prev.words[take->word + i]);
                p.to[i] = AsFloat(cur.words[ci.word + i]);
                if (i < 9) spin = std::max(spin, std::fabs(p.to[i] - p.from[i]));
            }
            if (spin > 0.35f) {   // a spinning wheel: its place is blended, its turn is not
                for (uint32_t i = 0; i < 9; ++i) p.from[i] = p.to[i];
                ++kept_rotation;
            }
            out.push_back(p);
        }
    }
    {
        std::unordered_map<uint32_t, bool> matrices;
        for (const Item& it : best_cur) matrices[it.word] = true;
        unmatched = cut ? 0 : static_cast<uint32_t>(matrices.size() - paired_with.size());
    }
    if (log) {
        REXLOG_WARN("fps-blend: step {}: {} commands, {} objects; the camera's movement explains {} of them "
                    "(from {} single objects), "
                    "moved {:.3f}, turned {:.3f}{}; matrices paired: {} by a known movement, {} by nearest, {} not; "
                    "{} kept their turn; {} movements known; list ended by: {}",
                    g_steps, cur.commands, best_cur.size(), best_agree, best_moves.size(), travel, turn, cut ? " = CUT, no blending" : "", rigid,
                    nearest, unmatched, kept_rotation, known.size(), cur.end_reason);
    }
    return true;
}

// The 2D tile layers (the sky behind the 3D scene among them) are drawn by a software renderer
// (sub_821990C8, called from sub_821EE528 with the tile memory at 0x8335DF80). It reads eight
// 16-bit scroll registers at tile memory + 0x9000 + 32 * bank (bank = the byte at + 0x9061, 0..2)
// and runs when one of two "changed" bytes just below the tile memory is set; the caller clears
// both after it. In this port that renderer has no pixel buffer and returns at once: the SKY is a
// large picture (4096 wide) that sub_821E7ED8 places as four quads from two more registers of
// the same bank, + 16 (sideways, wraps at 4096) and + 18 (height, 11 bits). Those two are what
// matters; all ten are blended the same way.
constexpr uint32_t kTileMemory = 0x8335DF80u;
constexpr uint32_t kTileChangedA = 0x83352F00u + 45171;
constexpr uint32_t kTileChangedB = 0x83352F00u + 45175;

struct Scroll {
    bool valid = false;
    uint32_t at = 0;              // guest address of the eight registers
    uint16_t reg[10] = {};        // 0..7 the tile layers', 8 and 9 the sky picture's (see below)
    uint8_t changed[2] = {};
};

Scroll g_scroll_prev;
Scroll g_scroll_cur;

void CaptureScroll(Scroll& s, const uint8_t* base, bool log) {
    static uint32_t steps = 0, moved[10] = {}, set_a = 0, set_b = 0;
    static int furthest[10] = {};
    const uint8_t bank = base[kTileMemory + 0x9061];
    Scroll now;
    now.valid = bank < 3;
    now.at = kTileMemory + 0x9000 + 32u * bank;
    if (now.valid) {
        for (int i = 0; i < 10; ++i) {
            now.reg[i] = static_cast<uint16_t>((base[now.at + 2 * i] << 8) | base[now.at + 2 * i + 1]);
        }
    }
    now.changed[0] = base[kTileChangedA];
    now.changed[1] = base[kTileChangedB];
    ++steps;
    set_a += now.changed[0] != 0;
    set_b += now.changed[1] != 0;
    if (s.valid && now.valid) {   // the bank alternates from step to step, the values carry on
        for (int i = 0; i < 10; ++i) {
            const int d = static_cast<int16_t>(static_cast<uint16_t>(now.reg[i] - s.reg[i]));
            if (d != 0) ++moved[i];
            if (std::abs(d) > std::abs(furthest[i])) furthest[i] = d;
        }
    }
    s = now;
    if (!log) return;
    std::string line;
    for (int i = 0; i < 10; ++i) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), " r%d=%04X (%u steps, furthest %d)", i, now.reg[i], moved[i], furthest[i]);
        line += buf;
        moved[i] = 0;
        furthest[i] = 0;
    }
    REXLOG_WARN("fps-blend: tile scroll over {} steps: bank {}, changed bytes set in {} / {} steps;{}", steps, bank,
                set_a, set_b, line);
    steps = set_a = set_b = 0;
}

// A scroll register part of the way from last step's value to this step's. The registers are
// of different widths (the sky's sideways scroll wraps at 512, its height is 12 bits under four
// flag bits, another is a plain signed word), so: the narrowest width under which the bits above
// are the same in both steps and the step is small. A big jump is not blended.
uint16_t ScrollBetween(uint16_t from, uint16_t to, float t) {
    if (from == to) return to;
    for (int width : {9, 10, 11, 12, 16}) {
        const uint32_t mask = (1u << width) - 1;
        if (((from ^ to) & ~mask & 0xFFFFu) != 0) continue;
        const int half = 1 << (width - 1);
        const int d = static_cast<int>(((to - from) + half) & mask) - half;
        if (std::abs(d) > (width <= 9 ? 64 : width == 10 ? 128 : 512)) continue;
        const int step = static_cast<int>(std::lround(static_cast<float>(d) * t));
        return static_cast<uint16_t>((from & ~mask) | ((from + step) & mask));
    }
    return to;
}

// `shift`: test only, pushes the sky's sideways scroll (register 8) that many of its pixels.
void WriteScroll(uint8_t* base, float t, int shift = 0) {
    static const bool off = EnvInt("DT_BLEND_NO_SKY", 0, 1) != 0;
    if (off || !g_scroll_prev.valid || !g_scroll_cur.valid) return;
    for (int i = 0; i < 10; ++i) {
        uint16_t v = ScrollBetween(g_scroll_prev.reg[i], g_scroll_cur.reg[i], t);
        if (shift != 0 && i == 8) v = static_cast<uint16_t>((v + shift) & 0xFFF);
        base[g_scroll_cur.at + 2 * i] = static_cast<uint8_t>(v >> 8);
        base[g_scroll_cur.at + 2 * i + 1] = static_cast<uint8_t>(v);
    }
}

Rigid g_camera{};            // the camera's movement over the last step, when it could be worked out
bool g_camera_known = false;

void BuildPatches(const Snapshot& prev, const Snapshot& cur, bool log) {
    static const bool by_order = EnvInt("DT_BLEND_BY_ORDER", 0, 1) != 0;
    g_camera_known = !by_order && BuildPatchesByMovement(prev, cur, log, g_patches, &g_camera);
    if (!g_camera_known) BuildPatchesByOrder(prev, cur, log);
    if (g_camera_known && g_last_was_cut) ++g_cuts;
}

void ApplyBlend(uint8_t* base, float t) {
    float values[12];
    for (const Patch& p : g_patches) {
        for (uint32_t i = 0; i < p.count; ++i) values[i] = p.from[i] + (p.to[i] - p.from[i]) * t;
        WriteFloats(base, p.word, p.count, values);
    }
    // DT_BLEND_SKY_PUSH=<n>: every picture's sky n pixels sideways (compare a capture with a run
    // without it: the clouds must have moved, or these are not the registers the sky is drawn from).
    static const int push = EnvInt("DT_BLEND_SKY_PUSH", 0, 511);
    WriteScroll(base, t, push);
}

void Restore(uint8_t* base) {
    for (const Patch& p : g_patches) WriteFloats(base, p.word, p.count, p.to);
    WriteScroll(base, 1.0f);
}

// DT_BLEND_CHECK=1: how good is an in-between picture? Nothing says what the game would have
// drawn half a step in, but it does say what it drew one step in: so pair this step with the one
// TWO back, blend half way, and compare with the real step between them. Twice as hard as what
// the mode does (it pairs neighbouring steps).
//
// The plain difference also holds what no blend can know: a camera that shakes (the car
// scraping a wall) is not half way between its neighbours in the middle step. The camera's own
// two movements are known, so what that alone puts on an object standing still is worked out and
// taken off; what is left is a wrong pairing (metres) or the object's own change of speed (small).
// `near` must hold this step's pairing with the step before (its `from` is the truth).
void CheckAgainstMiddleStep(const Snapshot& two_back, const Snapshot& cur, const std::vector<Patch>& near) {
    static std::vector<Patch> far;
    static uint32_t steps = 0, compared = 0, off_10cm = 0, off_50cm = 0, unpaired = 0, skipped = 0;
    static double sum = 0.0, sum_plain = 0.0, worst = 0.0, worst_depth = 0.0;
    if (two_back.valid && cur.valid) {
        Rigid far_camera{};
        if (g_camera_known && BuildPatchesByMovement(two_back, cur, false, far, &far_camera) && !far.empty()) {
            std::unordered_map<uint32_t, const Patch*> by_word;
            for (const Patch& p : far) by_word[p.word] = &p;
            for (const Patch& truth : near) {
                if (truth.count != 12) continue;
                const auto it = by_word.find(truth.word);
                if (it == by_word.end()) {
                    ++unpaired;
                    continue;
                }
                const Patch& f = *it->second;
                Rigid now{};
                for (int i = 0; i < 3; ++i) now.t[i] = truth.to[9 + i];
                float one_back[3], two_back_at[3];
                Predict(g_camera, now, one_back);
                Predict(far_camera, now, two_back_at);
                double off = 0.0, plain = 0.0;
                for (int i = 0; i < 3; ++i) {
                    const double e = 0.5 * (static_cast<double>(f.from[9 + i]) + f.to[9 + i]) - truth.from[9 + i];
                    const double camera_part = 0.5 * (static_cast<double>(two_back_at[i]) + now.t[i]) - one_back[i];
                    plain = std::max(plain, std::fabs(e));
                    off = std::max(off, std::fabs(e - camera_part));
                }
                off = std::min(off, plain);   // something riding with the camera has no camera part
                ++compared;
                sum += off;
                sum_plain += plain;
                if (off > 0.1) ++off_10cm;
                if (off > 0.5) ++off_50cm;
                if (off > worst) {
                    worst = off;
                    worst_depth = std::max({std::fabs(now.t[0]), std::fabs(now.t[1]), std::fabs(now.t[2])});
                }
            }
        } else {
            ++skipped;
        }
    }
    if (++steps < 300) return;
    REXLOG_WARN("fps-blend: check over {} steps: {} objects compared, average {:.4f} off ({:.4f} with the "
                "camera's own shake), {} over 0.1, {} over 0.5, worst {:.3f} (an object {:.0f} away); {} had no "
                "partner two steps back; {} steps not checked",
                steps, compared, compared ? sum / compared : 0.0, compared ? sum_plain / compared : 0.0, off_10cm,
                off_50cm, worst, worst_depth, unpaired, skipped);
    steps = compared = off_10cm = off_50cm = unpaired = skipped = 0;
    sum = sum_plain = worst = worst_depth = 0.0;
}

}  // namespace

// ── The setting ([Display] refresh_rate in daytona.ini; see dt_fps_blend.h) ──────────────────
namespace dt_fps_blend {

namespace {
std::atomic<int> g_setting{0};        // 0 = 60 (off), -1 = the display's rate, else pictures per second
std::atomic<int> g_display_hz{0};     // the display's rate, 0 = not known
std::atomic<bool> g_native{false};
}  // namespace

void Set(std::string_view text) {
    std::string t;
    for (char c : text) {
        if (c != ' ' && c != '\t') t += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    int value = 0;
    if (t == "display" || t == "auto" || t == "monitor" || t == "match") {
        value = -1;
    } else {
        const double hz = std::atof(t.c_str());
        if (hz > 60.5) value = static_cast<int>(std::lround(std::min(hz, 480.0)));
    }
    g_setting.store(value);
}

std::string Setting() {
    const int s = g_setting.load();
    return s == 0 ? "60" : s == -1 ? "display" : std::to_string(s);
}

void SetNativeRenderer(bool native) { g_native.store(native); }

void ReadDisplayRate(void* native_window) {
    double hz = 0.0;
#if defined(_WIN32)
    if (native_window != nullptr) {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        const HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(native_window), MONITOR_DEFAULTTONEAREST);
        if (monitor != nullptr && GetMonitorInfoW(monitor, &info) &&
            EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
            hz = static_cast<double>(mode.dmDisplayFrequency);
        }
    }
#else
    (void)native_window;
    int count = 0;
    if (SDL_Window** windows = SDL_GetWindows(&count)) {
        if (count > 0) {
            if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(windows[0]))) {
                hz = static_cast<double>(mode->refresh_rate);
            }
        }
        SDL_free(windows);
    }
#endif
    // 0 and 1 are how a driver says "the default"; nothing real is below 24.
    const int rounded = hz >= 24.0 && hz <= 1000.0 ? static_cast<int>(std::lround(hz)) : 0;
    // The rate is asked again while the game runs (a window moved to another
    // monitor, a Steam Deck put in its dock). In the middle of such a change
    // the answer can be "not known" for a moment; the last known rate is kept
    // then, or the game would fall back to 60 and come back up a moment later.
    if (rounded == 0 && g_display_hz.load() != 0) return;
    if (rounded != g_display_hz.exchange(rounded)) {
        REXLOG_WARN("frame rate: the display the window is on shows {} pictures a second", rounded);
    }
}

std::atomic<uint32_t> g_frame_calls{0};

int DisplayRate() { return g_display_hz.load(); }

uint32_t FrameCount() { return g_frame_calls.load(std::memory_order_relaxed); }

std::atomic<float> g_picture_fraction{1.0f};

float PictureFraction() { return g_picture_fraction.load(std::memory_order_relaxed); }

uint32_t Steps() { return g_steps; }

int Rate() {
    // The research switches still work, and DT_BLEND=0 turns the mode off whatever the ini says.
    static const char* const env_blend = std::getenv("DT_BLEND");
    static const int env_hz = EnvInt("DT_PLUME_VBLANKHZ", 0, 480);
    if (env_blend != nullptr) return std::atoi(env_blend) != 0 && env_hz > 60 ? env_hz : 60;
    if (!g_native.load()) return 60;
    // DT_RATE_FLIP=<seconds> (developer switch): the mode off and on again every so many
    // seconds, as the settings overlay can do, to test changing it while the game runs.
    static const int flip = EnvInt("DT_RATE_FLIP", 0, 600);
    if (flip > 0) {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        if ((std::chrono::duration_cast<std::chrono::seconds>(now).count() / flip) % 2 == 1) return 60;
    }
    const int s = g_setting.load();
    const int hz = s == -1 ? g_display_hz.load() : s;
    // Within a couple of pictures of 60 there is nothing to gain, only uneven steps.
    return hz > 62 ? std::min(hz, 480) : 60;
}

}  // namespace dt_fps_blend

// Tells the native renderer's plugin which vblank rate to tick at (its plume_vblank_hz setting),
// from the frame hook, so that the two can never disagree for longer than a frame: a faster tick
// without the pacing below would be a faster game.
static void SyncVblankRate(int hz) {
    static int told = 60;
    if (hz == told) return;
    told = hz;
    rex::cvar::SetFlagByNameOrDefer("plume_vblank_hz", std::to_string(hz));
    REXLOG_WARN("frame rate: {} pictures a second, the game steps at 60 (daytona.ini refresh_rate = {})", hz,
                dt_fps_blend::Setting());
}

// DT_BLEND_LOG=1: every kind of screen whose "after the picture" was called, once: the address of
// its method (most are empty).
static void LogAfterPicture(uint8_t* base) {
    static std::vector<uint32_t> known;
    if (!dt_guest_mem::Readable(0x833F3070u, 4)) return;
    const uint32_t manager = REX_LOAD_U32(0x833F3070u);        // sub_821FDF40 reads it there
    if (!dt_guest_mem::Readable(manager, 4)) return;
    const uint32_t head = REX_LOAD_U32(manager);
    if (!dt_guest_mem::Readable(head, 12)) return;
    uint32_t node = REX_LOAD_U32(head);
    for (int i = 0; node != head && i < 256 && dt_guest_mem::Readable(node, 12); ++i, node = REX_LOAD_U32(node)) {
        const uint32_t task = REX_LOAD_U32(node + 8);
        if (!dt_guest_mem::Readable(task, 20)) continue;
        const uint32_t table = REX_LOAD_U32(task);
        if (!dt_guest_mem::Readable(table, 24)) continue;
        const uint32_t method = REX_LOAD_U32(table + 20);
        if (std::find(known.begin(), known.end(), method) != known.end()) continue;
        known.push_back(method);
        REXLOG_WARN("fps-blend: after the picture: method {:08X} (update {:08X}, draw {:08X})", method,
                    REX_LOAD_U32(table + 12), REX_LOAD_U32(table + 16));
    }
}

// The sky's placement: counted to show it runs in the draw half (so a register written before a
// draw is used for that picture).
static bool g_in_draw = false;
static uint32_t g_sky_in_draw = 0, g_sky_elsewhere = 0;
REX_HOOK_RAW(sub_821E7ED8) {
    ++(g_in_draw ? g_sky_in_draw : g_sky_elsewhere);
    __imp__sub_821E7ED8(ctx, base);
}

// "After the picture" (see the top of this file). Until 27 December 2026 it ran once a picture: the
// lobby's extra pictures then had no players in them, and its countdown ran at the display's rate.
static bool g_hold_after_picture = false;   // this picture may not be the step's last
static bool g_after_picture_owed = false;
extern "C" REX_FUNC(__imp__sub_821FDF40);
REX_HOOK_RAW(sub_821FDF40) {
    if (g_hold_after_picture) {
        g_after_picture_owed = true;
        return;
    }
    static const bool log = EnvInt("DT_BLEND_LOG", 0, 1) != 0;
    if (log) LogAfterPicture(base);
    __imp__sub_821FDF40(ctx, base);
}

// Before the next update: what the last step's pictures left undone.
static void SettleAfterPicture(PPCContext& ctx, uint8_t* base) {
    g_hold_after_picture = false;
    if (!g_after_picture_owed) return;
    g_after_picture_owed = false;
    sub_821FDF40(ctx, base);
}

REX_HOOK_RAW(sub_8219B320) {
    // One of the port's screens is up ([Display] menu_pauses_game): the game is held here,
    // between two frames, until it is gone (dt_freeze.cpp). The time held is owed nothing.
    static bool resync = false;
    if (dt_freeze::HoldIfPaused()) resync = true;
    dt_freeze::CountFrame();
    dt_fps_blend::g_frame_calls.fetch_add(1, std::memory_order_relaxed);
    static const int extra = EnvInt("DT_DOUBLE_DRAW", 0, 7);
    static const bool blend = EnvInt("DT_BLEND", 0, 1) != 0;
    static const bool log = EnvInt("DT_BLEND_LOG", 0, 1) != 0;
    // The rate can change while the game runs (the settings overlay, a display read late).
    const int hz = extra == 0 ? dt_fps_blend::Rate() : 60;
    static int hz_before = 60;
    static int owed = 0;                      // in 1/hz of a step; a whole step = update now
    if (hz != hz_before) {
        if (hz_before > 60) Restore(base);    // leave the game's own values in its memory
        hz_before = hz;
        owed = hz;                            // start with an update
        g_prev.valid = false;                 // nothing to blend from yet
        g_cur.valid = false;
        g_scroll_prev.valid = false;
        g_scroll_cur.valid = false;
        g_patches.clear();
        SettleAfterPicture(ctx, base);
    }
    if (extra == 0) SyncVblankRate(hz);
    // Only the paced mode below counts time; at 60 a hold has nothing to settle, and the flag
    // must not wait for the rate to be raised later and fire then.
    if (hz <= 60) resync = false;
    if (hz > 60) {
        // Paced to the display: one picture per vblank (the draw half waits for it), one update
        // per 1/60 s counted in vblanks, so the game keeps its speed at any rate above 60. The
        // picture shown is the last finished step moved back by what is still owed, so the
        // pictures are evenly spaced in game time whatever the rate (100 Hz: 3 updates per 5).
        const int unit = std::gcd(60, hz);
        // A picture that took two vblanks or more to show (the PC fell behind): the game is owed
        // those vblanks too, or it would run slow whenever the rate cannot be held. A long gap
        // (loading, the window dragged) is not caught up.
        static auto last = std::chrono::steady_clock::now();
        static uint32_t late = 0;
        static double longest = 0.0;
        const auto entered = std::chrono::steady_clock::now();
        if (resync) {
            // Just after a hold: the picture before it was on time, and the hold is no lateness.
            last = entered - std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                 std::chrono::duration<double>(1.0 / hz));
            resync = false;
        }
        const double periods = std::chrono::duration<double>(entered - last).count() * hz;
        last = entered;
        int due = 60;                         // one vblank's worth
        double counted = 1.0;
        if (periods >= 1.5 && periods < 30.0) {
            counted = std::min(periods, 4.0);
            due = static_cast<int>(std::lround(60.0 * counted));   // the time it really took
            ++late;
        }
        // Pictures that are each a little late (a PC just short of the rate: 1.05 vblanks every
        // time) never trip the test above, and the game would run that much slow. So the time not
        // accounted for is added up, forgetting slowly (an on-time picture's jitter averages
        // out), and a whole vblank of it is paid back as one extra vblank's worth.
        static double behind = 0.0;
        static uint32_t paid_back = 0;
        if (periods < 30.0) {
            longest = std::max(longest, periods);
            behind = behind * 0.995 + (periods - counted);
            if (behind >= 1.0) {
                behind -= 1.0;
                due += 60;
                ++paid_back;
            }
        }
        owed += due;
        for (int updates = 0; owed >= hz; ++updates) {
            if (updates == 2) {               // more than two steps behind: let the rest go
                owed %= hz;
                break;
            }
            owed -= hz;
            Restore(base);
            // (A second update for one picture: the step between was never drawn, and its "after the
            // picture" is due all the same, unless the game is one that draws nothing now.)
            if (updates > 0) {
                sub_821FC660(ctx, base);
                g_after_picture_owed = (ctx.r3.u32 & 0xFF) == 0;
            }
            SettleAfterPicture(ctx, base);
            sub_8219B1D0(ctx, base);          // update
            ++g_steps;
            static const bool check = EnvInt("DT_BLEND_CHECK", 0, 1) != 0;
            if (check) std::swap(g_two_back, g_prev);
            std::swap(g_prev, g_cur);
            Capture(g_cur, base);
            BuildPatches(g_prev, g_cur, log && (g_steps % 300) == 0);
            g_scroll_prev = g_scroll_cur;
            CaptureScroll(g_scroll_cur, base, log && (g_steps % 300) == 0);
            if (check) CheckAgainstMiddleStep(g_two_back, g_cur, g_patches);
            // Another step is due, but this one's list has to be drawn first: the next writes over it.
            if (owed >= hz && LoadsSomethingNew(g_prev, g_cur)) break;
        }
        // (Whole units only. A late picture adds the time it took, whatever that was, and the rest of a
        // unit then stays in `owed`: it counts for the speed, but in here it would shift every picture
        // from then on, at 120 to 0.8 and 1 of a step in place of 0.5 and 1.)
        const float fraction = std::min(1.0f, static_cast<float>(owed - owed % unit + unit) / static_cast<float>(hz));
        ApplyBlend(base, fraction);
        dt_fps_blend::g_picture_fraction.store(fraction, std::memory_order_relaxed);
        g_in_draw = true;
        g_hold_after_picture = true;
        sub_8219ADF8(ctx, base);              // draw + present
        g_hold_after_picture = false;
        g_in_draw = false;
        dt_fps_blend::g_picture_fraction.store(1.0f, std::memory_order_relaxed);
        if (log) {
            static uint32_t pictures = 0, steps_then = 0;
            static auto then = std::chrono::steady_clock::now();
            if (++pictures == 600) {
                const auto now = std::chrono::steady_clock::now();
                const double s = std::chrono::duration<double>(now - then).count();
                REXLOG_WARN("fps-blend: paced at {} Hz: {:.1f} pictures/s, {:.1f} game steps/s; {} pictures late, "
                            "the longest took {:.2f} vblanks, {} vblanks paid back; sky placed {} times in draws, {} "
                            "elsewhere; {} camera cuts",
                            hz, 600.0 / s, static_cast<double>(g_steps - steps_then) / s, late, longest, paid_back,
                            g_sky_in_draw, g_sky_elsewhere, g_cuts);
                g_sky_in_draw = g_sky_elsewhere = g_cuts = paid_back = 0;
                late = 0;
                longest = 0.0;
                pictures = 0;
                steps_then = g_steps;
                then = now;
            }
        }
        return;
    }
    if (extra == 0) {
        __imp__sub_8219B320(ctx, base);
        return;
    }
    sub_8219B1D0(ctx, base);   // update
    ++g_steps;
    if (blend || log) {
        Capture(g_cur, base);
        BuildPatches(g_prev, g_cur, log && (g_steps % 300) == 0);
    }
    for (int i = 1; i <= extra; ++i) {
        if (blend) ApplyBlend(base, static_cast<float>(i) / static_cast<float>(extra + 1));
        g_hold_after_picture = true;
        sub_8219ADF8(ctx, base);   // draw + present, an in-between picture
        g_hold_after_picture = false;
        g_after_picture_owed = false;          // the step's own picture below makes it
    }
    if (blend) Restore(base);
    sub_8219ADF8(ctx, base);       // draw + present, this step's picture
    if (blend || log) std::swap(g_prev, g_cur);
}
