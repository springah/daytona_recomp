// Daytona USA -- the game's own network packets, checked before the game reads them. See the .h.

#include "dt_lan_check.h"

#include <cmath>
#include <cstring>
#include <iterator>

namespace dt_lan_check {

namespace {

constexpr uint32_t kMostPlayers = 8;

// Reads forward and never past the end; once it would have, everything it gives is 0 and Ok is
// false. The game's own reader does the same with the packet, but not with where it writes to.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : data_(data), left_(size) {}
    const uint8_t* Take(size_t count) {
        if (!ok_ || count > left_) {
            ok_ = false;
            return nullptr;
        }
        const uint8_t* at = data_;
        data_ += count;
        left_ -= count;
        return at;
    }
    uint32_t Number(size_t bytes) {
        const uint8_t* at = Take(bytes);
        uint32_t value = 0;
        for (size_t i = 0; at != nullptr && i < bytes; ++i) value = value << 8 | at[i];
        return value;
    }
    size_t Left() const { return left_; }
    bool Ok() const { return ok_; }
    bool Done() const { return ok_ && left_ == 0; }

private:
    const uint8_t* data_;
    size_t left_;
    bool ok_ = true;
};

// sub_821A6548 copies this into the car's 448 bytes: 72 bytes, 16 more when byte 1 is
// not 0, and 4 for each of the byte 2 cars, which land from +288 on, after one for each player.
bool CarState(const uint8_t* data, size_t size) {
    if (size < 72 || data[0] != size) return false;
    const size_t cars = data[2];
    if (cars > (448 - 288) / 4 - kMostPlayers) return false;
    if (size != 72 + (data[1] != 0 ? 16 : 0) + 4 * cars) return false;
    // The length of the sender's step in microseconds (a sixtieth of a second: 16667). The game takes it
    // off the packet's age again and again, so a tiny one would keep it busy for ever (sub_821BA628).
    const uint32_t step = data[6] | uint32_t(data[7]) << 8;
    if (step < 8000 || step > 40000) return false;
    // Laps done, and the lap by the place on the course, below 0 the wrong way round.
    if (data[68] > 100 || static_cast<int8_t>(data[69]) > 100 || static_cast<int8_t>(data[69]) < -101) return false;
    // Seven numbers with a fraction (place, direction, speed): none endless, none "not a number".
    // (The record is the arcade board's own memory, so these are little-endian.)
    for (size_t at = 16; at < 44; at += 4) {
        const uint32_t bits = uint32_t(data[at + 3]) << 24 | uint32_t(data[at + 2]) << 16 |
                              uint32_t(data[at + 1]) << 8 | data[at];
        float value;
        std::memcpy(&value, &bits, 4);
        if (!std::isfinite(value) || std::fabs(value) > 1.0e7f) return false;
    }
    return true;
}

// The choices of "Create Match" (8 bytes), five of them an index into a list of texts
// (sub_8215C600: 356 to 363, 364 to 376, 377 to 379, 380 to 383, 384 to 387).
bool RaceChoices(const uint8_t* choices) {
    return choices[1] <= 7 && choices[2] <= 12 && choices[3] <= 2 && choices[4] <= 3 && choices[5] <= 3;
}

bool PlayerNumber(uint32_t player) { return player >= 1 && player <= kMostPlayers; }

// Kinds 1 and 2: a car's state again, by the way that does not lose packets (at the finish).
bool CarMessage(Reader& r) {
    const uint32_t player = r.Number(1);
    const uint32_t length = r.Number(2);
    const uint8_t* state = r.Take(length);
    // (Player 0: the game reads the message and does nothing with it.)
    return r.Done() && (player == 0 || (PlayerNumber(player) && CarState(state, length)));
}

// Kind 0: every player, then the settings of the race. The object has room for 8 of them.
bool PlayersMessage(Reader& r, bool host_answers) {
    const uint32_t players = r.Number(1);
    if (players < 1 || players > kMostPlayers) return false;
    for (uint32_t i = 0; i < players; ++i) {
        r.Take(36 + 4 + 4 + 1 + 4 + 1 + 8);         // address (3), here or gone, id (2), id of the profile
        const uint32_t length = r.Number(4);        // the name with its 0, in 16 bytes
        if (length < 1 || length > 16) return false;
        const uint8_t* name = r.Take(length);
        if (name == nullptr || name[length - 1] != 0) return false;
        r.Take(1 + 4 + 8 + 16);
    }
    const uint8_t* race = r.Take(28);
    if (!r.Done()) return false;
    if (!host_answers) return true;
    if (race[0] > kMostPlayers || race[1] > kMostPlayers || race[2] > kMostPlayers || race[3] > kMostPlayers)
        return false;
    return RaceChoices(race + 4);
}

}  // namespace

