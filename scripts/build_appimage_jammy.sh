#!/bin/bash
# Builds the Steam Deck / Linux AppImage inside an Ubuntu 22.04 ("jammy")
# userland, so the file starts on glibc 2.35 and newer (PORTS.md, "The Linux
# AppImage for older systems"). Run it in WSL (or any x64 Linux with bwrap and
# unprivileged user namespaces); no admin rights, nothing installed on the system.
#
#   build_appimage_jammy.sh <git ref> <version>    the whole release build
#   build_appimage_jammy.sh enter [command...]     a shell (or one command) in the userland
#
# Everything lives in one folder, J (default ~/dt-jammy):
#   J/root   the Ubuntu 22.04.5 base system plus the build packages (about 1.7 GB)
#   J/src/daytona_recomp   a git clone of SRC (default /mnt/d/projects/daytona_recomp)
#   J/work   scratch: logs, tools, test data folders; J/out: the finished files
#
# Steps: (1) set up the userland once (ubuntu-base from cdimage.ubuntu.com;
# clang-20 + libc++ from apt.llvm.org, cmake from apt.kitware.com, the rest
# from archive.ubuntu.com); (2) clone SRC at <git ref> with its submodules taken
# from SRC's own submodule folders (no network) and copy SRC/generated/ (not in
# git); (3) configure + build the linux-amd64-release preset against LLVM's
# libc++ from a clean build folder; (4) stage with scripts/stage_appimage.sh
# inside the userland (it also stages libc++.so.1, libc++abi.so.1 and
# libunwind.so.1); (5) refuse if any ELF in the AppImage needs a glibc newer
# than 2.35 or any libstdc++ (GLIBCXX) version; (6) with TEST=1, run the game
# unattended (DT_AUTOPILOT) inside the userland and on the host.
#
# Variables:
#   SRC=<checkout>        where to clone from (default /mnt/d/projects/daytona_recomp)
#   LOCAL_CHANGES=1       also carry SRC's uncommitted changes (tracked diffs and
#                         new untracked files, top repo and submodules) into the clone: a rehearsal, named -TEST
#   REHEARSAL=1           for stage_appimage.sh: stage all the same, and say so in the file's name (never for a release)
#   KEEP_BUILD=1          reuse the clone's build folder (faster; not for a release)
#   APPIMAGETOOL, RUNTIME_FILE   as for stage_appimage.sh (defaults: the WSL paths
#                         ~/tools/appimagetool/appimagetool-x86_64.AppImage, ~/dt120/runtime-x86_64)
#   TEST=1                test runs afterwards; game data from GAME_DATA
#                         (default ~/dt1112/daytona_recomp/extracted), TEST_SECONDS (default 120)
#   JOBS=<n>              build jobs (default 10)
#   PORTS_MENU=<repo>     the ports_menu library's git repository, only for a ref from before it was a
#                         submodule (default: the public one, over the network). PORTS_MENU_REF=<commit>
#                         (default: the one below) goes into thirdparty/ports_menu.
#   USERLAND=<folder>     an Ubuntu 22.04 userland that is already set up, used read-only (default:
#                         J/root, set up when missing), for a second J beside the release one
#   NAME_TAG=<text>       a test file: "-<text>" goes into the finished file's name in J/out
#   J=<folder>            the one folder (default ~/dt-jammy)
set -euo pipefail
NAME_TAG="${NAME_TAG:-${LOCAL_CHANGES:+TEST}}"   # with changes that no commit holds it is never named like a release
NAME_TAG="${NAME_TAG:-${REHEARSAL:+REHEARSAL-DO-NOT-UPLOAD}}"

J="${J:-$HOME/dt-jammy}"
SRC="${SRC:-/mnt/d/projects/daytona_recomp}"
GAME_DATA="${GAME_DATA:-$HOME/dt1112/daytona_recomp/extracted}"
PORTS_MENU="${PORTS_MENU:-https://github.com/springah/ports_menu.git}"
PORTS_MENU_REF="${PORTS_MENU_REF:-168cbf4}"
root="${USERLAND:-$J/root}"
MAX_GLIBC=2.35
clone="$J/src/daytona_recomp"
say() { printf '\n== %s\n' "$*"; }
die() { printf 'REFUSED: %s\n' "$*" >&2; exit 1; }
retry() { local i; for i in 1 2 3 4 5; do "$@" && return 0; echo "   (try $i failed: $1 ...)" >&2; sleep 5; done; return 1; }

