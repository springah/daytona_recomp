<#
.SYNOPSIS
    Stages the public Windows zip of Daytona USA (recompiled) from the release build, checks it
    against the shipping rules, and boots it.

.DESCRIPTION
    Input: the win-amd64-release build tree (daytona.exe: one executable, the SDK runtime and
    the native renderer are linked into it).
    Output, under -OutDir (default out\release\, git-ignored):
      <bundle>-v<Version>\       the staged folder
      <bundle>-v<Version>.zip    one root folder, forward slashes, text files CRLF
      <bundle>-v<Version>.zip.sha256
      <bundle>-v<Version>.commit.txt   the commit and submodules it was staged from (not for upload):
                                 the release tag goes on that commit

    The bundle holds: daytona.exe, daytona.ini (the repo's), RUN.txt (dist\RUN.release.txt), THIRD-PARTY-NOTICES.txt, extract_game.bat + extract_game.py, recomplauncher.json, assets\PUT_GAME_FILES_HERE.txt.
    Nothing else goes in: no game data (assets\, extracted\, generated\, dlc\,
    packages), no log, no cache, no DLL.

    It refuses unless everything in the checkout is committed and every submodule is at its
    recorded commit, and the exe was built from that commit (-Rehearsal goes on all the same); -Version matches project() in CMakeLists.txt, the build
    tree's CMakeCache.txt and the version stamped into the exe; the build tree is
    a Release build (optimised, no assertions: asked of its options and of the exe) of this checkout against the pinned SDK and ports_menu
    submodules, without RECOMP_TEST_HOOKS and without DT_EMULATED_GPU (asked of its options and of the exe); the exe is not running; THIRD-PARTY-NOTICES.txt is what
    scripts\gen_third_party_notices.sh writes now; the staged tree is exactly the allow-list; no user folder (or, for
    the binaries, the build folder) of this machine is recorded in anything that
    ships; and every DLL the staged binaries import is staged or part of Windows.
    It then re-reads the zip and boots the unzipped copy (no game data inside):
    alive and responding after -BootSeconds, window title carries the version,
    no [error]/[critical] line in the log.

    The same script, apart from the PER-GAME BLOCK below, stages the sibling
    ports that ship a Windows zip this way.

    It makes no release, tag or upload; attaching the zip is a separate step.

.PARAMETER Version
    The version to name the zip after: the one in CMakeLists.txt, optionally with
    a suffix (1.2.3-rc1).

.PARAMETER BuildDir
    The build tree, relative to the repo root unless rooted.

.PARAMETER OutDir
    Where the stage folder, zip and .sha256 go. Must be git-ignored.

.PARAMETER BootGameData
    A game data folder (holds default.xex) for the boot check; it is read, never
    copied into the bundle. Default: the repo's data folder (see $DataRoot).

.PARAMETER BootSeconds
    How long the boot check lets the game run before it judges it. Default 40.

.PARAMETER SkipBoot
    Do not boot the staged copy (no game data on this machine).

.PARAMETER AllowBuildPaths
    Do not refuse when the binaries record the build folder (a build without
    -ffile-prefix-map). User folders are refused regardless.

.PARAMETER Rehearsal
    Not for a release: stage although the checkout has changes that are not committed, or a
    submodule is not at its recorded commit, or the exe was built from something else. The
    .commit.txt says so and names them, and the zip and its folder are called
    "Daytona USA PC REHEARSAL DO NOT UPLOAD".

.EXAMPLE
    .\scripts\stage_release.ps1 1.1.10
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)][string]$Version,
    [string]$BuildDir = 'out\build\win-amd64-release',
    [string]$OutDir = 'out\release',
    [string]$BootGameData = '',
    [int]$BootSeconds = 40,
    [switch]$SkipBoot,
    [switch]$AllowBuildPaths,
    [switch]$Rehearsal
)

# ===================== PER-GAME BLOCK (the only part that differs) ===========

$GameId      = 'daytona'                     # project(<id> VERSION ...), <id>.ini
$GameExe     = 'daytona.exe'
$GameName    = 'Daytona USA'                 # the placeholder text in assets\
$BundleName  = 'Daytona-USA-PC'              # <BundleName>-v<Version>\ and .zip, as the releases are named
$RehearsalName = 'Daytona USA PC'            # -Rehearsal: "<this> REHEARSAL DO NOT UPLOAD", which no updater looks for
$SilentVar   = 'DT_NOAUDIO'                  # environment variable that keeps the game silent
$TitleStamp  = 'Daytona USA v'              # window-title stamp compiled into the exe, before the version
$DataRoot    = 'extracted'                   # --game_data_root for the boot check, relative to the repo root
$LogPrefix   = 'daytona_'                    # logs\<prefix>NNN.log next to the exe
# From the build tree, in this order. This is the whole list of binaries.
$BuildFiles  = @('daytona.exe')
# DLLs of that list the runtime loads by name (no import table names them).
$PluginDlls  = @()
# $GameId.ini: a repo file ('' = the one the staged exe writes on its first start).
$IniFromRepo = 'daytona.ini'
# Other files, repo path -> name in the bundle (all converted to CRLF).
$RepoFiles   = [ordered]@{
    'dist\RUN.release.txt'    = 'RUN.txt'
    'extract_game.bat'        = 'extract_game.bat'
    'scripts\extract_game.py' = 'extract_game.py'
    'recomplauncher.json'     = 'recomplauncher.json'
}
# Opcode names of the SDK's GPL disassembler (thirdparty/disasm, for its recompiler tool only) that must not be in the exe.
$GplNames    = @('bdnzflrl+', 'evmhogsmiaa', 'nmacchwso.', 'addme64o')
# An assertion's text, UTF-16 in an exe that was built without NDEBUG, and the source file it stands in.
$AssertText  = 'bufferStructuredView->structureByteStride > 0'
$AssertFile  = 'thirdparty\plume\plume_d3d12.cpp'
# A log line that only a build with the SDK's emulated GPU has (DT_EMULATED_GPU), and the source file it stands in.
$EmulatedText = 'rendering through Xenos emulation; the native '
$EmulatedFile = 'src\main.cpp'
$Placeholder = $true                       # assets\PUT_GAME_FILES_HERE.txt (the folder stays empty)
# ===================== END OF PER-GAME BLOCK =================================
#
# Everything below the END marker is shared by the ports that stage a Windows zip
# with this script and is byte-identical in each of them;
# everything above it (from line 1: the help text and parameters, which PowerShell
# wants first, then the PER-GAME BLOCK) is the one place a game differs. Change
# this part in every repo, or not at all.
# The per-game block provides: $GameId, $GameExe, $GameName, $BundleName,
# $RehearsalName, $SilentVar, $TitleStamp, $DataRoot, $LogPrefix, $BuildFiles, $PluginDlls, $RepoFiles,
# $IniFromRepo, $GplNames, $AssertText, $AssertFile, $EmulatedText, $EmulatedFile, $Placeholder.

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot

