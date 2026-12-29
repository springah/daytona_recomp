#pragma once
// Daytona USA -- the game's own network packets, checked before the game reads them.
//
// The game was written for a network where every packet came, signed, from a console. On a home
// network anybody can send one. Its readers bound nothing they are told (a count of players, the
// length of a name or of a car's state), so a wrong packet could write past the end of an object.
// Everything it reads passes here first, and a packet that is not exactly of the form below is
// dropped. No game code or memory is used, so that this can be tested by itself.
//
// Numbers are big-endian, but for those inside a car's state. The three ports are the title's own.

#include <cstddef>
#include <cstdint>

namespace dt_lan_check {

// UDP 1000, fifteen a second each way: the state of a player's car and of the computer's cars he
// drives. A length of 2 bytes, the player (1 to 8), one unused byte, a CarState; nothing after it
// (the game could add voices there).
bool CarPacket(const uint8_t* data, size_t size);

// UDP 1002, 160 bytes: "who has a race?" and the answer.
bool SearchPacket(const uint8_t* data, size_t size);

// One message of the reliable layer (UDP 1001; the layer itself is a library that checks its own
// lengths), as the game's reader sub_8219CBF8 gets it: its kind (0 to 13), whom it is for, a
// number of 4 bytes, and the body of that kind.
//
// Kind 0 ends with the settings of the race. They count only in a host's answer to a guest
// (`host_answers`); everybody else sends there whatever his memory held, and the game skips it.
bool Message(const uint8_t* data, size_t size, bool host_answers);

// Who is in the race, as the game keeps it: the order (player 1 first) by their ids, and who is here,
// oneself first, with the address each one joined from.
struct Race {
    uint32_t players = 0;
    uint32_t order[8] = {};
    struct {
        uint32_t id, address;
    } here[8] = {};
    uint32_t here_count = 0;
};

// Whether a car's state for `player` (1 to 8), sent from `from`, may be taken. The game turns the
// number into a place in its table of the OTHER players' cars without a look at how many there are or
// at who sent it: in a race of two "player 3" would be the car one drives oneself. So it has to be
// somebody else in this race, and his own machine that sends it. `from` 0: it came over the reliable
// layer, so from somebody who joined.
bool MayMove(const Race& race, uint32_t player, uint32_t from);

// Whether the time a car's state (`state`, already found whole) was made at can be: not more than two
// seconds ahead of our own race clock, in microseconds. The game takes only newer ones from then on, so
// one from far ahead would hold that car still for the rest of the race.
bool InTime(const uint8_t* state, uint32_t clock);

// The joins that came to UDP 1001, so that a recorded one sent again is not taken for a new player.
// The library asks to join with a number it makes anew for each try, and repeats the packet until it is
// answered, ten times in a second. So the same number may come again only from the same machine, only
// until that join is done, and for no longer than kJoinLasts seconds.
class Joins {
public:
    static constexpr double kJoinLasts = 5.0;
    // Every packet of UDP 1001, in order; `now` in seconds. False: a join that was here before.
    bool Take(const uint8_t* data, size_t size, uint32_t from, double now);

private:
    struct Join {
        uint32_t id = 0, from = 0;
        double first = 0.0;
        bool known = false, done = false;
    };
    Join joins_[64];   // the oldest makes room
    size_t next_ = 0;
};

}  // namespace dt_lan_check
