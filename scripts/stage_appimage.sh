#!/bin/bash
# Stages the Steam Deck / Linux build as one AppImage (PORTS.md, "Releases").
#
#   scripts/stage_appimage.sh <version> [build-dir] [out-dir]
#
#   <version>    must equal project(daytona VERSION ...) and the stamp in the binary
#   build-dir    default out/build/linux-amd64-release
#   out-dir      default out/release
#
# Stages only a commit: it refuses a checkout with changes and a program built from anything else, and writes the commit
# into <file>.commit.txt. REHEARSAL=1 goes on all the same, never for a release.
#
# Needs appimagetool: set APPIMAGETOOL to its path (the tool is itself an
# AppImage; it is run with --appimage-extract-and-run, so FUSE is not needed
# on the build machine). RUNTIME_FILE, if set, is the AppImage runtime to use
# instead of the one appimagetool downloads. SDK_LIB, if set, is the folder
# holding librexruntime.so and libTracyClient.so (default: the SDK submodule's
# out/linux-amd64).
#
# The file is named <Game>-Deck-v<version>-x86_64.AppImage: RecompLauncher picks a
# release's file for the player's system from the words in its name ("Deck", "x86_64"
# and the .AppImage ending are enough). No "Linux" in it: the AppImage catalogue asks
# for that (up to v1.2.6 the name ended in -Linux-x64.AppImage).
#
# Which C library the file needs is decided by where it was built: a build in
# the Ubuntu 22.04 userland (scripts/build_appimage_jammy.sh, PORTS.md) needs
# glibc 2.35 or newer; a build on a newer system needs that system's glibc.
# A build against LLVM's libc++ (the jammy build) needs libc++.so.1 and its
# helpers: they are staged into usr/bin/ beside the game, so the player's own
# C++ library does not matter.
#
# Run on Linux (WSL counts), never from Windows: the mode bits have to survive.
# What goes in is this list and nothing else; no game data, ever.
set -euo pipefail

version="${1:?usage: stage_appimage.sh <version> [build-dir] [out-dir]}"
repo="$(cd "$(dirname "$0")/.." && pwd)"
build="${2:-$repo/out/build/linux-amd64-release}"
out="${3:-$repo/out/release}"
sdk_lib="${SDK_LIB:-$repo/thirdparty/rexglue-sdk/out/linux-amd64}"
tool="${APPIMAGETOOL:?set APPIMAGETOOL to the path of appimagetool-x86_64.AppImage}"
name="Daytona-USA-Deck-v$version-x86_64"

say() { printf '== %s\n' "$*"; }
die() { printf 'REFUSED: %s\n' "$*" >&2; exit 1; }

say "the checkout"
# What is staged has to be a commit, so that the release tag can go on it. REHEARSAL=1 goes on all the same (never for a
# release); the file's name says so then.
tree_state() {
  git -C "$repo" rev-parse HEAD && git -C "$repo" status --porcelain &&
    { git -C "$repo" submodule status --recursive | grep -v '^ ' || true; }
}
commit="$(git -C "$repo" rev-parse --verify HEAD 2>&1)" ||
  die "git does not say which commit $repo is at, and the file has to be traced to one: $commit"
before="$(tree_state)" || die "git status failed in $repo"
changes="$(printf '%s\n' "$before" | tail -n +2)"
if [ -n "$changes" ] && [ -z "${REHEARSAL:-}" ]; then
  die "the checkout is not what commit ${commit:0:7} holds (REHEARSAL=1 stages it all the same, never for a release):
$changes"
fi
[ -z "${REHEARSAL:-}" ] || name="Daytona-USA-Deck-v$version-REHEARSAL-DO-NOT-UPLOAD-x86_64"
echo "   commit $commit$([ -z "$changes" ] || echo '; REHEARSAL, not that commit')"

say "version"
grep -q "project(daytona VERSION $version " "$repo/CMakeLists.txt" ||
  die "CMakeLists.txt is not at version $version"