# A Unix tool set that puts itself FIRST on the PATH (devkitPro's installer
# does) hides Windows' own cmd and git from this script: its folders go to the
# end of this process's PATH. Same function as in build.ps1.
function Move-UnixToolsLast {
    $parts = @($env:Path -split ';' | Where-Object { $_ })
    $unix = @($parts | Where-Object {
        $_ -match '(?i)\\(msys2|msys64|msys32|cygwin|cygwin64)\\usr\\bin\\?$' -or $_ -match '(?i)\\devkitPro\\'
    })
    if ($unix.Count -eq 0) { return }
    $env:Path = (@($parts | Where-Object { $unix -notcontains $_ }) + $unix) -join ';'
}
Move-UnixToolsLast

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (-not ('StageUtil' -as [type])) {
    Add-Type -Language CSharp -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;

public static class StageUtil
{
    static uint U32(byte[] b, int o) { return BitConverter.ToUInt32(b, o); }
    static ushort U16(byte[] b, int o) { return BitConverter.ToUInt16(b, o); }

    static int RvaToOffset(byte[] b, int secTab, int nsec, uint rva)
    {
        for (int i = 0; i < nsec; i++)
        {
            int s = secTab + i * 40;
            uint vsize = U32(b, s + 8), va = U32(b, s + 12), raw = U32(b, s + 16), ptr = U32(b, s + 20);
            uint span = Math.Max(vsize, raw);
            if (rva >= va && rva < va + span) return (int)(rva - va + ptr);
        }
        throw new Exception("RVA " + rva + " is in no section");
    }

    static string CStr(byte[] b, int o)
    {
        int e = o;
        while (e < b.Length && b[e] != 0) e++;
        return System.Text.Encoding.ASCII.GetString(b, o, e - o);
    }

    // The DLL names a PE file imports (import table + delay-load table).
    public static string[] Imports(string path)
    {
        byte[] b = File.ReadAllBytes(path);
        if (b.Length < 0x40 || b[0] != 'M' || b[1] != 'Z') throw new Exception("not a PE file: " + path);
        int pe = (int)U32(b, 0x3C);
        if (U32(b, pe) != 0x4550) throw new Exception("no PE signature: " + path);
        int nsec = U16(b, pe + 6);
        int optSize = U16(b, pe + 20);
        int opt = pe + 24;
        int dd = U16(b, opt) == 0x20b ? opt + 112 : opt + 96;
        int secTab = opt + optSize;
        var names = new List<string>();
        uint imp = U32(b, dd + 1 * 8);
        if (imp != 0)
        {
            for (int p = RvaToOffset(b, secTab, nsec, imp); ; p += 20)
            {
                uint n = U32(b, p + 12);
                if (n == 0) break;
                names.Add(CStr(b, RvaToOffset(b, secTab, nsec, n)));
            }
        }
        uint del = U32(b, dd + 13 * 8);
        if (del != 0)
        {
            for (int p = RvaToOffset(b, secTab, nsec, del); ; p += 32)
            {
                uint n = U32(b, p + 4);
                if (n == 0) break;
                names.Add(CStr(b, RvaToOffset(b, secTab, nsec, n)));
            }
        }
        return names.ToArray();
    }

    // LF -> CRLF (a CRLF stays one CRLF), byte for byte: no encoding is assumed.
    public static byte[] Crlf(byte[] b)
    {
        var ms = new MemoryStream(b.Length + b.Length / 16 + 16);
        for (int i = 0; i < b.Length; i++)
        {
            if (b[i] == 10 && (i == 0 || b[i - 1] != 13)) ms.WriteByte(13);
            ms.WriteByte(b[i]);
        }
        return ms.ToArray();
    }

    // True when the file holds a line feed that no carriage return precedes.
    public static bool HasBareLf(byte[] b)
    {
        for (int i = 0; i < b.Length; i++)
            if (b[i] == 10 && (i == 0 || b[i - 1] != 13)) return true;
        return false;
    }
}
'@
}

# ---------------------------------------------------------------- helpers ---

function Step([string]$m) { Write-Host "== $m" -ForegroundColor Cyan }
function Info([string]$m) { Write-Host "   $m" }
function Fail([string]$m) { throw "REFUSED: $m" }

function Resolve-Under([string]$p) {
    if (-not [System.IO.Path]::IsPathRooted($p)) { $p = Join-Path $Root $p }
    return [System.IO.Path]::GetFullPath($p)
}
function Slash([string]$p) { return ($p -replace '\\', '/').TrimEnd('/') }
function Latin1([byte[]]$b) { return [System.Text.Encoding]::GetEncoding(28591).GetString($b) }

function Get-CacheValue([string]$cache, [string]$name) {
    $m = [regex]::Match($cache, '(?m)^' + [regex]::Escape($name) + ':[A-Z]+=(.*?)\r?$')
    if ($m.Success) { return $m.Groups[1].Value }
    return $null
}

# Processes called <name> that run from inside this checkout (the build tree or a
# stage). A same-named program elsewhere is not ours: gh.exe is also the GitHub CLI.
function Get-OwnProcesses([string]$exeName) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($exeName)
    $found = @()
    foreach ($p in @(Get-Process -Name $name -ErrorAction SilentlyContinue)) {
        $path = $null
        try { $path = $p.Path } catch { }
        if ($path -and (Slash $path).StartsWith((Slash $Root) + '/', [System.StringComparison]::OrdinalIgnoreCase)) { $found += $p }
    }
    return $found
}

# Text that ships in the Windows zip is CRLF (cmd.exe label lookup, Notepad).
function Copy-AsCrlf([string]$src, [string]$dst) {
    $b = [System.IO.File]::ReadAllBytes($src)
    if ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB -and $b[2] -eq 0xBF) { Fail "$src starts with a UTF-8 byte order mark" }
    [System.IO.File]::WriteAllBytes($dst, [StageUtil]::Crlf($b))
}

