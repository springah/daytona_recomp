// The commit this program was built from (dt_commit.h). The only file that is compiled again when just the commit has
// changed.

#include "dt_commit.h"

#include "daytona_commit_id.h"   // written by the build: scripts/write_commit.cmake

// scripts/stage_release.ps1 and scripts/stage_appimage.sh look for this text in the program.
const char* DaytonaCommitStamp() { return "daytona built from commit " DAYTONA_COMMIT "."; }