bool CarPacket(const uint8_t* data, size_t size) {
    Reader r(data, size);
    const uint32_t length = r.Number(2);
    const uint32_t player = r.Number(1);
    r.Take(1);
    return r.Ok() && length == size - 2 && PlayerNumber(player) && CarState(data + 4, size - 4);
}

bool MayMove(const Race& race, uint32_t player, uint32_t from) {
    if (race.players > kMostPlayers || race.here_count > kMostPlayers) return false;
    if (player < 1 || player > race.players) return false;
    const uint32_t id = race.order[player - 1];
    for (uint32_t i = 0; i < race.here_count; ++i) {
        if (race.here[i].id == id) return i != 0 && (from == 0 || from == race.here[i].address);
    }
    return false;
}

bool InTime(const uint8_t* state, uint32_t clock) {
    const uint32_t stamp = state[8] | uint32_t(state[9]) << 8 | uint32_t(state[10]) << 16 | uint32_t(state[11]) << 24;
    return uint64_t(stamp) < uint64_t(clock) + 2000000;   // (the sign of a difference lets 36 minutes ahead pass)
}

bool Joins::Take(const uint8_t* data, size_t size, uint32_t from, double now) {
    // The library's packets: a length of 2 bytes, then the kind. 1 asks to join, with its number at +11
    // of at least 24 bytes (sub_8246D498); 3, from the same machine, ends the joining (sub_82473158).
    if (size < 3) return true;
    if (data[2] == 3) {
        for (Join& join : joins_) join.done = join.done || (join.known && join.from == from);
        return true;
    }
    if (data[2] != 1 || size < 24) return true;
    const uint32_t id = uint32_t(data[11]) << 24 | uint32_t(data[12]) << 16 | uint32_t(data[13]) << 8 | data[14];
    for (const Join& join : joins_) {
        if (join.known && join.id == id) return join.from == from && !join.done && now - join.first < kJoinLasts;
    }
    joins_[next_] = {id, from, now, true, false};
    next_ = (next_ + 1) % std::size(joins_);
    return true;
}

bool SearchPacket(const uint8_t* data, size_t size) {
    static constexpr uint8_t kVersion[4] = {0x01, 0x32, 0xDD, 0xEA};   // 20110826
    if (size < 16 || size > 160 || std::memcmp(data, kVersion, 4) != 0) return false;
    Reader r(data + 4, size - 4);
    // The answer (0) is always whole. The question (1) is only its first 16 bytes.
    if (r.Number(4) != 0) return true;
    r.Take(8);                                      // the number of the question
    const uint8_t* race = r.Take(144);              // one line of the list, kept as it is
    if (!r.Done()) return false;
    bool ends = false;                              // the host's name: 16 letters of 2 bytes with its 0
    for (size_t i = 0; i < 16; ++i) ends = ends || (race[2 * i] == 0 && race[2 * i + 1] == 0);
    const auto number = [race](size_t at) {
        return uint32_t(race[at]) << 24 | uint32_t(race[at + 1]) << 16 | uint32_t(race[at + 2]) << 8 | race[at + 3];
    };
    return ends && number(92) <= kMostPlayers && number(96) <= kMostPlayers && number(100) <= kMostPlayers &&
           number(124) <= kMostPlayers && RaceChoices(race + 128);
}

bool Message(const uint8_t* data, size_t size, bool host_answers) {
    Reader r(data, size);
    const uint32_t kind = r.Number(1);
    r.Take(1 + 4);
    if (!r.Ok()) return false;
    uint32_t count = 0;
    switch (kind) {
        case 0: return PlayersMessage(r, host_answers);
        case 1:
        case 2: return CarMessage(r);
        case 3:                                     // the order of the start: a number for each
            count = r.Number(1);
            if (count > kMostPlayers) return false;
            r.Take(4 * count);
            return r.Done();
        case 4:
        case 6:
        case 9:
        case 11: r.Take(36); return r.Done();       // a player's address, and what he has done by now
        case 5: r.Take(36 + 1 + 8 + 16); return r.Done();
        case 7: return r.Done();
        case 8: r.Take(8); return r.Done();         // when the race starts
        case 10:                                    // the race: 24 bytes, then 20 for each player
            r.Take(24);
            count = r.Number(1);
            if (count > kMostPlayers) return false;
            r.Take(20 * count);
            return r.Done();
        case 12: r.Take(4); return r.Done();
        default: return false;                      // 13 is a voice: this version sends none
    }
}

}  // namespace dt_lan_check