# --- enter the userland: bwrap, fake root (only my own id mapped, as 0) -----
enter() {
  mkdir -p "$J/src" "$J/work"
  local args=(
    "$([ -n "${USERLAND:-}" ] && echo --ro-bind || echo --bind)" "$root" /
    --dev /dev --proc /proc --tmpfs /tmp
    --unshare-user --uid 0 --gid 0 --unshare-pid --die-with-parent
    --ro-bind "$(readlink -f /etc/resolv.conf)" /etc/resolv.conf
    --bind "$J/src" /src --bind "$J/work" /work
    --clearenv
    --setenv HOME /root --setenv TERM "${TERM:-xterm}" --setenv LANG C.UTF-8
    --setenv PATH /usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
    # The build asks git for the commit (scripts/write_commit.cmake), and git may call the clone somebody else's in here.
    --setenv GIT_CONFIG_COUNT 1 --setenv GIT_CONFIG_KEY_0 safe.directory --setenv GIT_CONFIG_VALUE_0 '*'
    --setenv REHEARSAL "${REHEARSAL:-${LOCAL_CHANGES:+1}}"
  )
  # The display (WSLg: X11 socket + /mnt/wslg; on plain Linux the X11 socket) for test runs.
  [ -d /tmp/.X11-unix ] && args+=(--ro-bind /tmp/.X11-unix /tmp/.X11-unix)
  [ -d /mnt/wslg ] && args+=(--bind /mnt/wslg /mnt/wslg
    --setenv XDG_RUNTIME_DIR /mnt/wslg/runtime-dir --setenv PULSE_SERVER unix:/mnt/wslg/PulseServer)
  [ -n "${DISPLAY:-}" ] && args+=(--setenv DISPLAY "$DISPLAY")
  [ -n "${WAYLAND_DISPLAY:-}" ] && args+=(--setenv WAYLAND_DISPLAY "$WAYLAND_DISPLAY")
  [ -d "$GAME_DATA" ] && args+=(--ro-bind "$GAME_DATA" /gamedata)
  if [ $# -eq 0 ]; then bwrap "${args[@]}" /bin/bash -l
  else bwrap "${args[@]}" /bin/bash -lc "$*"; fi
}

if [ "${1:-}" = enter ]; then shift; enter "$@"; exit $?; fi
ref="${1:?usage: build_appimage_jammy.sh <git ref> <version>   |   build_appimage_jammy.sh enter [command]}"
version="${2:?usage: build_appimage_jammy.sh <git ref> <version>}"
command -v bwrap >/dev/null || die "bwrap is needed (package bubblewrap)"
mkdir -p "$J/dl" "$root" "$J/work/tools" "$J/out"

# --- 1. the userland --------------------------------------------------------
say "1. Ubuntu 22.04 userland in $root"
if [ -n "${USERLAND:-}" ]; then
  [ -x "$root/usr/bin/clang++-20" ] || die "$root is not a finished userland (run the script once without USERLAND)"
else
if [ ! -x "$J/root/bin/bash" ]; then
  B=https://cdimage.ubuntu.com/ubuntu-base/releases/22.04/release
  T=ubuntu-base-22.04.5-base-amd64.tar.gz
  (cd "$J/dl" && retry curl -fsSLO "$B/$T" && retry curl -fsSLO "$B/SHA256SUMS" &&
    grep " \*\?$T\$" SHA256SUMS | sha256sum -c)
  tar xzf "$J/dl/$T" -C "$J/root" --exclude='dev/*'
fi
# apt's download sandbox user (_apt) cannot exist in a namespace with one id.
echo 'APT::Sandbox::User "root";' > "$J/root/etc/apt/apt.conf.d/99nosandbox"
printf '%s\n' 'path-exclude=/usr/share/man/*' 'path-exclude=/usr/share/doc/*' \
  'path-include=/usr/share/doc/*/copyright' > "$J/root/etc/dpkg/dpkg.cfg.d/01nodoc"
if [ ! -x "$J/root/usr/bin/clang++-20" ] || [ -n "${REFRESH_USERLAND:-}" ]; then
  A='DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends'
  retry enter "apt-get update"
  retry enter "$A install ca-certificates curl gnupg"
  enter 'set -e; install -d -m 755 /etc/apt/keyrings
    for i in 1 2 3 4 5; do curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key -o /tmp/llvm.asc && break; sleep 5; done
    for i in 1 2 3 4 5; do curl -fsSL https://apt.kitware.com/keys/kitware-archive-latest.asc -o /tmp/kitware.asc && break; sleep 5; done
    gpg --dearmor < /tmp/llvm.asc > /etc/apt/keyrings/llvm.gpg
    gpg --dearmor < /tmp/kitware.asc > /etc/apt/keyrings/kitware.gpg
    echo "deb [signed-by=/etc/apt/keyrings/llvm.gpg] http://apt.llvm.org/jammy/ llvm-toolchain-jammy-20 main" > /etc/apt/sources.list.d/llvm.list
    echo "deb [signed-by=/etc/apt/keyrings/kitware.gpg] https://apt.kitware.com/ubuntu/ jammy main" > /etc/apt/sources.list.d/kitware.list'
  retry enter "apt-get update"
  # --no-install-recommends matters: packages whose set-up needs other user ids
  # (dbus and friends) fail in a one-id namespace.
  retry enter "$A install clang-20 lld-20 llvm-20 libc++-20-dev libc++abi-20-dev libunwind-20-dev \
    cmake ninja-build pkg-config git python3 file binutils make rsync \
    libx11-dev libx11-xcb-dev libxcb1-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev \
    libxss-dev libxfixes-dev libxtst-dev libxinerama-dev libxkbcommon-dev \
    libwayland-dev libwayland-bin wayland-protocols libdecor-0-dev libegl-dev libgles-dev libdrm-dev libgbm-dev \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libusb-1.0-0-dev libvulkan-dev \
    mesa-vulkan-drivers vulkan-tools libvulkan1"
  enter "dpkg --audit"
fi
fi
enter "clang++-20 --version | head -1; cmake --version | head -1; ldd --version | head -1" | sed 's/^/   /'

# --- 2. the clone -----------------------------------------------------------
say "2. clone $SRC at $ref -> $clone"
G=(git -c safe.directory='*' -c protocol.file.allow=always)
if [ ! -d "$clone/.git" ]; then
  mkdir -p "$(dirname "$clone")"
  "${G[@]}" clone -q --no-checkout "$SRC" "$clone"
fi
"${G[@]}" -C "$clone" fetch -q --tags origin
"${G[@]}" -C "$clone" checkout -q -f --detach "$ref" 2>/dev/null ||
  "${G[@]}" -C "$clone" checkout -q -f --detach "origin/$ref"
"${G[@]}" -C "$clone" clean -fdxq -e generated/ -e out/
# init_subs <dir in the clone> <same dir in SRC>: submodules from SRC's own folders.
init_subs() {
  local d="$1" s="$2" l name path lines
  [ -f "$d/.gitmodules" ] || return 0
  mapfile -t lines < <("${G[@]}" -C "$d" config -f .gitmodules --get-regexp '^submodule\..*\.path$' || true)
  for l in "${lines[@]}"; do
    name="${l%% *}"; path="${l#* }"; name="${name#submodule.}"; name="${name%.path}"
    [ -e "$s/$path/.git" ] || die "submodule $path is not checked out in $s"
    "${G[@]}" -C "$d" config "submodule.$name.url" "$s/$path"
    # An earlier ref may have left plain files here (ports_menu before it was a submodule): git does not clone into those.
    if [ -d "$d/$path" ] && [ ! -e "$d/$path/.git" ]; then rm -rf "${d:?}/$path"; fi
    "${G[@]}" -C "$d" submodule update -q --init --force -- "$path" </dev/null
    "${G[@]}" -C "$d/$path" clean -fdxq -e out/
    init_subs "$d/$path" "$s/$path"
  done
}
init_subs "$clone" "$SRC"
off="$("${G[@]}" -C "$clone" submodule status --recursive | grep -vc '^ ' || true)"
[ "$off" = 0 ] || die "$off submodules are not at the recorded commit"
# The menu library, for a ref that needs it and does not record it as a submodule yet. (Plain files, no .git of its own.)
if grep -q DAYTONA_PORTS_MENU_DIR "$clone/CMakeLists.txt" && [ ! -f "$clone/thirdparty/ports_menu/CMakeLists.txt" ]; then
  menu="$(mktemp -d)"
  "${G[@]}" clone -q --no-checkout "$PORTS_MENU" "$menu" || die "$ref needs the ports_menu library, and $PORTS_MENU cannot be cloned"
  mkdir -p "$clone/thirdparty/ports_menu"
  "${G[@]}" -C "$menu" archive "$PORTS_MENU_REF" | tar -x -C "$clone/thirdparty/ports_menu"
  echo "   ports_menu at $("${G[@]}" -C "$menu" rev-parse --short "$PORTS_MENU_REF^{commit}"), from $PORTS_MENU"
  rm -rf "$menu"
fi
if [ -n "${LOCAL_CHANGES:-}" ]; then
  mapfile -t subs < <("${G[@]}" -C "$clone" submodule foreach --quiet --recursive 'echo "$displaypath"')
  for p in . "${subs[@]}"; do
    # (autocrlf=true: Windows working trees have CRLF where git stores LF)
    d="$("${G[@]}" -c core.autocrlf=true -c core.safecrlf=false -C "$SRC/$p" diff --ignore-submodules=all HEAD -- . 2>/dev/null || true)"
    if [ -n "$d" ]; then
      printf '%s\n' "$d" | "${G[@]}" -c core.autocrlf=false -C "$clone/$p" apply --whitespace=nowarn -
      echo "   uncommitted changes applied: $p"
    fi
    while IFS= read -r f; do
      [ -n "$f" ] || continue
      mkdir -p "$(dirname "$clone/$p/$f")"; cp -p "$SRC/$p/$f" "$clone/$p/$f"
      case "$f" in *.sh|*/AppRun|AppRun) sed -i 's/\r$//' "$clone/$p/$f" ;; esac
      echo "   new file copied: $p/$f"
    done < <("${G[@]}" -C "$SRC/$p" ls-files --others --exclude-standard -- . | grep -v '^generated/' || true)
  done