for f in daytona librexgpu-plume.so; do
  [ -f "$build/$f" ] || die "$build/$f is missing: build the linux-amd64-release preset first"
done
for f in librexruntime.so libTracyClient.so; do
  [ -f "$sdk_lib/$f" ] || die "$sdk_lib/$f is missing"
done
stamp="$(strings "$build/daytona" | grep -m1 -o 'Daytona USA v[0-9][0-9.]*' || true)"
[ "$stamp" = "Daytona USA v$version" ] || die "the binary says '$stamp', not 'Daytona USA v$version'"
[ -f "$build/CMakeCache.txt" ] || die "$build has no CMakeCache.txt: it is not a CMake build folder"
# An optimised build without assertions, as in stage_release.ps1: asked of the build folder, and an assertion's text looked for
# in the binary, which may be older. The text is looked up in the source too: once it is worded differently there, not finding it
# in the binary would say nothing. (The release recipe starts from an empty build folder; this is for every other way here.)
type="$(sed -n 's/^CMAKE_BUILD_TYPE:[A-Z]*=//p' "$build/CMakeCache.txt" | tr -d '\r')"
[ "$type" = Release ] || die "$build is a '$type' build, not Release"
for o in CMAKE_C_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELEASE; do
  flags="$(sed -n "s/^$o:[A-Z]*=//p" "$build/CMakeCache.txt" | tr -d '\r')"
  level="$(printf '%s\n' $flags | grep '^-O' | tail -1 || true)"   # the last one counts
  case "$level" in -O2 | -O3) ;; *) level="" ;; esac
  case " $flags " in *' -DNDEBUG '*) ;; *) level="" ;; esac
  [ -n "$level" ] || die "$build has $o='$flags', not an optimised build without assertions (-O3 -DNDEBUG): delete that folder and build again"
done
assert_text='bufferStructuredView->structureByteStride > 0'
assert_file=thirdparty/plume/plume_vulkan.cpp
grep -qF "assert($assert_text)" "$repo/$assert_file" ||
  die "$assert_file no longer holds assert($assert_text): choose another assertion of a file that is in the program (this script)"
if grep -qaF -- "$assert_text" "$build/daytona"; then
  die "the binary was built with assertions on (no NDEBUG): delete $build and build again"
fi
# The scripted checks' hooks (BUILDING.md): asked of the build folder and looked for in the binary, which may be older.
hooks="$(sed -n 's/^RECOMP_TEST_HOOKS:[A-Z]*=//p' "$build/CMakeCache.txt" | tr -d '\r')"
case "$hooks" in
  '' | OFF | FALSE | NO | N | 0) ;;
  *) die "$build has RECOMP_TEST_HOOKS=$hooks: a build for the scripted checks (configure with it OFF and rebuild)" ;;
esac
if grep -qa DT_TEST_NO_RESIZE "$build/daytona"; then
  die "the binary holds the scripted checks' hooks: configure with -DRECOMP_TEST_HOOKS=OFF and rebuild it"
fi
# The SDK's emulated GPU, for developers (BUILDING.md): the same two questions, the text looked up in the source as well.
emulated="$(sed -n 's/^DT_EMULATED_GPU:[A-Z]*=//p' "$build/CMakeCache.txt" | tr -d '\r')"
case "$emulated" in
  '' | OFF | FALSE | NO | N | 0) ;;
  *) die "$build has DT_EMULATED_GPU=$emulated: a developer's build with the SDK's emulated GPU, a release has the native renderer only (configure with it OFF and rebuild)" ;;
esac
emulated_text='rendering through Xenos emulation; the native '
grep -qF "$emulated_text" "$repo/src/main.cpp" ||
  die "src/main.cpp no longer holds '$emulated_text': choose another text that only a build with DT_EMULATED_GPU has (this script)"
if grep -qaF "$emulated_text" "$build/daytona"; then
  die "the binary was built with the SDK's emulated GPU: configure with -DDT_EMULATED_GPU=OFF and rebuild it"