# Both of these must hold a user folder of whoever built the binaries: none.
$UserPathRx = New-Object System.Text.RegularExpressions.Regex('[A-Za-z]:[\\/]+Users[\\/]|/Users/[^/\s]+/|/home/[^/\s]+/', 'IgnoreCase')
function Find-UserPath([byte[]]$b) {
    $hit = $UserPathRx.Match((Latin1 $b))
    if ($hit.Success) { return $hit.Value }
    # UTF-16LE strings, at both byte alignments
    $even = $b.Length - ($b.Length % 2)
    $hit = $UserPathRx.Match([System.Text.Encoding]::Unicode.GetString($b, 0, $even))
    if ($hit.Success) { return $hit.Value }
    if ($b.Length -gt 1) {
        $odd = ($b.Length - 1) - (($b.Length - 1) % 2)
        $hit = $UserPathRx.Match([System.Text.Encoding]::Unicode.GetString($b, 1, $odd))
        if ($hit.Success) { return $hit.Value }
    }
    return $null
}
function Find-RootPath([byte[]]$b) {
    $rx = New-Object System.Text.RegularExpressions.Regex(([regex]::Escape((Slash $Root)) -replace '/', '[\\/]+'), 'IgnoreCase')
    $hit = $rx.Match((Latin1 $b))
    if ($hit.Success) { return $hit.Value }
    $even = $b.Length - ($b.Length % 2)
    $hit = $rx.Match([System.Text.Encoding]::Unicode.GetString($b, 0, $even))
    if ($hit.Success) { return $hit.Value }
    return $null
}

# Nobody may be watching while the game is started here: no sound, and no message box that stays on the screen.
function Set-Quiet {
    $was = @{ Silent = [Environment]::GetEnvironmentVariable($SilentVar); Boxes = $env:RECOMP_NO_BOXES }
    [Environment]::SetEnvironmentVariable($SilentVar, '1'); $env:RECOMP_NO_BOXES = '1'
    return $was
}
function Reset-Quiet($was) {
    [Environment]::SetEnvironmentVariable($SilentVar, $was.Silent); $env:RECOMP_NO_BOXES = $was.Boxes
}

# The commit of the checkout, its submodules, and what differs from it: files that are not committed, a submodule at
# another commit or with changes of its own. (Files that git ignores do not count.)
function Get-TreeState {
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Fail 'git is needed to say which commit this is staged from' }
    $id = [string](& git -C $Root rev-parse HEAD)
    if ($LASTEXITCODE -ne 0 -or -not $id) { Fail "$Root is not a git checkout: the bundle could not be traced to a commit" }
    $subs = @(& git -C $Root submodule status)
    if ($LASTEXITCODE -ne 0) { Fail 'git submodule status failed' }
    $changes = @(& git -C $Root status --porcelain)
    if ($LASTEXITCODE -ne 0) { Fail 'git status failed' }
    $changes += @($subs | Where-Object { -not $_.StartsWith(' ') } | ForEach-Object { "submodule not at its recorded commit: $_" })
    return @{ Id = $id; Subs = $subs; Changes = $changes }
}

# ------------------------------------------------------------ the checks ----

