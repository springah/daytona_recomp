#!/usr/bin/env bash
# Assemble THIRD-PARTY-NOTICES.txt from the licence files vendored in the SDK
# (and any renderer) submodules, so the notices that ship in a bundle are the
# real texts rather than a hand-maintained summary that drifts at every pin bump.
#
# Why this file exists at all: the bundles ship rexruntime (statically linking
# FFmpeg and libmspack -- both LGPL-2.1 -- plus a stack of permissive
# components), and every one of those licences requires the notice to travel
# with the binary.
#
# Usage: scripts/gen_third_party_notices.sh [> THIRD-PARTY-NOTICES.txt]
#        SDK=<path> overrides the SDK tree (default: the pinned submodule).
#
# This file is shared by the recomp ports and is byte-identical in each of
# them EXCEPT for the PER-GAME block below. Change anything else in every repo.
set -euo pipefail
cd "$(dirname "$0")/.."

# ===================== PER-GAME BLOCK (the only part that differs) ===========
GAME_NAME="Daytona USA"                       # title line and "(recompiled)"
GAME_OWNER="SEGA"                             # who owns the game's code, data, audio, artwork
REPO_URL="https://github.com/springah/daytona_recomp"
PORT_TERMS="NOTICE.md and LICENSE"            # files in the repo that state the port's own terms
TITLE_RULE_LEN=46                             # length of the "====" line under the title
SDK_PARTS="rexruntime"                        # what the SDK entry says the bundle ships
USE_TRACY=1                                   # 1 if TracyClient ships in the bundle
# Repo-relative licence files that must exist (a submodule this port vendors itself).
REQUIRED_FILES=(thirdparty/plume/LICENSE thirdparty/ports_menu/LICENSE thirdparty/ports_menu/licenses/NotoSans-OFL.txt)
# Extra components, "name|licence|upstream|licence path (relative to the SDK, else to the repo)".
# AFTER_SDK entries are listed straight after the SDK entry, AT_END ones after the SDK's own list.
COMPONENTS_AFTER_SDK=(
  "plume (render interface behind the native renderer)|MIT|https://github.com/renderbag/plume|thirdparty/plume/LICENSE"
  "D3D12 Memory Allocator (Windows)|MIT|https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator|thirdparty/plume/contrib/D3D12MemoryAllocator/LICENSE.txt"
  "smol-v (SPIR-V compression, Vulkan path)|MIT / public domain|https://github.com/aras-p/smol-v|thirdparty/smol-v/license.txt"
  "ports_menu (in-game settings menu)|BSD-3-Clause|https://github.com/springah/ports_menu|thirdparty/ports_menu/LICENSE"
)
COMPONENTS_AT_END=(
  "Noto Sans (font of the settings menu and the set-up window; a subset inside ports_menu, embedded in the executable)|OFL-1.1|https://github.com/notofonts/latin-greek-cyrillic|thirdparty/ports_menu/licenses/NotoSans-OFL.txt"
  # LICENSE of the author's repository, github.com/bluescan/proggyfonts at 139ec08a, git blob 1dfb54d9.
  "ProggyClean (font inside Dear ImGui) and ProggyTiny (font of the SDK's own screens)|MIT|https://github.com/bluescan/proggyfonts|dist/Proggy.LICENSE"
  "puff (zlib contrib; the music import's deflate decoder is adapted from it)|Zlib|https://github.com/madler/zlib/tree/develop/contrib/puff|dist/puff.LICENSE"
  "dr_mp3 and dr_flac (the decoders for .mp3 and .flac songs; dr_mp3 is based on minimp3, CC0)|MIT-0, chosen of the two the text offers|https://github.com/mackron/dr_libs|thirdparty/audio_decoders/dr_libs.LICENSE"
  "stb_vorbis (the decoder for .ogg songs)|MIT, chosen of the two the text offers|https://github.com/nothings/stb|thirdparty/audio_decoders/stb.LICENSE"
  "MAME chd.cpp / huffman.cpp / chdcodec.cpp (the music import's CHD reading is adapted from them)|BSD-3-Clause|https://github.com/mamedev/mame|dist/MAME-chd.LICENSE"
)
# ===================== END OF PER-GAME BLOCK =================================

