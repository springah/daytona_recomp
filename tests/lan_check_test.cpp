// The checks of the network packets (src/dt_lan_check.h), by themselves, with no game:
//   clang++ -std=c++20 -g -fsanitize=address -I src tests/lan_check_test.cpp src/dt_lan_check.cpp -o t && ./t
// Every packet is a heap block of exactly its size, so a read past it ends the test.

#include "dt_lan_check.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <tuple>
#include <vector>

using Bytes = std::vector<uint8_t>;
using Check = bool (*)(const uint8_t*, size_t);

static int g_failed = 0;

static bool Ask(Check check, const Bytes& b) {
    auto exact = std::make_unique<uint8_t[]>(b.size());
    std::memcpy(exact.get(), b.data(), b.size());
    return check(exact.get(), b.size());
}
static void Is(bool right, const char* what) {
    if (!right) {
        ++g_failed;
        std::printf("WRONG: %s\n", what);
    }
}
static void Add(Bytes& b, size_t count, uint8_t value = 0) { b.insert(b.end(), count, value); }

static Bytes State(bool more, uint8_t cars) {
    Bytes b(72 + (more ? 16 : 0) + 4 * cars);
    b[0] = uint8_t(b.size());
    b[1] = more;
    b[2] = cars;
    b[6] = 0x1B, b[7] = 0x41;   // a step of 16667
    return b;
}
static Bytes Car(uint8_t player, const Bytes& state) {
    Bytes b{0, uint8_t(state.size() + 2), player, 0};
    b.insert(b.end(), state.begin(), state.end());
    return b;
}
static Bytes Kind(uint8_t kind) { return {kind, 0xFF, 0, 0, 0, 1}; }
static Bytes Players(uint8_t count, const char* name, size_t name_size) {
    Bytes b = Kind(0);
    b.push_back(count);
    for (int i = 0; i < count; ++i) {
        Add(b, 58);
        for (int shift = 24; shift >= 0; shift -= 8) b.push_back(uint8_t(name_size >> shift));
        for (size_t c = 0; c < name_size; ++c) b.push_back(uint8_t(c < std::strlen(name) ? name[c] : 0));
        Add(b, 29);
    }
    Add(b, 28);
    return b;
}
static Bytes Answer() {
    Bytes b(160);
    const uint8_t version[4] = {0x01, 0x32, 0xDD, 0xEA};
    std::memcpy(b.data(), version, 4);
    b[17] = 'H';
    return b;
}