fi
# The recompiled game code is not in git.
rsync -a --delete "$SRC/generated/" "$clone/generated/"
echo "   clone at $("${G[@]}" -C "$clone" rev-parse --short HEAD), $("${G[@]}" -C "$clone" submodule status --recursive | wc -l) submodules, generated/ $(du -sh "$clone/generated" | cut -f1)"
grep -q "project(daytona VERSION $version " "$clone/CMakeLists.txt" || die "$ref is not at version $version (CMakeLists.txt)"

# --- 3. configure + build against LLVM's libc++ ------------------------------
say "3. build (clang-20, libc++, -march=x86-64-v3)"
if [ -z "${KEEP_BUILD:-}" ]; then
  rm -rf "$clone/out/build/linux-amd64-release" "$clone/thirdparty/rexglue-sdk/out/linux-amd64"
fi
enter "set -e; cd /src/daytona_recomp
  cmake --preset linux-amd64-release -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 \
    -DREXGLUE_BUILD_TESTS=OFF '-DCMAKE_CXX_FLAGS=-march=x86-64-v3 -stdlib=libc++' \
    -DCMAKE_EXE_LINKER_FLAGS=-stdlib=libc++ -DCMAKE_SHARED_LINKER_FLAGS=-stdlib=libc++ > /work/configure.log 2>&1 ||
    { tail -30 /work/configure.log; exit 1; }
  cmake --build out/build/linux-amd64-release --target daytona -j ${JOBS:-10} > /work/build.log 2>&1 ||
    { grep -E ' error:|undefined' /work/build.log | head -30; exit 1; }
  tail -1 /work/build.log"