SDK="${SDK:-thirdparty/rexglue-sdk}"
[ -f "$SDK/LICENSE" ] || { echo "ERROR: no SDK licence at $SDK/LICENSE (set SDK=<path>; did you clone with --recurse-submodules?)" >&2; exit 1; }
for f in ${REQUIRED_FILES[@]+"${REQUIRED_FILES[@]}"}; do
  [ -f "$f" ] || { echo "ERROR: $f is missing (is its submodule checked out?)" >&2; exit 1; }
done

# component | licence | upstream | path to licence text (relative to $SDK,
# falling back to repo-relative for components vendored by this repo itself)
COMPONENTS=("ReXGlue SDK ($SDK_PARTS; incl. Xenia-derived portions)|BSD-3-Clause|https://github.com/rexglue/rexglue-sdk|LICENSE")
COMPONENTS+=(${COMPONENTS_AFTER_SDK[@]+"${COMPONENTS_AFTER_SDK[@]}"})
COMPONENTS+=(
  "FFmpeg (libavcodec, libavutil -- LGPL build, CONFIG_GPL=0)|LGPL-2.1-or-later|https://ffmpeg.org|thirdparty/FFmpeg/COPYING.LGPLv2.1"
  "libmspack|LGPL-2.1|https://www.cabextract.org.uk/libmspack/|thirdparty/libmspack/libmspack/COPYING.LIB"
  "SDL3|Zlib|https://www.libsdl.org|thirdparty/sdl3/LICENSE.txt"
  "yuv2rgb (inside SDL3)|BSD-3-Clause|https://github.com/descampsa/yuv2rgb|thirdparty/sdl3/src/video/yuv2rgb/LICENSE"
  "Dear ImGui|MIT|https://github.com/ocornut/imgui|thirdparty/imgui/LICENSE.txt"
)
if [ "$USE_TRACY" = 1 ]; then
  COMPONENTS+=("Tracy Profiler (TracyClient)|BSD-3-Clause|https://github.com/wolfpld/tracy|thirdparty/tracy/LICENSE")
fi
COMPONENTS+=(
  "fmt|MIT|https://github.com/fmtlib/fmt|thirdparty/fmt/LICENSE"
  "spdlog|MIT|https://github.com/gabime/spdlog|thirdparty/spdlog/LICENSE"
  "toml++|MIT|https://github.com/marzer/tomlplusplus|thirdparty/tomlplusplus/LICENSE"
  "CLI11|BSD-3-Clause|https://github.com/CLIUtils/CLI11|thirdparty/cli11/LICENSE"
  "inja|MIT|https://github.com/pantor/inja|thirdparty/inja/LICENSE"
  "utfcpp|BSL-1.0|https://github.com/nemtrif/utfcpp|thirdparty/utfcpp/LICENSE"
  "o1heap|MIT|https://github.com/pavel-kirienko/o1heap|thirdparty/o1heap/LICENSE"
  "aes_128|MIT|https://github.com/kokke/tiny-AES-c|thirdparty/aes_128/LICENSE"
  "xxHash|BSD-2-Clause|https://github.com/Cyan4973/xxHash|thirdparty/xxHash/LICENSE"
  "simde|MIT|https://github.com/simd-everywhere/simde|thirdparty/simde/COPYING"
  "SPIRV-Headers|MIT/Khronos|https://github.com/KhronosGroup/SPIRV-Headers|thirdparty/spirv-headers/LICENSE"
  "SPIRV-Tools|Apache-2.0|https://github.com/KhronosGroup/SPIRV-Tools|thirdparty/spirv-tools/LICENSE"
  "glslang|multiple (see text)|https://github.com/KhronosGroup/glslang|thirdparty/glslang/LICENSE.txt"
  "Vulkan-Headers|Apache-2.0/MIT|https://github.com/KhronosGroup/Vulkan-Headers|thirdparty/vulkan-headers/LICENSE.md"
  "Vulkan Memory Allocator|MIT|https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator|thirdparty/vulkan-memory-allocator/LICENSE.txt"
  "volk|MIT|https://github.com/zeux/volk|thirdparty/volk/LICENSE.md"
  "DES implementation|see text|(vendored in the SDK)|thirdparty/crypto/des/LICENSE"
)
COMPONENTS+=(${COMPONENTS_AT_END[@]+"${COMPONENTS_AT_END[@]}"})