fi
# Opcode names of the SDK's GPL disassembler (thirdparty/disasm, for its recompiler tool only), as in stage_release.ps1.
for f in "$build/daytona" "$build/librexgpu-plume.so" "$sdk_lib/librexruntime.so"; do
  if grep -qaF -e 'bdnzflrl+' -e evmhogsmiaa -e nmacchwso. -e addme64o "$f"; then
    die "$f holds GNU binutils' PowerPC disassembler, which is under the GPL: find out what links the SDK's thirdparty/disasm"
  fi
done
# The commit the build wrote into the program (scripts/write_commit.cmake) has to be the one staged.
from="$(grep -aoE -m1 'daytona built from commit ([0-9a-f]+|unknown)(\+changed)?\.' "$build/daytona" | head -1 || true)"
other=""
if [ -z "$from" ]; then other="the program does not say which commit it was built from"
elif [ "$from" != "daytona built from commit $commit." ]; then other="the program says '$from', the checkout is at $commit"
fi
if [ -n "$other" ]; then
  [ -n "${REHEARSAL:-}" ] || die "$other: build it again"
  echo "   REHEARSAL: $other"
else
  echo "   the program was built from that commit"
fi
# The SDK version a component was built against, without the platform and build-type tail.
sdk_of() { strings "$1" | grep -m1 -o 'rexglue-v[0-9.]*\(-dev\.[0-9A-Za-z]*\)\{0,1\}' || true; }
sdk_stamp="$(sdk_of "$sdk_lib/librexruntime.so")"
echo "   daytona says '$stamp'; the runtime is $sdk_stamp"
# A tree without git metadata cannot name its SDK ("unknown"): fine for a test, not for a release.
case "$sdk_stamp" in
  *unknown*) [ -n "${ALLOW_UNSTAMPED:-}" ] || die "the runtime has no SDK version ($sdk_stamp): build from a git clone, or set ALLOW_UNSTAMPED=1 for a test" ;;
esac

say "stage a fresh AppDir"
mkdir -p "$out"
work="$(mktemp -d "$out/.appimage-stage.XXXXXX")"
trap 'rm -rf "$work"' EXIT
app="$work/$name.AppDir"
mkdir -p "$app/usr/bin" "$app/usr/share/doc/daytona"
install -m 755 "$build/daytona" "$build/librexgpu-plume.so" \
  "$sdk_lib/librexruntime.so" "$sdk_lib/libTracyClient.so" "$app/usr/bin/"
# A build against LLVM's libc++ (the Ubuntu 22.04 build) needs its C++ runtime,
# which few systems have: stage the files the build machine resolves, next to
# the game (AppRun puts usr/bin/ first on the library path). A libstdc++ build
# needs none of them and stages nothing here.
for lib in libc++.so.1 libc++abi.so.1 libunwind.so.1; do
  p="$(LD_LIBRARY_PATH="$app/usr/bin" ldd "$app/usr/bin/"* 2>/dev/null |
    awk -v l="$lib" '$1 == l && $3 ~ /^\// && !p { p = $3 } END { if (p) print p }' || true)"
  [ -n "$p" ] || continue
  install -m 755 "$(readlink -f "$p")" "$app/usr/bin/$lib"
  echo "   staged $lib from $(readlink -f "$p")"
  install -m 644 "$repo/dist/LLVM-runtime-LICENSE.txt" "$app/usr/share/doc/daytona/LLVM-runtime-LICENSE.txt"