# --- 4. stage ---------------------------------------------------------------
say "4. stage the AppImage"
cp -u "${APPIMAGETOOL:-$HOME/tools/appimagetool/appimagetool-x86_64.AppImage}" "$J/work/tools/appimagetool-x86_64.AppImage"
cp -u "${RUNTIME_FILE:-$HOME/dt120/runtime-x86_64}" "$J/work/tools/runtime-x86_64"
name="Daytona-USA-Deck-v$version-x86_64.AppImage"
rehearsed="Daytona-USA-Deck-v$version-REHEARSAL-DO-NOT-UPLOAD-x86_64.AppImage"   # with REHEARSAL or LOCAL_CHANGES (an older ref has no such name)
rm -f "$clone/out/release/$name" "$clone/out/release/$rehearsed"
enter "cd /src/daytona_recomp && APPIMAGETOOL=/work/tools/appimagetool-x86_64.AppImage \
  RUNTIME_FILE=/work/tools/runtime-x86_64 bash scripts/stage_appimage.sh $version"
[ ! -f "$clone/out/release/$rehearsed" ] || name="$rehearsed"
final="Daytona-USA-Deck-v$version${NAME_TAG:+-$NAME_TAG}-x86_64.AppImage"
cp "$clone/out/release/$name" "$J/out/$final"
( cd "$J/out" && sha256sum "$final" > "$final.sha256" )
# The commit it came from (an older ref writes none). Not for upload.
rm -f "$J/out/${final%.AppImage}.commit.txt"
[ ! -f "$clone/out/release/${name%.AppImage}.commit.txt" ] ||
  sed "1s/.*/$final/" "$clone/out/release/${name%.AppImage}.commit.txt" > "$J/out/${final%.AppImage}.commit.txt"