# Components linked by the SDK whose licence text stands in a source file, not in a
# file of its own: taken from there word for word.
# component | licence | upstream | file (relative to $SDK) | first line | last line
# (first line: the first one that holds this text; last line: the first one from there
# on that holds that text; plain text, no patterns)
FROM_SOURCE=(
  "picosha2 (SHA-256)|MIT|https://github.com/okdshin/PicoSHA2|thirdparty/picosha2/picosha2.h|The MIT License (MIT)|THE SOFTWARE."
  "stb_image (pictures)|MIT or public domain|https://github.com/nothings/stb|thirdparty/stb/stb_image.h|This software is available under 2 licenses|WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE."
  "TinySHA1 (SHA-1)|see text|https://github.com/mohaps/TinySHA1|thirdparty/crypto/TinySHA1.hpp|TinySHA1 - a header only implementation|Modified for use by Xenia"
  "SHA-256 by Stephan Brumme|zlib (named, no text)|http://create.stephan-brumme.com|thirdparty/crypto/sha256.cpp|Copyright (c) 2014,2015 Stephan Brumme|Licensed under zlib license when acquired."
  "Parts of the shader description, by Rob Clark (freedreno)|MIT|https://github.com/freedreno/freedreno|include/rex/graphics/format/ucode.h|Copyright (c) 2012 Rob Clark|SOFTWARE."
  "rijndael-alg-fst (AES)|public domain|(vendored in the SDK)|thirdparty/crypto/rijndael-alg-fst.c|rijndael-alg-fst.c|EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."
  "RenderDoc's interface, renderdoc_app.h (RenderDoc is not included)|MIT|https://github.com/baldurk/renderdoc|thirdparty/renderdoc/renderdoc_app.h|The MIT License (MIT)|THE SOFTWARE."
  "VIXL (one function, telling loads from stores on ARM)|BSD-3-Clause|https://github.com/Linaro/vixl|src/core/exception_handler.cpp|Copyright 2015, VIXL authors|EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."
)

# Components whose files carry no licence text. Named rather than guessed at: quoting a
# licence text this tree does not contain would be worse than admitting the gap.
UNRESOLVED=(
  "DirectXShaderCompiler interface headers, dxcapi.h and DxbcConverter.h (declarations only): \"distributed under the University of Illinois Open Source License. See LICENSE.TXT for details\"; that file is not beside them"
  "disruptorplus (a queue, headers only): no copyright line and no licence in its files"
  "pe_image.h (the layout of Windows program files): \"Copyright (c) Microsoft Corporation. All rights reserved.\" and no licence"
  "SHA-256 by Stephan Brumme: its file names the licence (zlib) and does not hold its text; what it says is below"
)

# The SDK's thirdparty/disasm is GNU binutils code under the GPL. The recompiler tool (src/codegen, src/rexglue) uses it; a
# game must never link it. So: whoever else names it, its headers or the recompiler's library in a build file or a source
# stops this script. (The stage scripts look for its code in the finished program as well.)
gpl="$({
  grep -rnwE '(rexcodegen|disasm)|rex::codegen' --include=CMakeLists.txt --include='*.cmake' "$SDK/src" "$SDK/cmake" "$SDK/CMakeLists.txt" \
      CMakeLists.txt | grep -vE "^$SDK/(src/(codegen|rexglue)/|cmake/(embed_templates|rexglue_install)\.cmake:)|:[0-9]+:[[:space:]]*#"
  grep -rnE '#[[:space:]]*include[[:space:]]*[<"](.*/)?(dis-asm|ppc-inst|ppc)\.h[>"]' "$SDK/src" "$SDK/include" src |
    grep -vE "^$SDK/src/(codegen|rexglue)/"
} || true)"
if [ -n "$gpl" ]; then
  echo "ERROR: GPL code (GNU binutils' PowerPC disassembler, $SDK/thirdparty/disasm) may get into the program:" >&2
  printf '%s\n' "$gpl" >&2
  exit 1
fi

