// Daytona USA -- the settings menu's page "Music" (Sound): songs of the player's own in place of the
// game's, the music of his own Dreamcast or Saturn disc image, and whose songs the three courses play.
#pragma once

#include <ports_menu/ports_menu.h>
#include <ports_menu_rexglue/overlay_menu.h>

namespace dt_menu {

// The row on the Sound page that opens it.
pmenu::Row MusicRow(pmenu::Menu& menu);

// From inside OverlayMenu::Frame, open or not, where it asks for the input (MakeGameMenu): an import
// that has ended is told to the player, and its set chosen if no other was; so is a song that was copied. In there since it changes
// the menu and the settings, which SaveNow reads on the window's thread when the game is closed:
// both hold the menu's lock.
void FollowMusic(pmenu::rexglue::OverlayMenu& menu);

// The window is about to close: an import or a copy that runs is stopped, and waited for a moment. (Every file
// it writes is whole or not there, so a way out that does not come by here, or an import that does
// not answer in time, leaves a .tmp file at worst; the next import of the disc clears that.)
void StopMusicWork();

}  // namespace dt_menu