# --- 5. what the file asks of the system ------------------------------------
say "5. check every ELF in the AppImage (glibc <= $MAX_GLIBC, no libstdc++)"
enter "set -e; rm -rf /tmp/x && mkdir /tmp/x && cd /tmp/x && /src/daytona_recomp/out/release/$name --appimage-extract >/dev/null
  worst=0; bad=0
  for f in \$(find squashfs-root -type f); do
    head -c4 \$f | grep -q ELF || continue
    v=\$(objdump -T \$f | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -1)
    c=\$(objdump -T \$f | grep -oE '(GLIBCXX|CXXABI)_[0-9.]+' | sort -uV | tail -1)
    printf '   %-22s glibc %-5s %s\n' \$(basename \$f) \"\${v:-none}\" \"\${c:+C++ \$c (libstdc++!)}\"
    [ -z \"\$c\" ] || bad=1
    [ -z \"\$v\" ] || [ \"\$(printf '%s\n' \$v $MAX_GLIBC | sort -V | tail -1)\" = $MAX_GLIBC ] || bad=1
    readelf -d \$f | grep -q 'NEEDED.*libstdc++' && bad=1
    LD_LIBRARY_PATH=squashfs-root/usr/bin ldd \$f | grep 'not found' && bad=1
  done
  [ \$bad = 0 ] || { echo 'REFUSED: an ELF needs more than glibc $MAX_GLIBC, libstdc++, or a library jammy lacks'; exit 1; }
  # libgcc_s before LLVM's libunwind among the program's libraries, or a game thread that
  # ends is unwound by the two mixed and spins for good (see CMakeLists.txt, libgcc_s first).
  need=\$(readelf -d squashfs-root/usr/bin/daytona | grep NEEDED)
  g=\$(echo \"\$need\" | grep -n libgcc_s | head -1 | cut -d: -f1)
  u=\$(echo \"\$need\" | grep -n libunwind | head -1 | cut -d: -f1)
  [ -n \"\$g\" ] && { [ -z \"\$u\" ] || [ \$g -lt \$u ]; } ||
    { echo 'REFUSED: daytona does not load libgcc_s before libunwind'; exit 1; }
  echo '   daytona loads libgcc_s before libunwind'
  echo '   every ELF: glibc <= $MAX_GLIBC, no libstdc++, ldd resolves everything in Ubuntu 22.04'"

# --- 6. optional test runs --------------------------------------------------
if [ -n "${TEST:-}" ]; then
  secs="${TEST_SECONDS:-120}"
  verdict() { # verdict <data folder>
    local log; log="$(ls -t "$1"/logs/* 2>/dev/null | head -1)"
    [ -n "$log" ] || { echo "   NO LOG"; return 1; }
    echo "   log: $(basename "$log"), [error]/[critical] lines: $(grep -ciE '\[(error|critical)\]' "$log")"
    grep -m1 -o 'Vulkan device ready -- "[^"]*"' "$log" | sed 's/^/   /' || true
    grep -m1 -o 'swapchain ready.*' "$log" | sed 's/^/   /' || echo "   NO swapchain ready line"
    grep -m1 -o 'autopilot: driving from.*' "$log" | sed 's/^/   race reached: /' || echo "   race NOT reached"
  }
  runner='APPIMAGE_EXTRACT_AND_RUN=1 DT_AUTOPILOT=1 DT_QUIT_AFTER='"$secs"' timeout -k 10 '"$((secs + 90))"
  say "6a. test run inside Ubuntu 22.04 (${secs}s)"
  rm -rf "$J/work/test-jammy"
  enter "$runner /src/daytona_recomp/out/release/$name --game_data_root=/gamedata --data_root=/work/test-jammy > /dev/null 2>&1; echo \"   exit code \$?\"" || true
  verdict "$J/work/test-jammy" || true
  say "6b. test run on this system ($(ldd --version | head -1))"
  rm -rf "$J/work/test-host"
  env APPIMAGE_EXTRACT_AND_RUN=1 DT_AUTOPILOT=1 DT_QUIT_AFTER="$secs" timeout -k 10 $((secs + 90)) \
    "$J/out/$final" --game_data_root="$GAME_DATA" --data_root="$J/work/test-host" > /dev/null 2>&1 &&
    echo "   exit code 0" || echo "   exit code $?"
  verdict "$J/work/test-host" || true
fi

say "done"
ls -l "$J/out/$final" | awk '{print "   " $5 " bytes  " $9}'
sed 's/^/   sha256 /' "$J/out/$final.sha256"
