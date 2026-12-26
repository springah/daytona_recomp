// Daytona USA -- the settings menu's page "Music from another version" (Sound): the music of the
// player's own Dreamcast or Saturn disc image, and whose songs the three courses play.
#pragma once

#include <ports_menu/ports_menu.h>
#include <ports_menu_rexglue/overlay_menu.h>

namespace dt_menu {

// The row on the Sound page that opens it.
pmenu::Row MusicImportRow(pmenu::Menu& menu);

// Before every OverlayMenu::Frame, open or not, on its thread: an import that has ended is told to
// the player, and its set chosen if no other was.
void FollowMusicImport(pmenu::rexglue::OverlayMenu& menu);

// The window is about to close: an import that runs is stopped, and waited for a moment. (Every file
// it writes is whole or not there, so a way out that does not come by here, or an import that does
// not answer in time, leaves a .tmp file at worst; the next import of the disc clears that.)
void StopMusicImport();

}  // namespace dt_menu