done
install -m 755 "$repo/dist/AppRun" "$app/AppRun"
install -m 644 "$repo/dist/daytona.desktop" "$app/daytona.desktop"
install -m 644 "$repo/dist/RUN.appimage.txt" "$app/usr/share/doc/daytona/RUN.txt"
install -m 644 "$repo/THIRD-PARTY-NOTICES.txt" "$app/usr/share/doc/daytona/THIRD-PARTY-NOTICES.txt"
# The runtime appimagetool puts in front of the file has its own licence.
install -m 644 "$repo/dist/AppImage-runtime-LICENSE.txt" "$app/usr/share/doc/daytona/AppImage-runtime-LICENSE.txt"
# RecompLauncher reads this from the top of the AppImage's own file tree.
install -m 644 "$repo/recomplauncher.json" "$app/recomplauncher.json"
sed -i "s/vX\.Y\.Z/v$version/g" "$app/usr/share/doc/daytona/RUN.txt"
# The icon: the largest picture in src/daytona.ico, which stores them as PNG.
python3 - "$repo/src/daytona.ico" "$app/daytona.png" <<'PY'
import struct, sys
data = open(sys.argv[1], 'rb').read()
count = struct.unpack_from('<HHH', data, 0)[2]
best = None
for i in range(count):
    w, h, _, _, _, _, size, off = struct.unpack_from('<BBBBHHII', data, 6 + 16 * i)
    w = w or 256
    if data[off:off + 8] == b'\x89PNG\r\n\x1a\n' and (best is None or w > best[0]):
        best = (w, data[off:off + size])
if best is None:
    sys.exit('no PNG picture in the .ico')
open(sys.argv[2], 'wb').write(best[1])
print('   icon %dx%d' % (best[0], best[0]))
PY
ln -s daytona.png "$app/.DirIcon"

say "check the staged tree"
( cd "$app" && find . -type f -o -type l | sort ) | sed 's/^/   /'
if find "$app" -iname '*.xex' -o -iname '*.xgs' -o -iname '*.xwb' | grep -q .; then
  die "game data in the staged tree"
fi
# No build-machine folder in anything that ships (PORTS.md rule 6).
for needle in "$HOME/" "$repo" "/mnt/c/Users" "/mnt/d/"; do
  if grep -rlF -- "$needle" "$app" >/dev/null 2>&1; then
    grep -rlF -- "$needle" "$app" | sed 's/^/   path found in: /'
    die "a build-machine path ($needle) is recorded in a staged file"
  fi
done
for f in "$app/usr/bin/"*; do
  s="$(sdk_of "$f")"
  [ -z "$s" ] || [ "$s" = "$sdk_stamp" ] || die "$(basename "$f") was built against $s, the runtime is $sdk_stamp"
done
missing="$(LD_LIBRARY_PATH="$app/usr/bin" ldd "$app/usr/bin/daytona" | grep -i 'not found' || true)"
[ -z "$missing" ] || die "libraries not found: $missing"
echo "   no game data, no build-machine path, one SDK stamp, every library resolves"

say "make the AppImage"
target="$out/$name.AppImage"
rm -f "$target" "$target.sha256" "$out/$name.commit.txt"
args=(--appimage-extract-and-run --no-appstream)
[ -z "${RUNTIME_FILE:-}" ] || args+=(--runtime-file "$RUNTIME_FILE")
ARCH=x86_64 "$tool" "${args[@]}" "$app" "$target" > "$work/appimagetool.log" 2>&1 ||
  { tail -20 "$work/appimagetool.log"; die "appimagetool failed"; }
chmod 755 "$target"
( cd "$out" && sha256sum "$name.AppImage" > "$name.AppImage.sha256" )
# Which commit it was, for the tag; not for upload.
if [ "$(tree_state)" != "$before" ]; then
  rm -f "$target" "$target.sha256"
  die "the checkout changed while it was staged: start again"
fi
{
  echo "$name.AppImage"
  echo "sha256 $(cut -d' ' -f1 "$target.sha256")"
  echo "commit $commit"
  git -C "$repo" submodule status | sed 's/^/submodule /'
  if [ -n "${REHEARSAL:-}" ]; then
    printf '\nREHEARSAL, NOT FOR A RELEASE.\n'
    [ -z "$changes" ] || printf 'Not that commit:\n%s\n' "$changes"
    [ -z "$other" ] || printf '%s\n' "$other"
  fi
} > "$out/$name.commit.txt"

say "done"
ls -l "$target" | awk '{print "   " $5 " bytes  " $9}'
sed 's/^/   sha256 /' "$out/$name.AppImage.sha256"
echo "   the commit it came from: $out/$name.commit.txt"