emit() {
  local title="THIRD-PARTY NOTICES -- $GAME_NAME (recompiled)" rule
  rule="$(printf '%*s' "$TITLE_RULE_LEN" '' | tr ' ' '=')"
  echo "$title"
  echo "$rule"
  echo
  echo "This build of the port links the third-party components listed below. Their"
  echo "licences are reproduced in full, as those licences require when the software"
  echo "is distributed in binary form."
  echo
  echo "This file covers third-party code ONLY. It says nothing about the game:"
  echo "$GAME_NAME and all of its code, data, audio and artwork belong to $GAME_OWNER."
  echo "See $PORT_TERMS in the source repository for the port's own terms"
  echo "and their limits."
  echo
  echo "LGPL-2.1 NOTICE AND WRITTEN OFFER"
  echo "---------------------------------"
  echo "FFmpeg (libavcodec, libavutil) and libmspack are licensed under the LGPL,"
  echo "version 2.1, and are linked statically into the ReXGlue runtime shipped here."
  echo "You are entitled to the complete corresponding source for those libraries, and"
  echo "to the object code needed to relink the runtime against a modified version of"
  echo "them. Both are obtainable from this port's source repository:"
  echo
  echo "    $REPO_URL"
  echo
  echo "The exact SDK this runtime was built from is the thirdparty/rexglue-sdk"
  echo "submodule (the springah/rexglue-sdk fork), at the commit this repository"
  echo "records for this build -- a tagged SDK version plus fixes -- with FFmpeg and"
  echo "libmspack as its thirdparty/FFmpeg and thirdparty/libmspack submodules and the"
  echo "build files used to produce the runtime. If you cannot obtain them there, open"
  echo "an issue in that repository -- or, if you cannot reach the repository, ask the"
  echo "person who gave you this copy (the port's maintainer, GitHub user springah) --"
  echo "and they will be provided."
  echo
  echo "COMPONENTS"
  echo "----------"
  for entry in "${COMPONENTS[@]}"; do
    IFS='|' read -r name lic url _path <<<"$entry"
    printf '  %-66s %-22s %s\n' "$name" "$lic" "$url"
  done
  for entry in "${FROM_SOURCE[@]}"; do
    IFS='|' read -r name lic url _path _first _last <<<"$entry"
    printf '  %-66s %-22s %s\n' "$name" "$lic" "$url"
  done
  echo
  echo "  Compiled in, but no licence text comes with their files, so that none is"
  echo "  reproduced below; what the files do say:"
  for u in "${UNRESOLVED[@]}"; do echo "    - $u"; done
  echo
  echo "  On macOS the bundle also ships MoltenVK (Apache-2.0), copied from Homebrew."
  echo "  Its licence is placed beside this file as MoltenVK-LICENSE.txt when the"
  echo "  macOS bundle is staged."
  echo
  echo "  The Steam Deck / Linux AppImage built in the Ubuntu 22.04 userland also"
  echo "  ships LLVM's C++ runtime (libc++, libc++abi, libunwind; Apache-2.0 with"
  echo "  LLVM exceptions). Its licence is placed beside this file as"
  echo "  LLVM-runtime-LICENSE.txt when the AppImage is staged."
  echo

  local missing=0
  for entry in "${COMPONENTS[@]}"; do
    IFS='|' read -r name lic url path <<<"$entry"
    echo
    echo "==============================================================================="
    echo "$name"
    echo "$lic -- $url"
    echo "==============================================================================="
    echo
    if [ -f "$SDK/$path" ]; then
      cat "$SDK/$path"
    elif [ -f "$path" ]; then
      cat "$path"
    else
      echo "  [licence text not found at $path -- see $url]"
      missing=$((missing + 1))
    fi
    echo
  done
  for entry in "${FROM_SOURCE[@]}"; do
    IFS='|' read -r name lic url path first last <<<"$entry"
    echo
    echo "==============================================================================="
    echo "$name"
    echo "$lic -- $url"
    echo "As it stands in the SDK's $path:"
    echo "==============================================================================="
    echo
    # index(), not a pattern: the texts are looked for as they are. Both must be there.
    if ! FIRST="$first" LAST="$last" awk '
        !on && index($0, ENVIRON["FIRST"]) { on = 1 }
        on { print }
        on && index($0, ENVIRON["LAST"]) { done = 1; exit }
        END { exit done ? 0 : 1 }' "$SDK/$path"; then
      echo "ERROR: $SDK/$path no longer holds the licence text looked for ($name)" >&2
      missing=$((missing + 1))
    fi
    echo
  done
  if [ "$missing" -gt 0 ]; then
    echo "ERROR: $missing licence text(s) were missing; the output is incomplete." >&2
    return 1
  fi
}

# Some vendored licence files are CRLF; ship one line ending.
emit | tr -d '\r'
