#pragma once
// Daytona USA -- local network play: the game's own system link mode (dt_lan.cpp).

#include <string>

namespace dt_lan {

// Before the game starts: the version every packet carries ("1.3.1"), and the check of what arrives.
void SetUp(const char* version);

// In words, for the settings menu: "On, 192.168.1.20", or why not.
std::string Now();

// Another player was refused since the last call: the text to show him; empty = none.
std::string TakeRefusal();

// A picture is being shown: for the pacing lines of the network log (net_lan_log).
void NotePicture();

}  // namespace dt_lan