try {
    $startedAt = Get-Date
    $Build = Resolve-Under $BuildDir
    $Out = Resolve-Under $OutDir
    $Name = if ($Rehearsal) { "$RehearsalName REHEARSAL DO NOT UPLOAD" } else { "$BundleName-v$Version" }
    $Stage = Join-Path $Out $Name
    $Zip = Join-Path $Out "$Name.zip"
    $ProbeDir = Join-Path $Out '_probe'
    $BootDir = Join-Path $Out '_boot'
    $ScratchDir = Join-Path $Out '_userdata'
    $CommitFile = Join-Path $Out "$Name.commit.txt"

    # --- the checkout: what is staged has to be a commit, so that the tag can go on it ---
    Step 'the checkout'
    $tree = Get-TreeState
    if ($tree.Changes.Count -gt 0 -and -not $Rehearsal) {
        Fail "the checkout is not what commit $($tree.Id.Substring(0, 7)) holds: $($tree.Changes -join '; '). Commit it or put it back (-Rehearsal stages it all the same, never for a release)"
    }
    Info "commit $($tree.Id)$(if ($tree.Changes.Count) { "; REHEARSAL, not that commit: $($tree.Changes -join '; ')" } else { ', nothing uncommitted, every submodule at its recorded commit' })"

    # --- the version: command line == CMakeLists.txt == build tree == exe ------
    Step 'version'
    if ($Version -notmatch '^[0-9]+(\.[0-9]+)+(-[0-9A-Za-z.]+)?$') { Fail "version '$Version' is not X.Y.Z or X.Y.Z-suffix" }
    $cml = [System.IO.File]::ReadAllText((Join-Path $Root 'CMakeLists.txt'))
    $m = [regex]::Match($cml, '(?m)^\s*project\(\s*' + [regex]::Escape($GameId) + '\s+VERSION\s+([0-9][0-9.]*)')
    if (-not $m.Success) { Fail "cannot read project($GameId VERSION ...) from $Root\CMakeLists.txt" }
    $TreeVer = $m.Groups[1].Value
    if ($Version -ne $TreeVer -and -not $Version.StartsWith("$TreeVer-")) {
        Fail "asked for $Version, but CMakeLists.txt says $TreeVer"
    }
    Info "CMakeLists.txt project($GameId VERSION $TreeVer)"

    $exe = Join-Path $Build $GameExe
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { Fail "no $exe (build the win-amd64-release preset first)" }
    $cachePath = Join-Path $Build 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cachePath -PathType Leaf)) { Fail "no ${cachePath}: $Build is not a CMake build tree" }
    $cache = [System.IO.File]::ReadAllText($cachePath)

    # --- the build tree: a release build of THIS checkout ----------------------
    $bt = Get-CacheValue $cache 'CMAKE_BUILD_TYPE'
    if ($bt -ne 'Release') { Fail "$Build is a '$bt' build, not Release" }
    # The name alone says little: a configure that failed half-way can leave these options empty, and the build then
    # "works", unoptimised and with every assertion on.
    foreach ($o in 'CMAKE_C_FLAGS_RELEASE', 'CMAKE_CXX_FLAGS_RELEASE') {
        $flags = Get-CacheValue $cache $o
        $words = @("$flags" -split '\s+')
        $level = @($words | Where-Object { $_ -match '^[-/]O' }) | Select-Object -Last 1    # the last one counts
        if ($level -notmatch '^[-/]O[23]$' -or $words -notcontains '-DNDEBUG') {
            Fail "$Build has ${o}='$flags', not an optimised build without assertions (-O3 -DNDEBUG): delete that folder and build again with build.ps1"
        }
    }
    $home_ = Get-CacheValue $cache 'CMAKE_HOME_DIRECTORY'
    if (-not $home_ -or (Slash $home_) -ne (Slash $Root)) { Fail "$Build was configured for '$home_', not for $Root" }
    $cacheVer = Get-CacheValue $cache 'CMAKE_PROJECT_VERSION'
    if ($cacheVer -ne $TreeVer) { Fail "$Build was configured at version '$cacheVer', the tree is ${TreeVer}: reconfigure and rebuild" }
    $sdkDir = Get-CacheValue $cache 'REXSDK_DIR'
    if (-not $sdkDir -or (Slash $sdkDir) -ne ((Slash $Root) + '/thirdparty/rexglue-sdk')) {
        Fail "$Build builds against '$sdkDir', not the pinned thirdparty/rexglue-sdk submodule (reconfigure without -DREXSDK_DIR)"
    }
    $menuDir = Get-CacheValue $cache 'DAYTONA_PORTS_MENU_DIR'
    if (-not $menuDir -or (Slash $menuDir) -ne ((Slash $Root) + '/thirdparty/ports_menu')) {
        Fail "$Build builds against '$menuDir', not the pinned thirdparty/ports_menu submodule (reconfigure without -DDAYTONA_PORTS_MENU_DIR)"
    }
    # The scripted checks' hooks: asked here, and looked for in the exe below, which may be older than the cache.
    $hooks = Get-CacheValue $cache 'RECOMP_TEST_HOOKS'
    if ($hooks -and $hooks -notin 'OFF', 'FALSE', 'NO', 'N', '0') { Fail "$Build has RECOMP_TEST_HOOKS=${hooks}: that is a build for the scripted checks (configure with -DRECOMP_TEST_HOOKS=OFF and rebuild it)" }
    # The SDK's emulated GPU, for developers: the same two questions.
    $emulated = Get-CacheValue $cache 'DT_EMULATED_GPU'
    if ($emulated -and $emulated -notin 'OFF', 'FALSE', 'NO', 'N', '0') { Fail "$Build has DT_EMULATED_GPU=${emulated}: that is a developer's build with the SDK's emulated GPU in it, a release has the native renderer only (configure with -DDT_EMULATED_GPU=OFF and rebuild it)" }
    Info "build tree: Release, configured at $cacheVer for this checkout, SDK and ports_menu = the submodules"

    # --- the exe: the version it was built with --------------------------------
    $exeBytes = [System.IO.File]::ReadAllBytes($exe)
    $exeText = Latin1 $exeBytes
    if ($exeText.Contains('DT_TEST_NO_RESIZE')) { Fail "$GameExe holds the scripted checks' hooks: configure with -DRECOMP_TEST_HOOKS=OFF and rebuild it" }
    # (Looked up in the source as well, like the assertion below.)
    $emulatedPath = Join-Path $Root $EmulatedFile
    if (-not (Test-Path -LiteralPath $emulatedPath -PathType Leaf) -or -not [System.IO.File]::ReadAllText($emulatedPath).Contains($EmulatedText)) {
        Fail "$EmulatedFile no longer holds '$EmulatedText': choose another text that only a build with DT_EMULATED_GPU has (`$EmulatedText and `$EmulatedFile in the per-game block)"
    }
    if ($exeText.Contains($EmulatedText)) { Fail "$GameExe has the SDK's emulated GPU in it: configure with -DDT_EMULATED_GPU=OFF and rebuild it" }
    # The exe may be older than the options above: the text of an assertion is in it only when it was built without NDEBUG.
    # (Looked up in the source as well: once it is worded differently there, not finding it in the exe would say nothing.)
    $assertPath = Join-Path $Root $AssertFile
    if (-not (Test-Path -LiteralPath $assertPath -PathType Leaf) -or -not [System.IO.File]::ReadAllText($assertPath).Contains("assert($AssertText)")) {
        Fail "$AssertFile no longer holds assert($AssertText): choose another assertion of a file that is in $GameExe (`$AssertText and `$AssertFile in the per-game block)"
    }
    if ($exeText.Contains(($AssertText.ToCharArray() -join "`0"))) { Fail "$GameExe was built with assertions on (no NDEBUG): delete $Build and build again with build.ps1" }
    $gpl = @($GplNames | Where-Object { $exeText.Contains($_) })
    if ($gpl.Count -gt 0) { Fail "$GameExe holds GNU binutils' PowerPC disassembler ($($gpl -join ', ')), which is under the GPL: find out what links the SDK's thirdparty/disasm" }
    $stamps = @([regex]::Matches($exeText, [regex]::Escape($TitleStamp) + '([0-9]+(?:\.[0-9]+)+)') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    if ($stamps.Count -ne 1 -or $stamps[0] -ne $TreeVer) {
        Fail "$GameExe carries the title stamp '$($stamps -join ', ')' (looked for '$TitleStamp$TreeVer'): it is stale, rebuild it"
    }
    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
    if ($fvi.ProductVersion -ne $TreeVer) { Fail "$GameExe's VERSIONINFO says '$($fvi.ProductVersion)', the tree is ${TreeVer}: rebuild it" }
    Info "$GameExe reports '$TitleStamp$($stamps[0])' (window title) and ProductVersion $($fvi.ProductVersion)"

    # The commit its build wrote into it (scripts\write_commit.cmake) has to be the one staged.
    $from = [regex]::Match($exeText, [regex]::Escape($GameId) + ' built from commit ([0-9a-f]+|unknown)(\+changed)?\.')
    $wrongBuild = ''
    if (-not $from.Success) { $wrongBuild = "$GameExe does not say which commit it was built from" }
    elseif ($from.Groups[1].Value -eq 'unknown') { $wrongBuild = "$GameExe does not know which commit it was built from (git was missing or refused)" }
    elseif ($from.Groups[2].Success) { $wrongBuild = "$GameExe was built from a checkout with changes, at $($from.Groups[1].Value)" }
    elseif ($from.Groups[1].Value -ne $tree.Id) { $wrongBuild = "$GameExe was built from $($from.Groups[1].Value), the checkout is at $($tree.Id)" }
    if ($wrongBuild -and -not $Rehearsal) { Fail "${wrongBuild}: build it again" }
    Info $(if ($wrongBuild) { "REHEARSAL: $wrongBuild" } else { "$GameExe was built from that commit" })

    # --- nothing is running from this checkout ---------------------------------
    $running = @(Get-OwnProcesses $GameExe)
    if ($running.Count -gt 0) { Fail "$GameExe is running from this checkout (pid $(($running | ForEach-Object { $_.Id }) -join ', ')): close it first" }

    # --- every file the bundle takes from the build tree -----------------------
    foreach ($f in $BuildFiles) {
        if (-not (Test-Path -LiteralPath (Join-Path $Build $f) -PathType Leaf)) { Fail "no $Build\$f (build every target)" }
    }
    $sdkExe = [regex]::Match($exeText, 'rexglue-v([0-9][0-9.]*(?:-dev\.g[0-9a-f]+)?)')
    if ($BuildFiles -contains 'rexruntime.dll') {
        $rt = Join-Path $Build 'rexruntime.dll'
        $sdkRt = [regex]::Match((Latin1 ([System.IO.File]::ReadAllBytes($rt))), 'rexglue-v([0-9][0-9.]*(?:-dev\.g[0-9a-f]+)?)')
        if (-not $sdkExe.Success -or -not $sdkRt.Success -or $sdkExe.Groups[1].Value -ne $sdkRt.Groups[1].Value) {
            Fail "$GameExe and rexruntime.dll were built against different SDKs ('$($sdkExe.Groups[1].Value)' vs '$($sdkRt.Groups[1].Value)')"
        }
        Info "SDK stamp in the exe and rexruntime.dll: rexglue-v$($sdkExe.Groups[1].Value)"
    } else {
        # One exe: the runtime is linked into it, so there is no second binary to compare with,
        # and a rexruntime.dll in the build tree means the tree holds the DLL form of the build.
        if (-not $sdkExe.Success) { Fail "$GameExe carries no SDK stamp (rexglue-v...)" }
        if (Test-Path -LiteralPath (Join-Path $Build 'rexruntime.dll')) {
            Fail "$Build holds rexruntime.dll: that is the DLL form of the build, the bundle is one exe (rebuild in a clean tree)"
        }
        Info "SDK stamp in the exe (the runtime is linked into it): rexglue-v$($sdkExe.Groups[1].Value)"
    }
    $gm = [regex]::Match($sdkExe.Groups[1].Value, '-dev\.g([0-9a-f]+)$')
    if ($gm.Success -and (Get-Command git -ErrorAction SilentlyContinue)) {
        $subHead = (& git -C (Join-Path $Root 'thirdparty\rexglue-sdk') rev-parse HEAD)
        if ($LASTEXITCODE -eq 0 -and $subHead -and -not ([string]$subHead).StartsWith($gm.Groups[1].Value)) {
            Fail "the binaries were built from SDK commit $($gm.Groups[1].Value), the submodule is at ${subHead}: rebuild"
        }
        Info "the submodule is at the commit the binaries were built from ($($gm.Groups[1].Value))"
    }

    # --- the output folder must be git-ignored ---------------------------------
    if ((Slash $Out).StartsWith((Slash $Root) + '/', [System.StringComparison]::OrdinalIgnoreCase) -and (Get-Command git -ErrorAction SilentlyContinue)) {
        & git -C $Root check-ignore -q -- (Join-Path $Out 'x.zip')
        if ($LASTEXITCODE -ne 0) { Fail "$Out is not covered by .gitignore: a zip could be committed" }
    }

    # --- daytona.ini: the shipped file must be what the game writes for a new install ---
    # The zip carries the repo's daytona.ini; a folder without one gets the file
    # the game writes itself (WriteDefaultIni in src\main.cpp). They drifted
    # once (two keys and three comments, found 2026-12-17), so the built exe is
    # asked for a new file here and the two are compared line by line.
    if ($IniFromRepo) {
        Step "$IniFromRepo is what the game writes for a new install"
        $fresh = Join-Path ([System.IO.Path]::GetTempPath()) ('dt-fresh-ini-' + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $fresh | Out-Null
        $savedQuit = $env:DT_QUIT_AFTER; $savedDeck = $env:SteamDeck; $quiet = Set-Quiet
        try {
            $env:DT_QUIT_AFTER = '5'; $env:SteamDeck = $null   # a Deck gets other values: not what ships
            $p = Start-Process -FilePath $exe -ArgumentList "--data_root `"$fresh`"" -WorkingDirectory $Build -PassThru
            if (-not $p.WaitForExit(60000)) { $p.Kill(); $p.WaitForExit(5000) | Out-Null }
        } finally {
            $env:DT_QUIT_AFTER = $savedQuit; $env:SteamDeck = $savedDeck; Reset-Quiet $quiet
        }
        $written = Join-Path $fresh 'daytona.ini'
        if (-not (Test-Path -LiteralPath $written)) { Fail "$GameExe wrote no daytona.ini into an empty data folder" }
        $a = @(Get-Content -LiteralPath (Join-Path $Root $IniFromRepo))
        $b = @(Get-Content -LiteralPath $written)
        $diff = @(Compare-Object $a $b -SyncWindow 0)
        Remove-Item -LiteralPath $fresh -Recurse -Force -ErrorAction SilentlyContinue
        if ($a.Count -ne $b.Count -or $diff.Count -ne 0) {
            $first = if ($diff.Count) { "$($diff[0].SideIndicator) $($diff[0].InputObject)" } else { 'the line counts differ' }
            Fail "$IniFromRepo is not what $GameExe writes for a new install ($($diff.Count) lines differ; first: $first). Change one to match the other (src\main.cpp WriteDefaultIni)."
        }
        Info "the same $($a.Count) lines"
    }

    # --- notices: the committed file must be what the generator writes now -----
    Step 'THIRD-PARTY-NOTICES.txt is current'
    $bash = $null
    foreach ($c in "$env:ProgramFiles\Git\bin\bash.exe", "${env:ProgramFiles(x86)}\Git\bin\bash.exe") { if (Test-Path -LiteralPath $c) { $bash = $c; break } }
    if (-not $bash) { Fail 'Git Bash (bash.exe) is needed to check THIRD-PARTY-NOTICES.txt against scripts\gen_third_party_notices.sh' }
    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    $genOut = Join-Path $Out '_notices.tmp'
    Push-Location $Root
    try {
        cmd.exe /c "`"$bash`" scripts/gen_third_party_notices.sh > `"$genOut`""
        if ($LASTEXITCODE -ne 0) { Fail 'gen_third_party_notices.sh failed' }
    } finally { Pop-Location }
    # (Line ends aside: git may write either kind into a checkout.)
    $generated = (Latin1 ([System.IO.File]::ReadAllBytes($genOut))) -replace "`r", ''
    $kept = (Latin1 ([System.IO.File]::ReadAllBytes((Join-Path $Root 'THIRD-PARTY-NOTICES.txt')))) -replace "`r", ''
    if (-not [string]::Equals($generated, $kept, [System.StringComparison]::Ordinal)) {
        Fail 'THIRD-PARTY-NOTICES.txt is not what scripts\gen_third_party_notices.sh writes now (a submodule pin moved?): regenerate and commit it'
    }
    Remove-Item -LiteralPath $genOut -Force
    Info 'identical to a fresh run of the generator'

    # --- stage into a fresh folder ----------------------------------------------
    Step "stage $Stage"
    foreach ($p in @($Stage, $Zip, "$Zip.sha256", $CommitFile, $ProbeDir, $BootDir, $ScratchDir)) {
        if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Recurse -Force }
    }
    New-Item -ItemType Directory -Force -Path $Stage | Out-Null

    $expected = New-Object System.Collections.Generic.List[string]    # relative, forward slashes
    foreach ($f in $BuildFiles) {
        Copy-Item -LiteralPath (Join-Path $Build $f) -Destination (Join-Path $Stage $f)
        $expected.Add($f)
    }

    # the default ini: the repo's, or what the staged exe writes on its first start
    $iniName = "$GameId.ini"
    if ($IniFromRepo) {
        Copy-AsCrlf (Join-Path $Root $IniFromRepo) (Join-Path $Stage $iniName)
        Info "$iniName from the repo ($IniFromRepo)"
    } else {
        New-Item -ItemType Directory -Force -Path $ProbeDir, (Join-Path $ProbeDir 'nodata') | Out-Null
        foreach ($f in $BuildFiles) { Copy-Item -LiteralPath (Join-Path $Build $f) -Destination (Join-Path $ProbeDir $f) }
        $probeIni = Join-Path $ProbeDir $iniName
        $pp = Start-Process -FilePath (Join-Path $ProbeDir $GameExe) -WorkingDirectory $ProbeDir -PassThru `
            -ArgumentList "--game_data_root=`"$ProbeDir\nodata`"", "--user_data_root=`"$ProbeDir\userdata`""
        for ($i = 0; $i -lt 60 -and -not (Test-Path -LiteralPath $probeIni); $i++) { Start-Sleep -Milliseconds 500 }
        Start-Sleep -Seconds 1
        Get-Process -Id $pp.Id -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
        [void]$pp.WaitForExit(15000)
        foreach ($p in @(Get-OwnProcesses $GameExe)) {
            $pth = $null
            try { $pth = $p.Path } catch { }
            if ($pth -and (Slash $pth).StartsWith((Slash $ProbeDir) + '/', [System.StringComparison]::OrdinalIgnoreCase)) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
        }
        if (-not (Test-Path -LiteralPath $probeIni)) { Fail "the exe did not write $iniName on its first start" }
        Copy-AsCrlf $probeIni (Join-Path $Stage $iniName)
        for ($i = 0; $i -lt 20 -and (Test-Path -LiteralPath $ProbeDir); $i++) {
            Remove-Item -LiteralPath $ProbeDir -Recurse -Force -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $ProbeDir) { Start-Sleep -Milliseconds 500 }
        }
        if (Test-Path -LiteralPath $ProbeDir) { Fail "cannot remove $ProbeDir (a process still holds it)" }
        Info "$iniName as the staged exe writes it on its first start"
    }
    $expected.Add($iniName)

    foreach ($k in $RepoFiles.Keys) {
        Copy-AsCrlf (Join-Path $Root $k) (Join-Path $Stage $RepoFiles[$k])
        $expected.Add($RepoFiles[$k])
    }
    Copy-AsCrlf (Join-Path $Root 'THIRD-PARTY-NOTICES.txt') (Join-Path $Stage 'THIRD-PARTY-NOTICES.txt')
    $expected.Add('THIRD-PARTY-NOTICES.txt')

    if ($Placeholder) {
        New-Item -ItemType Directory -Force -Path (Join-Path $Stage 'assets') | Out-Null
        $ph = "Put your $GameName game files here.`n`n" +
              "This folder must hold the extracted contents of your own XBLA content package:`n" +
              "default.xex plus every other file from the package, directly in this folder.`n" +
              "The easiest way is to start daytona.exe one level up: its set-up window asks for`n" +
              "the package and unpacks it here. RUN.txt explains the other ways.`n"
        [System.IO.File]::WriteAllBytes((Join-Path $Stage 'assets\PUT_GAME_FILES_HERE.txt'), [StageUtil]::Crlf([System.Text.Encoding]::ASCII.GetBytes($ph)))
        $expected.Add('assets/PUT_GAME_FILES_HERE.txt')
    }

    # --- the staged tree: exactly the allow-list, nothing of the game ----------
    Step 'check the staged tree'
    $stageFull = (Resolve-Path -LiteralPath $Stage).Path
    $files = @(Get-ChildItem -LiteralPath $Stage -Recurse -File)
    $rel = @($files | ForEach-Object { (Slash $_.FullName).Substring((Slash $stageFull).Length + 1) })
    $extra = @($rel | Where-Object { $expected -notcontains $_ })
    $missing = @($expected | Where-Object { $rel -notcontains $_ })
    if ($extra.Count -gt 0) { Fail "not on the allow-list: $($extra -join ', ')" }
    if ($missing.Count -gt 0) { Fail "missing from the stage: $($missing -join ', ')" }

    $badName = '(^|/)(assets|extracted|generated|dlc|game|logs|cache|shader_work|shader_capture)(/|$)|' +
               '\.(xex|xexp|xpr|xsb|xwb|iso|god|log|bin|stamp|pdb|ilk|exp|lib|obj|dmp|dump|bak|trace)$|pipeline_list|TracyClient'
    foreach ($r in $rel) {
        if ($r -eq 'assets/PUT_GAME_FILES_HERE.txt' -and $Placeholder) { continue }
        if ($r -match $badName) { Fail "game data, a log or a cache in the stage: $r" }
    }
    foreach ($f in $files) {
        if ($f.Extension -in '.exe', '.dll') { continue }
        $head = New-Object byte[] 4
        $fs = [System.IO.File]::OpenRead($f.FullName)
        try { [void]$fs.Read($head, 0, 4) } finally { $fs.Dispose() }
        $magic = [System.Text.Encoding]::ASCII.GetString($head)
        if ($magic -in 'LIVE', 'PIRS', 'CON ', 'XEX2', 'XEX1') { Fail "$($f.Name) starts with '$magic': it looks like an Xbox 360 package or executable" }
    }
    Info "$($rel.Count) files, all on the allow-list; none from assets/, extracted/, generated/, dlc/, no package, log or cache"

    # text: CRLF throughout
    foreach ($f in $files) {
        if ($f.Extension -in '.exe', '.dll') { continue }
        if ([StageUtil]::HasBareLf([System.IO.File]::ReadAllBytes($f.FullName))) { Fail "$($f.Name) has a line end that is not CRLF" }
    }
    Info 'text files are CRLF throughout'

    # no path of the build machine in anything that ships
    foreach ($f in $files) {
        $b = [System.IO.File]::ReadAllBytes($f.FullName)
        $hit = Find-UserPath $b
        if ($hit) { Fail "a user folder of this machine is recorded in $($f.Name): '$hit'" }
        if ($f.Extension -eq '.ini') {
            $bad = @(Get-Content -LiteralPath $f.FullName | Where-Object { $_ -match '^\s*[A-Za-z_]+\s*=.*([A-Za-z]:[\\/]|^\s*/|/Users/|/home/)' })
            if ($bad.Count -gt 0) { Fail "$($f.Name) holds a path: $($bad -join ' | ')" }
            if (@(Get-Content -LiteralPath $f.FullName | Where-Object { $_ -match '^\s*log_level\s*=\s*(trace|debug)\s*$' }).Count -gt 0) {
                Fail "$($f.Name) ships with log_level trace/debug"
            }
        }
        if (($f.Extension -in '.exe', '.dll') -and -not $AllowBuildPaths) {
            $hit = Find-RootPath $b
            if ($hit) {
                Fail ("the build folder is recorded in $($f.Name) ('$hit'): this build has no -ffile-prefix-map (see CMakeLists.txt). " +
                      'Fix the build, or pass -AllowBuildPaths to stage it anyway')
            }
        }
    }
    $pathNote = if ($AllowBuildPaths) { ' (build-folder paths allowed by -AllowBuildPaths)' } else { ', no build-folder path in the binaries' }
    Info ('no user-folder path in any staged file' + $pathNote)

    # DLLs: every one is imported by something staged (or is a plugin loaded by name),
    # and everything the staged binaries import is staged or part of Windows / the VC runtime
    $stagedBins = @($files | Where-Object { $_.Extension -in '.exe', '.dll' })
    $stagedNames = @($stagedBins | ForEach-Object { $_.Name.ToLowerInvariant() })
    $importedBy = @{}
    foreach ($f in $stagedBins) {
        foreach ($imp in [StageUtil]::Imports($f.FullName)) {
            $n = $imp.ToLowerInvariant()
            if (-not $importedBy.ContainsKey($n)) { $importedBy[$n] = @() }
            $importedBy[$n] += $f.Name
            if ($stagedNames -contains $n) { continue }
            if ($n -like 'api-ms-win-*' -or $n -like 'ext-ms-win-*') { continue }
            if (Test-Path -LiteralPath (Join-Path $env:WINDIR "System32\$imp")) { continue }
            Fail "$($f.Name) imports $imp, which is neither staged nor part of Windows"
        }
    }
    foreach ($f in @($stagedBins | Where-Object { $_.Extension -eq '.dll' })) {
        if (-not $importedBy.ContainsKey($f.Name.ToLowerInvariant()) -and $PluginDlls -notcontains $f.Name) {
            Fail "$($f.Name) is staged but nothing staged imports it and it is not a named plugin"
        }
    }
    $dllNames = @($stagedBins | Where-Object { $_.Extension -eq '.dll' } | ForEach-Object { $_.Name })
    if ($dllNames.Count -eq 0) { Info 'no DLL in the bundle: every import is part of Windows' }
    else { Info ('DLLs: ' + ($dllNames -join ', ') + '; loaded by name rather than imported: ' + ($PluginDlls -join ', ')) }
    $notShipped = @(Get-ChildItem -LiteralPath $Build -File | Where-Object { $_.Extension -eq '.dll' -and $BuildFiles -notcontains $_.Name })
    foreach ($f in $notShipped) {
        $by = $importedBy[$f.Name.ToLowerInvariant()]
        if ($by) { Fail "$($f.Name) is imported by $($by -join ', ') but is not in the bundle" }
        Info "not shipped: $($f.Name) (nothing staged imports it)"
    }

    # --- zip + sha256 -----------------------------------------------------------
    Step "zip $Zip"
    $order = @($rel | Sort-Object { ($_ -split '/').Count }, { $_ })
    $fs = [System.IO.File]::Open($Zip, [System.IO.FileMode]::CreateNew)
    try {
        $za = New-Object System.IO.Compression.ZipArchive($fs, [System.IO.Compression.ZipArchiveMode]::Create)
        try {
            [void]$za.CreateEntry("$Name/")
            $dirs = @($rel | Where-Object { $_.Contains('/') } | ForEach-Object { $_.Substring(0, $_.LastIndexOf('/')) } | Sort-Object -Unique)
            foreach ($d in $dirs) { [void]$za.CreateEntry("$Name/$d/") }
            foreach ($r in $order) {
                $e = $za.CreateEntry("$Name/$r", [System.IO.Compression.CompressionLevel]::Optimal)
                $es = $e.Open()
                try {
                    $src = [System.IO.File]::OpenRead((Join-Path $Stage ($r -replace '/', '\')))
                    try { $src.CopyTo($es) } finally { $src.Dispose() }
                } finally { $es.Dispose() }
            }
        } finally { $za.Dispose() }
    } finally { $fs.Dispose() }
    $hash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLowerInvariant()
    [System.IO.File]::WriteAllBytes("$Zip.sha256", [System.Text.Encoding]::ASCII.GetBytes("$hash  $Name.zip`n"))
    Info "sha256 $hash"

    # what was zipped is what was staged: one root folder, forward slashes, same bytes
    $z = [System.IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        foreach ($e in $z.Entries) {
            if ($e.FullName.Contains('\')) { Fail "zip entry with a backslash: $($e.FullName)" }
            if (-not $e.FullName.StartsWith("$Name/")) { Fail "zip entry outside the root folder: $($e.FullName)" }
        }
        $zf = @($z.Entries | Where-Object { -not $_.FullName.EndsWith('/') })
        if ($zf.Count -ne $rel.Count) { Fail "the zip holds $($zf.Count) files, the stage $($rel.Count)" }
        foreach ($e in $zf) {
            $r = $e.FullName.Substring($Name.Length + 1)
            if ($expected -notcontains $r) { Fail "zip entry not on the allow-list: $($e.FullName)" }
            $s = $e.Open()
            try {
                $sha = [System.Security.Cryptography.SHA256]::Create()
                $zh = [System.BitConverter]::ToString($sha.ComputeHash($s)).Replace('-', '')
            } finally { $s.Dispose() }
            if ($zh -ne (Get-FileHash -Algorithm SHA256 (Join-Path $Stage ($r -replace '/', '\'))).Hash) { Fail "zip entry differs from the staged file: $r" }
        }
        Info "re-read: $($zf.Count) files, one root folder, no backslashes, bytes identical to the stage"
    } finally { $z.Dispose() }

    # --- boot check, as a player has it minus game data -------------------------
    if ($SkipBoot) {
        Step 'boot check SKIPPED (-SkipBoot)'
    } else {
        Step "boot check ($BootSeconds s) on the unzipped zip"
        if (-not $BootGameData) { $BootGameData = Join-Path $Root $DataRoot }
        $BootGameData = Resolve-Under $BootGameData
        if (-not (Test-Path -LiteralPath (Join-Path $BootGameData 'default.xex'))) {
            Fail "no default.xex in $BootGameData for the boot check (pass -BootGameData <folder>, or -SkipBoot)"
        }
        New-Item -ItemType Directory -Force -Path $BootDir, $ScratchDir | Out-Null
        [System.IO.Compression.ZipFile]::ExtractToDirectory($Zip, $BootDir)
        $bootRoot = Join-Path $BootDir $Name
        $quiet = Set-Quiet
        try {
            $proc = Start-Process -FilePath (Join-Path $bootRoot $GameExe) -WorkingDirectory $bootRoot -PassThru `
                -ArgumentList "--game_data_root=`"$BootGameData`"", "--user_data_root=`"$ScratchDir`""
        } finally { Reset-Quiet $quiet }
        $alive = $false; $resp = $false; $title = ''
        try {
            for ($i = 0; $i -lt $BootSeconds; $i++) {
                Start-Sleep -Seconds 1
                if ($proc.HasExited) { break }
            }
            $proc.Refresh()
            $alive = -not $proc.HasExited
            if ($alive) { $resp = $proc.Responding; $title = $proc.MainWindowTitle }
        } finally {
            if (-not $proc.HasExited) {
                [void]$proc.CloseMainWindow()
                if (-not $proc.WaitForExit(20000)) { $proc.Kill(); [void]$proc.WaitForExit(10000) }
            }
        }
        $exitCode = $proc.ExitCode
        $logs = @(Get-ChildItem -LiteralPath (Join-Path $bootRoot 'logs') -Filter "$LogPrefix*.log" -ErrorAction SilentlyContinue)
        $lines = @($logs | ForEach-Object { Get-Content -LiteralPath $_.FullName })
        $nErr = @($lines | Where-Object { $_ -match '\[(error|critical)\]' }).Count
        $nWarn = @($lines | Where-Object { $_ -match '\[warning\]' }).Count
        Info "alive after $BootSeconds s: $alive; responding: $resp; window title: '$title'; exit code on close: $exitCode"
        Info "$($logs.Count) log file(s), $($lines.Count) lines: [error]/[critical] = $nErr, [warning] = $nWarn"
        if (-not $alive) { Fail "the staged exe was not running after $BootSeconds s (exit code $exitCode); see $bootRoot\logs" }
        if (-not $resp) { Fail 'the staged exe did not respond' }
        if (-not $title.StartsWith("$TitleStamp$TreeVer")) { Fail "the window title is '$title', expected it to start with '$TitleStamp$TreeVer'" }
        if ($logs.Count -eq 0) { Fail 'the staged exe wrote no log' }
        if ($nErr -gt 0) { Fail "$nErr [error]/[critical] line(s) in the boot log; compare with the same run from the build tree" }
        Remove-Item -LiteralPath $BootDir, $ScratchDir -Recurse -Force
    }

    # --- which commit it was, and that it still is the same -----------------------
    $after = Get-TreeState
    if ($after.Id -ne $tree.Id -or ($after.Changes -join "`n") -ne ($tree.Changes -join "`n")) { Fail 'the checkout changed while it was staged: start again' }
    $said = @("$Name.zip", "sha256 $hash", "commit $($tree.Id)") + @($tree.Subs | ForEach-Object { "submodule $($_.Trim())" })
    if ($tree.Changes.Count) { $said += @('', 'REHEARSAL, NOT FOR A RELEASE. Not that commit:') + $tree.Changes }
    [System.IO.File]::WriteAllText($CommitFile, ($said -join "`r`n") + "`r`n")

    # --- done -------------------------------------------------------------------
    Step 'done'
    $zi = Get-Item -LiteralPath $Zip
    Write-Host ''
    Write-Host 'zip contents:'
    foreach ($r in $order) {
        Write-Host ('  {0,12:N0}  {1}/{2}' -f (Get-Item -LiteralPath (Join-Path $Stage ($r -replace '/', '\'))).Length, $Name, $r)
    }
    Write-Host ('  zip: {0:N0} bytes ({1:N1} MiB)  {2}' -f $zi.Length, ($zi.Length / 1MB), $Zip)
    Write-Host "  sha256: $hash"
    Write-Host ('  {0:N0} s' -f ((Get-Date) - $startedAt).TotalSeconds)
} catch {
    foreach ($p in @($ProbeDir, $BootDir, $ScratchDir)) {
        if ($p -and (Test-Path -LiteralPath $p)) { Remove-Item -LiteralPath $p -Recurse -Force -ErrorAction SilentlyContinue }
    }
    $msg = $_.Exception.Message
    if ($msg -notlike 'REFUSED:*') { $msg = "FAILED: $msg (line $($_.InvocationInfo.ScriptLineNumber))" }
    Write-Host $msg -ForegroundColor Red
    exit 1
}