int main() {
    using dt_lan_check::CarPacket;
    using dt_lan_check::SearchPacket;
    const Check Message = [](const uint8_t* data, size_t size) { return dt_lan_check::Message(data, size, true); };
    const Check FromGuest = [](const uint8_t* data, size_t size) { return dt_lan_check::Message(data, size, false); };
    // What the game sends, taken from its own packets: 132 and 148 bytes.
    Is(Car(2, State(false, 14)).size() == 132 && Ask(CarPacket, Car(2, State(false, 14))), "a guest's car");
    Is(Car(1, State(true, 14)).size() == 148 && Ask(CarPacket, Car(1, State(true, 14))), "the host's car");
    Is(Ask(CarPacket, Car(8, State(true, 32))), "32 cars fit");
    Is(!Ask(CarPacket, Car(8, State(true, 33))), "33 cars do not");
    Is(!Ask(CarPacket, Car(0, State(false, 14))) && !Ask(CarPacket, Car(9, State(false, 14))), "players 0 and 9");
    {
        Bytes b = Car(2, State(false, 14));
        b[4 + 2] = 15;
        Is(!Ask(CarPacket, b), "more cars than are there");
        b = Car(2, State(false, 14));
        b[4 + 1] = 1;
        Is(!Ask(CarPacket, b), "a part that is not there");
        b = Car(2, State(false, 14));
        Add(b, 4);
        Is(!Ask(CarPacket, b), "something behind it");
        b = Car(2, State(false, 14));
        b[4 + 19] = 0x7F, b[4 + 18] = 0xC0;
        Is(!Ask(CarPacket, b), "not a number");
        b[4 + 19] = 0x44, b[4 + 18] = 0x7A, b[4 + 16] = 0xFF, b[4 + 17] = 0xFF;   // 1003.99..., little-endian
        Is(Ask(CarPacket, b), "a place on the course");
    }
    for (auto [low, high, right] : {std::tuple{0, 0, false}, {1, 0, false}, {0x3F, 0x1F, false}, {0x40, 0x1F, true},
                                    {0x40, 0x9C, true}, {0x41, 0x9C, false}, {0xFF, 0xFF, false}}) {
        Bytes b = Car(2, State(false, 14));
        b[4 + 6] = uint8_t(low), b[4 + 7] = uint8_t(high);
        Is(Ask(CarPacket, b) == right, "the length of a step");
    }
    for (auto [done, by_place, right] : {std::tuple{8, 8, true}, {0, 255, true}, {100, 100, true}, {101, 0, false},
                                         {8, 101, false}, {8, 0x80, false}}) {
        Bytes b = Car(2, State(false, 14));
        b[4 + 68] = uint8_t(done), b[4 + 69] = uint8_t(by_place);
        Is(Ask(CarPacket, b) == right, "the laps");
    }
    {
        Bytes state = State(false, 14);
        const auto at = [&](uint32_t stamp, uint32_t clock = 60000000) {
            for (int i = 0; i < 4; ++i) state[size_t(8 + i)] = uint8_t(stamp >> 8 * i);
            return dt_lan_check::InTime(state.data(), clock);
        };
        Is(at(60000000) && at(59900000) && at(0) && at(61999999), "a time that can be");
        Is(!at(62000000) && !at(2000000000) && !at(0x7FFFFFF0), "a time from the future");
        // 36 minutes ahead and more: the sign of the difference would call that "behind".
        Is(!at(60000000u + 0x7FFFFFFF) && !at(60000000u + 0x80000000) && !at(2207000000) && !at(4294000000),
           "a time from far ahead");
        Is(!at(0xFFFFFFFF) && !at(0xFFFFFFFF, 0) && !at(2000000, 0) && at(1999999, 0), "the largest time there is");
        Is(at(0xFFFFFFFF, 0xFFFFFFF0) && at(0, 0xFFFFFFF0) && at(1000, 3000000000), "a clock near its end");
    }
    for (int kind : {1, 2}) {
        const Bytes state = State(true, 14);
        Bytes b = Kind(uint8_t(kind));
        Add(b, 1, 2);
        b.push_back(0), b.push_back(uint8_t(state.size()));
        b.insert(b.end(), state.begin(), state.end());
        Is(Ask(Message, b), "a car's state in a message");
        b[7] = 0x10;
        Is(!Ask(Message, b), "its length too long");
    }
    Is(Ask(Message, Players(1, "Host", 5)) && Ask(Message, Players(8, "123456789012345", 16)), "1 and 8 players");
    Is(!Ask(Message, Players(9, "Host", 5)) && !Ask(Message, Players(0, "Host", 5)), "9 and 0 players");
    Is(!Ask(Message, Players(2, "12345678901234567", 17)), "a name of 17");
    Is(!Ask(Message, Players(2, "1234567890123456", 16)), "a name without an end");
    {
        Bytes b = Players(2, "Host", 5);
        b[b.size() - 28 + 5] = 8;
        Is(!Ask(Message, b), "a course that is not there");
        Is(Ask(FromGuest, b), "a guest's settings do not count");
        b = Kind(3), Add(b, 1, 8), Add(b, 32);
        Is(Ask(Message, b), "an order of 8");
        b = Kind(3), Add(b, 1, 9), Add(b, 36);
        Is(!Ask(Message, b), "an order of 9");
        b = Kind(10), Add(b, 24), Add(b, 1, 8), Add(b, 160);
        Is(Ask(Message, b), "a race of 8");
        b = Kind(10), Add(b, 24), Add(b, 1, 9), Add(b, 180);
        Is(!Ask(Message, b), "a race of 9");
        for (auto [kind, size] : {std::pair{4, 36}, {5, 61}, {6, 36}, {7, 0}, {8, 8}, {9, 36}, {11, 36}, {12, 4}}) {
            b = Kind(uint8_t(kind)), Add(b, size_t(size));
            Is(Ask(Message, b), "a message of one size");
            Add(b, 1);
            Is(!Ask(Message, b), "one byte more");
            b.resize(b.size() - 2);
            Is(!Ask(Message, b), "one byte less");
        }
        for (int kind = 13; kind < 256; ++kind) Is(!Ask(Message, Kind(uint8_t(kind))), "an unknown kind");
    }
    {   // whose car a packet may move
        using dt_lan_check::MayMove;
        dt_lan_check::Race race;
        race.players = 2;
        race.order[0] = 11, race.order[1] = 22;
        race.here[0] = {11, 0x7F000002}, race.here[1] = {22, 0x7F000003};
        race.here_count = 2;   // we are player 1
        Is(MayMove(race, 2, 0x7F000003) && MayMove(race, 2, 0), "the other's car, from him");
        Is(!MayMove(race, 2, 0x7F000009), "the other's car, from a stranger");
        Is(!MayMove(race, 1, 0x7F000003) && !MayMove(race, 1, 0x7F000002) && !MayMove(race, 1, 0), "our own car");
        for (uint32_t p : {0u, 3u, 4u, 8u, 9u, 0xFFFFFFFFu}) Is(!MayMove(race, p, 0x7F000003) && !MayMove(race, p, 0), "nobody's car");
        race.order[0] = 22, race.order[1] = 11;   // we are player 2
        Is(MayMove(race, 1, 0x7F000003) && !MayMove(race, 2, 0x7F000003), "the other way round");
        race.players = 3, race.order[2] = 33;     // he has left
        Is(!MayMove(race, 3, 0x7F000003) && !MayMove(race, 3, 0), "somebody who is not here");
        race.players = 9;
        Is(!MayMove(race, 1, 0x7F000003), "more players than there can be");
        Is(!MayMove({}, 1, 0x7F000003), "no race");
    }
    Is(Ask(SearchPacket, Answer()), "an answer to a search");
    {
        Bytes b = Answer();
        for (int i = 0; i < 16; ++i) b[size_t(17 + 2 * i)] = 'x';
        Is(!Ask(SearchPacket, b), "a host's name without an end");
        b = Answer(), b[16 + 129] = 200;
        Is(!Ask(SearchPacket, b), "a course that is not there");
        b = Answer(), b.resize(100);
        Is(!Ask(SearchPacket, b), "half an answer");
        b = Answer(), b.resize(16), b[7] = 1;
        Is(Ask(SearchPacket, b), "a question");
        b[0] = 9;
        Is(!Ask(SearchPacket, b), "another game's question");
    }
    {
        dt_lan_check::Joins joins;
        const auto packet = [](uint8_t kind, uint8_t id) {
            Bytes b(kind == 1 ? 160 : 11);
            b[1] = uint8_t(b.size() - 2), b[2] = kind;
            if (kind == 1) b[14] = id;
            return b;
        };
        const auto take = [&](const Bytes& b, uint32_t from, double now) {
            auto exact = std::make_unique<uint8_t[]>(b.size());
            std::memcpy(exact.get(), b.data(), b.size());
            return joins.Take(exact.get(), b.size(), from, now);
        };
        Is(take(packet(1, 1), 3, 0.0) && take(packet(1, 1), 3, 2.0), "a join, and the same again while it waits");
        Is(!take(packet(1, 1), 4, 2.5), "the same join from another machine");
        Is(take(packet(3, 0), 3, 3.0) && !take(packet(1, 1), 3, 4.0), "a join again when it was done");
        Is(take(packet(1, 2), 3, 5.0), "the same machine with a new join");
        Is(!take(packet(1, 2), 3, 36.0), "a join again after a long time");
        for (uint8_t id = 10; id < 100; ++id) Is(take(packet(1, id), 5, 40.0), "many joins");
        for (size_t size = 1; size < 24; ++size) Is(take(Bytes(size, 1), 3, 50.0), "too short for a join");
        Is(take(Bytes(6, 0xC0), 3, 50.0), "another packet of the library");
    }
    // Five million wrong ones: whole packets with bytes changed, and cut anywhere.
    std::mt19937 random(1);
    const std::vector<std::pair<Check, Bytes>> whole{{CarPacket, Car(2, State(true, 14))}, {Message, Players(3, "Host", 5)},
                                                     {Message, Players(8, "Guest", 16)}, {SearchPacket, Answer()}};
    size_t taken = 0;
    for (int i = 0; i < 5000000; ++i) {
        auto [check, b] = whole[random() % whole.size()];
        for (uint32_t n = 1 + random() % 4; n > 0; --n) b[random() % b.size()] = uint8_t(random());
        if (random() % 2) b.resize(random() % (b.size() + 1));
        taken += Ask(check, b);
    }
    std::printf("%s; of 5000000 changed packets %zu are still whole\n", g_failed ? "FAILED" : "all right", taken);
    return g_failed != 0;
}
