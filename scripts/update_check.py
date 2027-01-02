#!/usr/bin/env python3
"""The update install (the ports_menu library's, files/), checked unattended on Windows, above all when it goes wrong.

    python scripts/update_check.py --cur <daytona.exe> --new <one that calls itself 9.9.9> --game <folder with default.xex>
                                   [--third <one that calls itself 8.8.8>] [--out <folder>] [--only B,C] [--broken]

The two other builds: configure with -DDAYTONA_TEST_VERSION=9.9.9 (8.8.8) into a build folder of their own.

Everything happens in a scratch folder (--out, default out/update_check): a made-up install with the player's own
daytona.ini, and a release of version 9.9.9 whose zip a small server in this script hands out on 127.0.0.1, in GitHub's
place (RECOMP_UPDATE_TEST_URL; the updater accepts no other host then). Nothing is asked of GitHub, no browser is opened,
no key or pad is played: the set-up window's buttons are "pressed" by DT_UPDATE_AUTO (src/launcher/setup_host.cpp),
which cannot press "Open the release page". Do not drive that page by a scripted pad instead: a wrong step opens it. The
bundle holds four files the real one does not have, three .dll and one text in a folder: nothing loads them, they stand for
the other files of a version.

The groups (--only):
  A  the check and what must not be installed: up to date, a wrong checksum, no checksum, a cancelled download, file names and
     tags that cannot be used, a stand-in for GitHub that is spelled wrong
  B  the install as a whole: the files, the restart with this run's arguments, the next start
  C  the process killed after each step of the exchange; a disk without second names (as exFAT); the repair killed as well
  D  a second start during the exchange, by the same path and by another one to the same folder; one that lasts too long;
     an update while the game runs in another window; two installs at once
  E  the window closed, and Quit, during the exchange, and during one that fails
  F  damage: files a power cut could leave, a version put in by hand, what an older updater leaves behind
  G  files held by another program, a file taken away by a virus scanner, a folder that cannot be written to
  H  the player's own files: daytona.ini and the texts
  I  a start that is not the game's (--prepare) on a half-done update
  J  the message boxes: never on the screen here, their text is read from the log
  K  dxcompiler.dll and dxil.dll, for a port that ships them: no install, whole or cut off, loses them
  L  the new files taken away or changed right after they came in; write-protected files; a folder with foreign letters; a torn list
  M  the check at every start (DT_UPDATE_AT_START=1 makes these unattended runs ask): the question before the game with its three
     answers, an answer that never comes, the switch, RecompLauncher, the window closed while the start waits

After an update the version before has to be in the folder "previous version", whole, wherever an update went through to its end.

"In n cases" at the end counts the situations; one case is several checks, and a good part of them only confirms its set-up.
"The game starts" means that its menu was made and that it ended with code 0; nobody looks at a picture.

--broken: the run is expected to fail (a build broken on purpose, to see that the checks notice): only the exit code differs.

A real power cut, a real exFAT disk, a network share, a virus scanner, GitHub itself (its HTTPS, its redirect to another host), a
Windows shutdown, a kill while the list is being written or in the clean-up, and an exe that no longer starts are not covered.
"""
import argparse
import ctypes
import hashlib
import http.server
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import zipfile
from ctypes import wintypes

EXE = "daytona.exe"
OWNER, REPO, PREFIX, TAG = "springah", "daytona_recomp", "Daytona-USA-PC-", "v9.9.9"
PREVIOUS, PREVIOUS_LIST = "previous version", "_update_previous.txt"  # where the version before an update is kept
MARK = "update_check_folder.txt"  # only a folder with this file in it is ever emptied
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32.CreateFileW.restype = wintypes.HANDLE
kernel32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
                                 wintypes.DWORD, wintypes.HANDLE]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
# Nor any box of Windows' own (a DLL that is missing or damaged, a crash); the programs started here inherit this.
kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)

INI = """# the player's own file
[Display]
resolution = 960x540
startup_hint = false
[Graphics]
internal_resolution_scale = 1
"""
# The files of the made-up bundle in the zip's order, the exe apart. A replaced one takes two steps, a new one one step.
FILES = ["RUN.txt", "THIRD-PARTY-NOTICES.txt", "docs/notes.txt", "part_a.dll", "part_b.dll", "part_new.dll"]
STEPS = 13  # 1, 2: RUN.txt aside, in ... 7, 8: part_a.dll; 9, 10: part_b.dll; 11: part_new.dll in; 12, 13: the exe


def content(name, version):
    return ("%s of version %s\n" % (name, version)).encode() * 200


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def remove_tree(folder):
    for base, _, names in os.walk(folder):
        for n in names:
            os.chmod(os.path.join(base, n), 0o666)  # group L write-protects some
    shutil.rmtree(folder)


class Server:
    """GitHub's stand-in: the list of releases and the files of 9.9.9."""

    def __init__(self):
        self.releases = b"[]"
        self.files = {}
        self.slow = False
        self.late = 0  # seconds before the list of releases is answered
        self.requests = []
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                path = self.path.split("?", 1)[0]
                if path == "/repos/%s/%s/releases" % (OWNER, REPO):
                    body = outer.releases
                else:
                    body = outer.files.get(path)
                outer.requests.append((path, 404 if body is None else 200))
                if outer.late and path.endswith("/releases"):
                    time.sleep(outer.late)
                if body is None:
                    self.send_error(404)
                    return
                step = 200000 if outer.slow and len(body) > 1000000 else len(body)
                try:
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    for i in range(0, len(body), max(step, 1)):
                        self.wfile.write(body[i : i + step])
                        if step < len(body):
                            time.sleep(0.05)
                except OSError:
                    pass  # the updater went away

        self.http = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.http.daemon_threads = True
        self.port = self.http.server_address[1]
        self.url = "http://127.0.0.1:%d" % self.port
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def release(self, tag, zip_bytes=None, sha=None):
        base = "/%s/%s/releases/download/%s/%s%s.zip" % (OWNER, REPO, tag, PREFIX, tag)
        self.files, assets = {}, []
        for suffix, body in (("", zip_bytes), (".sha256", sha)):
            if body is not None:
                self.files[base + suffix] = body
                assets.append('{"browser_download_url":"%s%s%s"}' % (self.url, base, suffix))
        self.releases = ('[{"tag_name":"%s","draft":false,"prerelease":false,"assets":[%s]}]' % (tag, ",".join(assets))).encode()


class Check:
    def __init__(self, args):
        self.args = args
        self.out = os.path.abspath(args.out)
        self.inst = os.path.join(self.out, "inst")
        self.server = Server()
        self.passed = self.failed = 0
        self.cases = set()
        self.lines = []
        self.case = ""
        with zipfile.ZipFile(os.path.join(self.out, "bundle.zip"), "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
            root = PREFIX + TAG + "/"
            z.writestr(root + "assets/", b"")  # a real one has entries for folders
            z.writestr(root + "daytona.ini", "# the bundle's own\n")
            for name in FILES:
                z.writestr(root + name, content(name, "new"))
            z.write(args.new, root + EXE)
        with open(os.path.join(self.out, "bundle.zip"), "rb") as f:
            self.zip = f.read()
        self.sha = (hashlib.sha256(self.zip).hexdigest() + "  bundle.zip\n").encode()
        self.versions = {}
        for version, exe in (("old", args.cur), ("new", args.new), ("third", args.third)):
            if exe:
                files = {n: hashlib.sha256(content(n, version)).hexdigest() for n in FILES if version == "new" or n != "part_new.dll"}
                files[EXE] = digest(exe)
                self.versions[version] = files

    # ---- results
    def say(self, text):
        print(text, flush=True)
        self.lines.append(text)
        with open(os.path.join(self.out, "VERDICT.txt"), "a", encoding="utf-8") as f:
            f.write(text + "\n")

    def want(self, what, ok, detail=""):
        self.passed += bool(ok)
        self.failed += not ok
        self.cases.add(self.case)
        self.say("%s %s %s%s" % ("PASS" if ok else "FAIL", self.case, what, "" if ok or not detail else "  (" + detail + ")"))
        return ok

    def want_log(self, what, pattern, text=None):
        text = self.log if text is None else text
        self.want(what, re.search(pattern, text), "no line: " + pattern)

    # ---- the install on the disk
    def fresh(self, case, ini=INI):
        self.case = case
        self.wait_ended()
        if os.path.isdir(self.inst):
            remove_tree(self.inst)
        self.put("old", self.args.cur)
        if ini is not None:
            self.write("daytona.ini", ini.encode())
        self.server.slow = False
        self.server.late = 0
        self.server.requests.clear()
        self.server.release(TAG, self.zip, self.sha)

    def path(self, name):
        return os.path.join(self.inst, *name.split("/"))

    def write(self, name, data):
        os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
        with open(self.path(name), "wb") as f:
            f.write(data)

    def read(self, name):
        try:
            with open(self.path(name), "rb") as f:
                return f.read()
        except OSError:
            return None

    def put(self, version, exe):
        for name in self.versions[version]:
            if name != EXE:
                self.write(name, content(name, version))
        shutil.copyfile(exe, self.path(EXE))

    def unpack_over(self):
        with zipfile.ZipFile(os.path.join(self.out, "bundle.zip")) as z:
            for entry in z.namelist():
                name = entry.split("/", 1)[1]
                if name != "daytona.ini" and not name.endswith("/"):
                    self.write(name, z.read(entry))

    def left(self):
        """What an update should not leave behind. (The version before is meant to stay: want_kept.)"""
        found = []
        for base, folders, names in os.walk(self.inst):
            if base == self.inst and PREVIOUS in folders:
                folders.remove(PREVIOUS)
            for n in folders + names:
                if n.endswith((".old", ".new")) or n.startswith("_update_"):
                    found.append(os.path.relpath(os.path.join(base, n), self.inst))
        return found

    def differences(self, version):
        wanted, wrong = self.versions[version], []
        for name in FILES + [EXE]:
            there = digest(self.path(name)) if os.path.isfile(self.path(name)) else None
            if there != wanted.get(name):
                wrong.append(name)
        return wrong

    def want_whole(self, version):
        wrong = self.differences(version)
        self.want("the folder is the whole %s version" % version, not wrong, ", ".join(wrong))

    def want_kept(self, kept=True):
        """After the first start of a new version that was found whole: the version before it, in its folder. kept=False: it could not be
        kept, because one of its program files is gone; then there is no half a version either."""
        if not kept:
            self.want_log("the log says that the version before could not be kept", r'the version before could not be kept in "previous version"')
            self.want("there is no half of it", not os.path.exists(self.path(PREVIOUS)))
            return
        self.want_log("the log says that the version before is kept", r'; v[0-9.]+ is kept in "previous version"')
        wrong = []
        for name, sha in self.versions["old"].items():
            path = self.path(PREVIOUS + "/" + name)
            if not os.path.isfile(path) or digest(path) != sha:
                wrong.append(name)
        self.want("the version before is kept, whole", not wrong, ", ".join(wrong))
        self.want("with its list", (self.read(PREVIOUS + "/" + PREVIOUS_LIST) or b"").replace(b"\r\n", b"\n").endswith(b"\nend\n"))
        self.want("the player's ini is not in it", self.read(PREVIOUS + "/daytona.ini") is None)

    def want_tidy(self):
        self.want("nothing is left behind", not self.left(), ", ".join(self.left()))

    # ---- the program
    def start(self, update=False, press="", swap="", seconds=6, extra=(), exe=None, headless=False, game=None, more=None):
        env = {k: v for k, v in os.environ.items() if not k.startswith(("DT_", "REX_", "MNK_", "RECOMP", "Steam"))}
        env.update(RECOMP_UPDATE_TEST_URL=self.server.url, RECOMP_NO_BOXES="1", DT_NOAUDIO="1", DT_QUIT_AFTER=str(seconds))
        env.update(more or {})
        if press:
            env["DT_UPDATE_AUTO"] = press
        if swap:
            env["RECOMP_UPDATE_TEST_SWAP"] = swap
        command = [exe or self.path(EXE)]
        if not headless:
            command += ["--game_data_root=" + (game or self.args.game), "--user_data_root=../saves of the check"]
        command += (["--update"] if update else []) + list(extra)
        with open(os.path.join(self.out, "stderr.txt"), "ab") as err:
            try:
                return subprocess.Popen(command, cwd=self.inst, env=env, stdin=subprocess.DEVNULL, stdout=err, stderr=err)
            except FileNotFoundError:  # an update lost it: a failure, and the other cases still run
                self.want("there is a program to start", False)
                return subprocess.Popen([sys.executable, "-c", "raise SystemExit(99)"], stdin=subprocess.DEVNULL, stdout=err, stderr=err)

    def exe_in_use(self):
        """A program that runs cannot be opened for writing: a sharing violation. (A write-protected one is "access denied".)"""
        for base, _, names in os.walk(self.inst):
            for n in names:
                if n in (EXE, EXE + ".old"):
                    handle = kernel32.CreateFileW(os.path.join(base, n), 0x40000000, 7, None, 3, 0, None)
                    if handle != wintypes.HANDLE(-1).value:
                        kernel32.CloseHandle(handle)
                    elif ctypes.get_last_error() == 32:
                        return True
        return False

    def running(self):
        """(process id, command line) of every process started from the scratch install."""
        script = ("Get-CimInstance Win32_Process -Filter \"Name='%s'\" | Where-Object { $_.ExecutablePath -like '%s*' } | "
                  "ForEach-Object { \"$($_.ProcessId)`t$($_.CommandLine)\" }" % (EXE, self.out.replace("'", "''") + "\\"))
        done = subprocess.run(["powershell.exe", "-NoProfile", "-Command", script], capture_output=True, text=True)
        return [(int(l.split("\t", 1)[0]), l.split("\t", 1)[1]) for l in done.stdout.splitlines() if "\t" in l]

    def wait_ended(self, seconds=60):
        """Until nothing runs from the install (a restarted program is nobody's child here); then what is left is stopped."""
        until = time.time() + seconds
        while time.time() < until:
            if not self.exe_in_use():
                return True
            time.sleep(0.2)
        for pid, _ in self.running():
            subprocess.run(["taskkill.exe", "/F", "/PID", str(pid)], capture_output=True)
        time.sleep(1)
        return False

    def finished(self, process, seconds=60):
        """Its exit code. One that hangs is ended and counts as a failure; the other cases still run."""
        try:
            return process.wait(seconds)
        except subprocess.TimeoutExpired:
            process.kill()
            self.want("it ended by itself", False)
            return None

    def collect(self, process=None, seconds=90):
        """Waits for the program, and for one it started in its place; self.log is what they all wrote."""
        code = None
        if process is not None:
            code = self.finished(process, seconds)
            time.sleep(0.5)
        if not self.wait_ended():
            self.want("what it started ended by itself too", False)
        self.log = self.logs()
        with open(os.path.join(self.out, "log_%s.txt" % re.sub(r"\W+", "_", self.case)), "a", encoding="utf-8") as f:
            f.write(self.log + "\n====\n")
        return code

    def logs(self):
        text = ""
        folder = os.path.join(self.inst, "logs")
        for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                text += f.read()
            os.remove(os.path.join(folder, name))
        with open(os.path.join(self.out, "stderr.txt"), "r+b") as f:
            text += f.read().decode("utf-8", "replace")
            f.truncate(0)
        return text

    def peek(self):
        """What the logs hold so far, left where they are."""
        text, folder = "", os.path.join(self.inst, "logs")
        for name in os.listdir(folder) if os.path.isdir(folder) else []:
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                text += f.read()
        return text

    def install(self, press="install", swap="", seconds=25, **more):
        return self.collect(self.start(update=True, press=press, swap=swap, seconds=seconds, **more))

    def cut_short(self, case, swap):
        """A fresh install, and an update that dies inside the exchange of its files."""
        self.fresh(case)
        code = self.install(swap=swap)
        self.want("the process died inside the exchange (%s)" % swap, code == 77 and self.read("_update_swap.txt"), "exit code %s" % code)

    def want_start(self, version, line=None, tidy=True, kept=True):
        """A plain start: the whole version, the game comes up, the player's ini as it was. Where it is the first one of a new version, the
        version before is kept (`kept`: see want_kept)."""
        ini = self.read("daytona.ini")
        code = self.collect(self.start())
        if line:
            self.want_log("the start says what it did", line)
        self.want("the game starts and ends by itself", code == 0 and "settings menu is in use" in self.log, "exit code %s" % code)
        self.want_whole(version)
        if re.search(r"the update to \S+ is whole", self.log):
            self.want_kept(kept)
        if tidy:
            self.want_tidy()
        self.want("daytona.ini is untouched", self.read("daytona.ini") == ini)

    def want_stop(self, line, told):
        """A start that must not go on."""
        code = self.collect(self.start())
        self.want("the start stops", code == 1 and "settings menu is in use" not in self.log, "exit code %s" % code)
        self.want_log("it says why", line)
        self.want_log("the player is told what to do", "for the player: .*" + told)

    def wait_for(self, name, seconds=30):
        until = time.time() + seconds
        while time.time() < until:
            if os.path.exists(self.path(name)):
                return True
            time.sleep(0.05)
        return self.want("%s appears" % name, False)

    # ---- the groups
    def group_A(self):
        self.fresh("A1 up to date")
        self.server.release("v0.0.1")
        self.install(press="install", seconds=8)
        self.want_log("the page says so", r"You are up to date")
        self.want_whole("old")
        self.fresh("A2 wrong checksum")
        self.server.release(TAG, self.zip, b"0" * 64 + b"  bundle.zip\n")
        self.install(seconds=12)
        self.want_log("it is refused", r"does not match its checksum; nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.fresh("A3 no checksum")
        self.server.release(TAG, self.zip)
        self.install(seconds=8)
        self.want_log("the release is still named", r"v9\.9\.9 is available")
        self.want("nothing is downloaded", not any(".zip" in p for p, _ in self.server.requests))
        self.want_whole("old")
        self.fresh("A4 cancelled download")
        self.server.slow = True
        self.install(press="install,cancel", seconds=20)
        self.want_log("it ends", r"update install: Cancelled; nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.fresh("A5 a stand-in spelled wrong")
        # The log is looked at, not the network: what it must not do is ask the real GitHub instead.
        self.install(seconds=8, more={"RECOMP_UPDATE_TEST_URL": self.server.url.replace("127.0.0.1", "localhost")})
        self.want_log("the check refuses", r"update check: Could not check for updates: RECOMP_UPDATE_TEST_URL is not")
        self.want("nothing is installed", "update install" not in self.log and not self.server.requests)
        self.want_whole("old")
        for case, name in (("A6 a name twice, in another case", "PART_A.dll"), ("A7 a name of the updater's", "_update_swap.txt"),
                           ("A8 a name ending in .old", "part_a.dll.old"), ("A9 a name that leads out", "/part_z.dll")):
            self.fresh(case)
            path = os.path.join(self.out, "bundle_a.zip")
            shutil.copyfile(os.path.join(self.out, "bundle.zip"), path)
            with zipfile.ZipFile(path, "a") as z:
                z.writestr(PREFIX + TAG + "/" + name, content("part_a.dll", "new"))
            with open(path, "rb") as f:
                data = f.read()
            self.server.release(TAG, data, hashlib.sha256(data).hexdigest().encode())
            self.install(seconds=12)
            self.want_log("it is refused", r"update install: .*; nothing was changed")
            self.want_whole("old")
            self.want_tidy()
        self.fresh("A10 tags that are no version")
        for tag in ("v20261231235959.1.1", "nightly.2026", "v9.9"):
            self.server.release(tag, self.zip, self.sha)
            self.install(seconds=6)
            self.want_log("%s is not offered" % tag, r"no release is published yet")
        self.want_whole("old")

    def group_B(self):
        self.fresh("B1 install and restart")
        odd = ['--zz_check=a "quoted" word\\', "--zz_empty=", "--zz_path=C:\\with space\\"]
        process = self.start(update=True, press="install,restart", seconds=20, extra=["--daytona_setup"] + odd)
        self.finished(process, 90)
        time.sleep(1)
        running = self.running()
        line = running[0][1] if running else ""
        self.collect()
        self.want_log("the install finishes", r"update install: Updated to v9\.9\.9")
        self.want("the new program runs", len(running) == 1, str(running))
        argc = ctypes.c_int()
        split = ctypes.WinDLL("shell32").CommandLineToArgvW
        split.restype, split.argtypes = ctypes.POINTER(wintypes.LPWSTR), [wintypes.LPCWSTR, ctypes.POINTER(ctypes.c_int)]
        argv = split(line, ctypes.byref(argc)) if line else []
        got = [argv[i] for i in range(argc.value)][1:]
        wanted = ["--game_data_root=" + self.args.game, "--user_data_root=../saves of the check"] + odd
        self.want("with this run's arguments, without the ones for the set-up window", got == wanted, str(got))
        self.want_log("it checked the files first", r"the update to v9\.9\.9 is whole: 4 program file\(s\) checked, finished")
        self.want("the game came up in it", "settings menu is in use" in self.log)
        self.want_whole("new")
        self.want_kept()
        self.want_tidy()
        self.want("daytona.ini is the player's", self.read("daytona.ini") == INI.encode())
        self.want_start("new")
        self.want("a start with nothing to do says nothing about updates", not re.search(r"\] update: ", self.log))
        self.fresh("B2 no restart")
        self.install(seconds=10)
        self.want_whole("new")
        self.want("the old files wait for the next start", "daytona.exe.old" in self.left() and "_update_swap.txt" in self.left())
        self.want_start("new", r"the update to v9\.9\.9 is whole")

    def group_C(self):
        for n in range(1, STEPS + 1):
            self.cut_short("C%d killed at step %d" % (n, n), "die:%d" % n)
            self.want("there is a daytona.exe", os.path.isfile(self.path(EXE)))
            if n == STEPS:
                self.want_start("new", r"the update to v9\.9\.9 is whole")
            else:
                self.want_start("old", r"an update was cut short: .*this is the version from before it")
        self.cut_short("C20 the repair killed too", "die:11")
        code = self.collect(self.start(swap="back:4"))  # after the three texts and part_a.dll
        self.want("the repair died", code == 78, "exit code %s" % code)
        self.want_start("old", r"an update was cut short")
        for n in (8, 9, 13):
            self.cut_short("C21 no second names, step %d" % n, "nolink,die:%d" % n)
            self.want_start("new" if n == 13 else "old", r"the update to|an update was cut short")
        self.cut_short("C22 no second names, the exe's own step", "nolink,die:12")
        self.want("the known gap: the exe is there as daytona.exe.old only",
                  not os.path.exists(self.path(EXE)) and os.path.exists(self.path(EXE + ".old")))
        os.rename(self.path(EXE + ".old"), self.path(EXE))
        self.want_start("old", r"an update was cut short")
        self.cut_short("C23 one stubborn file", "stuck:4,die:12")
        self.want("there is a daytona.exe", os.path.isfile(self.path(EXE)))
        self.want_start("old", r"an update was cut short")
        self.fresh("C24 files copied in")
        self.install(swap="copy", seconds=12)
        self.want_log("the install finishes", r"update install: Updated to")
        self.want_start("new", r"the update to v9\.9\.9 is whole")

    def second_start(self, case, hold, folder=None):
        """A start while another one is inside the exchange; `folder`: the install by another path."""
        self.fresh(case)
        if folder:
            import _winapi
            _winapi.CreateJunction(self.inst, folder)
        # The first one closes when it is done: the two never have the graphics card at the same time (the second waits before it
        # has a window). Not for an exchange longer than the 15 s a closing window waits.
        first = self.start(update=True, press="install,quit" if hold < 12000 else "install", swap="hold:%d" % hold,
                           seconds=hold // 1000 + 12)
        self.wait_for("_update_swap.txt")
        time.sleep(0.5)
        code = self.finished(self.start(exe=os.path.join(folder, EXE) if folder else None))
        self.collect(first)
        if folder:
            os.rmdir(folder)  # the link alone
        self.want_whole("new")
        return code

    def group_D(self):
        for case, folder in (("D1 second start, same path", None),
                             ("D2 second start, another path to the folder", os.path.join(self.out, "other way in"))):
            code = self.second_start(case, 5000, folder)
            self.want("the second one went away for the new program", code == 0, "exit code %s" % code)
            self.want_log("it waited", r"another copy worked on the program's files while this one started")
            self.want_log("the new program checked the files", r"the update to v9\.9\.9 is whole")
            self.want_start("new")
        code = self.second_start("D3 an exchange that takes too long", 24000)
        self.want("the second one gives up", code == 1, "exit code %s" % code)
        self.want_log("it says why", r"for the player: Another copy of the game is installing an update right now")
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.fresh("D4 a second --update during an install")
        first = self.start(update=True, press="install,quit", swap="hold:6000", seconds=18)
        self.wait_for("_update_tmp")
        second = self.start(update=True, press="install", seconds=8)  # starts, waits for the first, and goes away for the new one
        self.finished(second)
        self.collect(first)
        self.want("one install, not two", len(re.findall(r"the update to v9\.9\.9 is whole", self.log)) == 1)
        self.want_whole("new")
        self.want_start("new")
        self.fresh("D5 an update while another window has the old exe loaded")
        # The other window is a process that is loaded and never runs: no second game on the graphics card.
        other = subprocess.Popen([self.path(EXE)], cwd=self.inst, env=dict(os.environ, RECOMP_NO_BOXES="1"),
                                 creationflags=0x4)  # CREATE_SUSPENDED
        try:
            self.finished(self.start(update=True, press="install,quit", seconds=20))
            self.log = ""
            self.finished(self.start())  # the new version's first start
            self.want_whole("new")
            # Windows lets a program that runs be moved within its disk: the old exe goes where the version before is kept.
            self.log += self.peek()
            self.want_kept()
            self.want_tidy()
        finally:
            other.kill()
            other.wait()
        self.collect()
        self.want_start("new")
        # Two that have both passed the check at their start, and then both install. (Two games at once on the graphics card.)
        self.fresh("D6 an install while another one is inside the exchange")
        second = self.start(update=True, press="install", swap="wait:9000", seconds=25)
        self.wait_requests(1)
        first = self.start(update=True, press="install,quit", swap="hold:12000", seconds=40)
        self.wait_for("_update_swap.txt")
        self.want("the other one had not begun to install yet", len([p for p, _ in self.server.requests if p.endswith(".zip")]) == 1)
        self.collect(first)
        self.finished(second)
        self.log += self.logs()
        self.want("the second one is refused", len(re.findall(r"update install: Another copy of the game is installing an update; "
                                                              r"nothing was changed", self.log)) == 1)
        self.want("one install, not two", len(re.findall(r"update install: Updated to", self.log)) == 1)
        self.want("one download, not two", len([p for p, _ in self.server.requests if p.endswith(".zip")]) == 1)
        self.want_whole("new")
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.fresh("D7 two installs at the same moment")
        both = [self.start(update=True, press="install", swap="wait:4000,hold:3000", seconds=25) for _ in range(2)]
        for process in both:
            self.finished(process)
        self.collect()
        self.want("one goes through", len(re.findall(r"update install: Updated to", self.log)) == 1)
        self.want("the other one is refused", len(re.findall(r"update install: (?:Another copy of the game is installing|The last update "
                                                             r"is waiting).*othing was changed", self.log)) == 1)
        self.want_whole("new")
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.fresh("D8 a second start, and the new exe is gone when it wants to go on with it")
        first = self.start(update=True, press="install,quit", swap="hold:5000,late", seconds=18)
        self.wait_for("_update_swap.txt")
        time.sleep(0.5)
        code = self.finished(self.start())
        self.collect(first)
        self.want("the second one ends", code == 1, "exit code %s" % code)
        self.want_log("the player is told what happened", r"for the player: The new version could not be started .*is back in its place")
        self.want_whole("old")
        self.want_start("old")
        self.fresh("D9 another start finishes the update before this window takes the result")
        first = self.start(update=True, press="install", swap="hold:4000", seconds=45, more={"DT_UPDATE_LATE": "20"})
        self.wait_for("_update_swap.txt")
        self.finished(self.start())  # waits, and goes on as the new version, which checks the files and removes the list
        self.wait_gone("_update_swap.txt")
        self.want("the window has not taken the result yet", "update install:" not in self.peek())
        self.collect(first)
        # No list says any more that something is waiting; only the exe on the disk does, which is another one by now.
        self.want_log("it takes the result", r"update install: Updated to")
        self.want_log("it offers no Play", r"update install: Updated to .*no Play from here")
        self.want_whole("new")
        self.want_start("new")

    def windows_of(self, process, do):
        """`do` for every window of the program; True when there was one."""
        found = []

        @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        def look(hwnd, _):
            pid = wintypes.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if pid.value == process.pid and user32.IsWindowVisible(hwnd):
                found.append(hwnd)
            return True

        user32.EnumWindows(look, 0)
        for hwnd in found:
            do(hwnd)
        return bool(found)

    def wait_gone(self, name, seconds=30):
        until = time.time() + seconds
        while time.time() < until and os.path.exists(self.path(name)):
            time.sleep(0.1)
        return self.want("%s goes" % name, not os.path.exists(self.path(name)))

    def wait_requests(self, count, seconds=30):
        """Until the stand-in has been asked so often."""
        until = time.time() + seconds
        while time.time() < until and len(self.server.requests) < count:
            time.sleep(0.05)
        time.sleep(0.5)
        return self.want("the check is asked for", len(self.server.requests) >= count)

    def close_window(self, process):
        """What the title bar's close button sends."""
        return self.windows_of(process, lambda w: user32.PostMessageW(w, 0x0010, 0, 0))  # WM_CLOSE

    def group_E(self):
        for case, press in (("E1 window closed during the exchange", "install"), ("E2 Quit during the exchange", "install,quit")):
            self.fresh(case)
            first = self.start(update=True, press=press, swap="hold:5000", seconds=60)
            self.wait_for("_update_swap.txt")
            began = time.time()
            if press == "install":
                time.sleep(0.5)
                self.want("the window is asked to close", self.close_window(first))
                time.sleep(0.5)
                self.close_window(first)  # impatient
            code = self.collect(first)
            self.want("it stayed until the files were in place", 3 < time.time() - began < 15, "%.1f s" % (time.time() - began))
            self.want("it ended in an orderly way", code == 0, "exit code %s" % code)
            self.want_log("it waited", r"asked to close while the files are being exchanged")
            self.want_log("and went on by itself", r"the files are in place; closing now")
            self.want_whole("new")
            self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.fresh("E3 closed, and the exchange does not end")
        first = self.start(update=True, press="install,quit", swap="hold:40000", seconds=90)
        self.wait_for("_update_swap.txt")
        began = time.time()
        self.collect(first)
        self.want("it closes after 15 s all the same", 13 < time.time() - began < 25, "%.1f s" % (time.time() - began))
        self.want_start("old", r"an update was cut short")
        self.fresh("E4 closed during the download")
        self.server.slow = True
        first = self.start(update=True, press="install", seconds=60)
        self.wait_for("_update_tmp")
        time.sleep(1)
        began = time.time()
        self.close_window(first)
        self.collect(first)
        self.want("it closes at once", time.time() - began < 4, "%.1f s" % (time.time() - began))
        self.want_start("old")
        self.fresh("E5 Quit during an exchange that then fails")
        handle = self.hold("part_b.dll", 1)
        first = self.start(update=True, press="install,quit", swap="hold:4000", seconds=30)
        self.wait_for("_update_swap.txt")
        time.sleep(14)
        self.want("the window stays, to say so", first.poll() is None)
        kernel32.CloseHandle(handle)
        code = self.collect(first)  # the second Quit, DT_QUIT_AFTER's
        self.want("the next Quit ends it", code == 0, "exit code %s" % code)
        self.want_log("why it stayed", r"the install failed; the window stays open to say so")
        self.want_log("what it shows", r"update install: part_b\.dll could not be .*the old files are back, nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.want_start("old")

    def group_F(self):
        damaged = r"did not reach the disk whole \(.*%s.*\): undone"
        back = "The version from before it is back: start the game again"
        for case, name, change in (("F1 a new file cut short", "part_a.dll", lambda d: d[:100]),
                                   ("F2 a new file full of zeros", "part_b.dll", lambda d: b"\0" * len(d)),
                                   ("F3 a new exe damaged so that it still starts", EXE, lambda d: d + b"DAMAGE")):
            self.cut_short(case, "die:13")
            self.write(name, change(self.read(name)))
            self.want_stop(damaged % re.escape(name), back)
            self.want_start("old")
        self.cut_short("F4 undone where Windows holds the exe's place", "die:13")
        self.write("part_a.dll", b"")
        code = self.collect(self.start(swap="refuse"))
        self.want("the start stops, undone", code == 1 and re.search(damaged % "part_a", self.log), "exit code %s" % code)
        self.want_start("old")
        self.cut_short("F5 no way back, then the zip unpacked over it", "die:9")
        os.remove(self.path("part_a.dll.old"))
        self.write("part_a.dll", b"torn")
        self.want_stop(r"neither whole and new nor whole and old", r"Unpack the game's download .* every file except daytona\.ini")
        self.unpack_over()
        self.want_start("new", r"the update to v9\.9\.9 is whole", kept=False)
        if self.args.third:
            self.cut_short("F6 a third version unpacked over it", "die:3")
            self.put("third", self.args.third)
            self.want_start("third", r"another version was put in its place by hand: this one stays")
            self.cut_short("F7 a third version's exe alone", "die:9")
            shutil.copyfile(self.args.third, self.path(EXE))
            self.want_stop(r"is a third version: the files do not belong together", "delete the file _update_swap.txt")
        else:
            self.say("SKIP F6, F7: no --third")
        self.fresh("F8 left by an older updater")  # no list of checksums: names only, and what a power cut did to it
        self.unpack_over()
        for name in ("RUN.txt", "part_a.dll", "part_b.dll"):
            self.write(name + ".old", content(name, "old"))
        self.write("_update_old.txt", b"RUN.txt.old\npart_a.dll.old\npart_b.dll.old\n")
        self.write("part_a.dll", b"")
        os.remove(self.path("part_b.dll"))
        self.collect(self.start())
        self.want("an empty file's .old is put back", self.read("part_a.dll") == content("part_a.dll", "old"))
        self.want("a missing file's .old is put back", self.read("part_b.dll") == content("part_b.dll", "old"))
        self.want("a good file's .old goes", self.read("RUN.txt") == content("RUN.txt", "new") and not self.left(), ", ".join(self.left()))
        self.want_log("the log says so", r"an update left an empty file for one of its \.old files, put back: part_a\.dll")

    def hold(self, name, share):
        handle = kernel32.CreateFileW(self.path(name), 0x80000000, share, None, 3, 0, None)
        if handle == wintypes.HANDLE(-1).value:
            raise OSError("cannot hold " + name)
        return handle

    def group_G(self):
        self.fresh("G1 a file held during the install")
        handle = self.hold("part_b.dll", 1)
        self.install(seconds=16)
        kernel32.CloseHandle(handle)
        self.want_log("everything goes back", r"part_b\.dll could not be .*the old files are back, nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.cut_short("G2 a file held at the start that repairs", "die:9")
        handle = self.hold("part_a.dll.old", 0)
        self.want_stop(r"is held by another program; nothing was removed", "another program is using part_a")
        kernel32.CloseHandle(handle)
        self.want_start("old", r"an update was cut short")
        self.fresh("G3 an unpacked file taken away")
        self.install(swap="lose:5", seconds=12)
        self.want_log("it is refused, with the file's name", r"did not unpack whole \(.*part_a\.dll.*nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.fresh("G4 a folder that cannot be written to, no update waiting")
        self.write("_update_lock", b"")
        os.chmod(self.path("_update_lock"), 0o444)
        self.want_start("old", r"this folder cannot be written to; no update is waiting", tidy=False)
        self.install(seconds=10)
        self.want_log("an install is refused with the reason", r"is the folder read-only\?")
        os.chmod(self.path("_update_lock"), 0o666)
        self.want_whole("old")
        self.cut_short("G5 the same with an update half done", "die:9")
        self.write("_update_lock", b"")
        os.chmod(self.path("_update_lock"), 0o444)
        self.want_stop(r"this folder cannot be written to", "Make the folder writable")
        os.chmod(self.path("_update_lock"), 0o666)
        self.want_start("old", r"an update was cut short")

    def group_H(self):
        self.fresh("H1 daytona.ini goes away before the exchange and is written again before the check")
        # (Every start writes one when there is none, so the update finds one unless it is removed under it.)
        self.server.slow = True
        first = self.start(update=True, press="install", seconds=30)
        self.wait_for("_update_tmp")
        os.remove(self.path("daytona.ini"))
        self.collect(first)
        self.want("the bundle's own came in", self.read("daytona.ini") == b"# the bundle's own\n")
        self.write("daytona.ini", INI.encode())
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.cut_short("H2 texts changed before the check, update whole", "die:13")
        self.write("RUN.txt", b"my notes")
        os.remove(self.path("THIRD-PARTY-NOTICES.txt"))
        self.collect(self.start())
        self.want_log("the update stays", r"the update to v9\.9\.9 is whole")
        self.want("the player's text stays, the removed one stays away",
                  self.read("RUN.txt") == b"my notes" and self.read("THIRD-PARTY-NOTICES.txt") is None)
        self.want("the program is the new one", not set(self.differences("new")) - {"RUN.txt", "THIRD-PARTY-NOTICES.txt"})
        self.want_tidy()
        self.cut_short("H3 a text changed, update undone", "die:9")
        self.write("RUN.txt", b"my notes")
        self.collect(self.start())
        self.want("the program is the old one, the text the player's",
                  self.differences("old") == ["RUN.txt"] and self.read("RUN.txt") == b"my notes", ", ".join(self.differences("old")))
        self.want_tidy()

    def group_I(self):
        self.cut_short("I1 --prepare on a half-done update", "die:9")
        code = self.collect(self.start(extra=["--prepare", "--data_root=" + os.path.join(self.out, "nowhere")], headless=True))
        self.want("the old version is back first", not self.differences("old"), ", ".join(self.differences("old")))
        self.want("then the command does its own work (no game was given: it says so)", code not in (0, 77, 78), "exit code %s" % code)
        self.fresh("I2 --prepare during an exchange")
        first = self.start(update=True, press="install", swap="hold:5000", seconds=17)
        self.wait_for("_update_swap.txt")
        time.sleep(0.5)
        code = self.finished(self.start(extra=["--prepare", "--data_root=" + os.path.join(self.out, "nowhere")], headless=True))
        self.collect(first)  # (--prepare has no window)
        self.want("it ends with an error, and starts nothing", code == 1, "exit code %s" % code)
        self.want_log("it says to start again", r"The game was updated while it started\. Start it again")
        self.want_whole("new")

    def group_J(self):
        """The message boxes: none on the screen, the text in the log (RECOMP_NO_BOXES)."""
        box = r"message box \(not shown\): "
        self.fresh("J1 --update by message boxes, up to date")
        self.server.release("v0.0.1")
        code = self.collect(self.start(update=True, more={"DT_UPDATE_BOXES": "1"}))
        self.want("it ends by itself", code == 0, "exit code %s" % code)
        self.want_log("the text", box + r"You are up to date")
        self.fresh("J2 a question answered with No")
        code = self.collect(self.start(update=True, more={"DT_UPDATE_BOXES": "1"}))
        self.want_log("the question", box + r"v9\.9\.9 is available")
        self.want("nothing is installed", "Updated to" not in self.log)
        self.want_whole("old")
        self.fresh("J3 with Yes, a wrong checksum")
        self.server.release(TAG, self.zip, b"0" * 64)
        self.collect(self.start(update=True, more={"DT_UPDATE_BOXES": "1", "RECOMP_NO_BOXES": "yes"}))
        self.want_log("the failed install says why", box + r"The download does not match its checksum; nothing was changed")
        self.want_whole("old")
        self.want_tidy()
        self.fresh("J4 with Yes, to the end")
        self.collect(self.start(update=True, more={"DT_UPDATE_BOXES": "1", "RECOMP_NO_BOXES": "yes"}))
        self.want_log("it is installed", box + r"Updated to v9\.9\.9")
        self.want("the new program came up, and not into the set-up window", "settings menu is in use" in self.log)
        self.want_whole("new")
        self.want_tidy()
        self.fresh("J5 a launch that fails")
        bad = os.path.join(self.out, "bad game")
        os.makedirs(bad, exist_ok=True)
        with open(os.path.join(bad, "default.xex"), "wb") as f:
            f.write(b"no game " * 1000)
        # by RECOMP_NO_BOXES alone; and past a port's own look at the game's files, which would end it before the loader
        code = self.collect(self.start(game=bad, more={"RECOMP_UPDATE_TEST_URL": "", "DT_ANY_GAME_FILES": "1"}))
        self.want("it ends by itself", code not in (0, None), "exit code %s" % code)
        self.want_log("the text", box + r"Failed to load XEX")
        self.cut_short("J6 an unfinished update that cannot be put right", "die:9")
        os.remove(self.path("part_a.dll.old"))
        self.write("part_a.dll", b"torn")
        code = self.collect(self.start(more={"RECOMP_UPDATE_TEST_URL": ""}))
        self.want("it ends by itself", code == 1, "exit code %s" % code)
        self.want_log("the text", box + r"An update of the game was cut short")
        self.fresh("J7 with Yes, a stand-in spelled wrong")
        self.collect(self.start(update=True, more={"DT_UPDATE_BOXES": "1", "RECOMP_NO_BOXES": "yes",
                                                   "RECOMP_UPDATE_TEST_URL": self.server.url.replace("127.0.0.1", "localhost")}))
        self.want_log("the check refuses", box + r"Could not check for updates: RECOMP_UPDATE_TEST_URL is not")
        self.want("nothing is installed", "Updated to" not in self.log and not self.server.requests)
        self.want_whole("old")

    def group_K(self):
        """The two libraries of a port that ships the shader compiler. Real libraries of Windows' under those names, with a tail
        that tells the versions apart, so that nothing breaks should one be loaded."""
        names = ("dxcompiler.dll", "dxil.dll")
        with open(os.path.join(os.environ["SystemRoot"], "System32", "version.dll"), "rb") as f:
            real = f.read()

        def both(version):
            return all(self.read(n) == real + version for n in names)

        for case, in_bundle in (("K1 in the install and in the new version", True), ("K2 in the install, not in the new version", False)):
            path = os.path.join(self.out, "bundle_k.zip")
            shutil.copyfile(os.path.join(self.out, "bundle.zip"), path)
            if in_bundle:
                with zipfile.ZipFile(path, "a") as z:
                    for n in names:
                        z.writestr(PREFIX + TAG + "/" + n, real + b"new")
            with open(path, "rb") as f:
                data = f.read()
            wanted = b"new" if in_bundle else b"old"
            for how, swap in (("whole", ""), ("killed half-way", "die:9"), ("killed at the exe", "die:16" if in_bundle else "die:12")):
                self.fresh(case + ", " + how)
                self.server.release(TAG, data, hashlib.sha256(data).hexdigest().encode())
                for n in names:
                    self.write(n, real + b"old")
                self.install(swap=swap, seconds=12)
                self.want("both are there at once after it", all(self.read(n) or self.read(n + ".old") for n in names))
                code = self.collect(self.start())
                self.want("the next start runs", code == 0 and "settings menu is in use" in self.log, "exit code %s" % code)
                self.want("both are there, of the right version", both(b"old" if swap else wanted))
                self.want_whole("old" if swap else "new")
                self.want_tidy()

    def group_L(self):
        """What happens to the new files after they came in, write-protected files, a folder with foreign letters, a torn list."""
        for case, swap, name in (("L1 the new exe taken away right after the exchange", "gone", EXE),
                                 ("L2 the new exe changed", "harm", EXE), ("L3 a new library changed", "harmdll", "part_new.dll")):
            self.fresh(case)
            self.install(swap=swap, seconds=16)
            self.want_log("it is noticed and undone", r"update install: %s was gone or changed right after .*the old files are back, "
                                                      r"nothing was changed" % re.escape(name))
            self.want_whole("old")
            self.want_tidy()
            self.want_start("old")
        self.fresh("L4 the new exe taken away before Restart now")
        self.install(press="install,restart", swap="late", seconds=20)
        self.want_log("the player is told", r"update restart: The new version could not be started .*is back in its place")
        self.want_whole("old")
        self.want_tidy()
        self.want_start("old")
        self.fresh("L5 the same by message boxes")
        self.collect(self.start(update=True, swap="late", more={"DT_UPDATE_BOXES": "1", "RECOMP_NO_BOXES": "yes"}))
        self.want_log("the player is told", r"message box \(not shown\): The new version could not be started .*is back in its place")
        self.want_whole("old")
        self.want_start("old")
        protected = ("RUN.txt", "part_a.dll", EXE)
        self.fresh("L6 write-protected files")
        for name in protected:
            os.chmod(self.path(name), 0o444)
        self.install(swap="onestep", seconds=14)
        self.want_log("they are replaced in one step all the same", r"update install: Updated to")
        self.want_whole("new")
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        self.fresh("L7 write-protected files, an install that fails")
        for name in protected:
            os.chmod(self.path(name), 0o444)
        handle = self.hold("part_b.dll", 1)
        self.install(seconds=16)
        kernel32.CloseHandle(handle)
        self.want_log("everything goes back", r"part_b\.dll could not be .*the old files are back, nothing was changed")
        self.want("they are write-protected again", not any(os.access(self.path(n), os.W_OK) for n in protected))
        self.want_whole("old")
        self.want_tidy()
        for name in protected:
            os.chmod(self.path(name), 0o666)
        plain = self.inst
        self.inst = os.path.join(self.out, "inst \u65e5\u672c \u0416")
        self.fresh("L8 a folder with letters of other languages")
        self.install(seconds=14)
        self.want_log("the install finishes", r"update install: Updated to")
        self.want_whole("new")
        self.want_start("new", r"the update to v9\.9\.9 is whole")
        shutil.rmtree(self.inst)
        self.inst = plain
        self.cut_short("L9 a torn list with old files beside it", "die:9")
        lines = self.read("_update_swap.txt").split(b"\n")
        self.write("_update_swap.txt", b"\n".join(lines[:-3]))
        self.want_stop(r"an update's list is not whole, and .*\.old is there", "Unpack the game's download")
        self.want("nothing was removed", self.read("part_a.dll.old") == content("part_a.dll", "old"))
        self.unpack_over()
        os.remove(self.path("_update_swap.txt"))
        self.want_start("new", tidy=False)
        self.fresh("L10 an old file is gone when everything has to go back")
        self.install(swap="gone,lostold", seconds=18)
        self.want_log("it does not say that all is well", r"not every old file could be put back; start the game again")
        self.want("the old exe is back, the list stays", self.read(EXE) and digest(self.path(EXE)) == self.versions["old"][EXE]
                  and self.read("_update_swap.txt"))
        self.want_stop(r"part_b\.dll is there neither whole and new nor whole and old", "Unpack the game's download")
        self.unpack_over()
        self.want_start("new", r"the update to v9\.9\.9 is whole", kept=False)
        self.fresh("L11 a write-protected library that cannot be put back at once")
        os.chmod(self.path("part_a.dll"), 0o444)
        old_b = self.hold("part_b.dll", 1)  # the install fails at this one
        first = self.start(update=True, press="install", seconds=26)
        until = time.time() + 30
        while time.time() < until and self.read("part_a.dll") != content("part_a.dll", "new"):
            time.sleep(0.02)
        new_a = self.hold("part_a.dll", 1)  # and the new one of this stays where it is
        self.collect(first)
        self.want_log("the undo is not whole", r"not every old file could be put back; start the game again")
        self.want("the new file did not get the old one's write protection", self.read("part_a.dll") == content("part_a.dll", "new")
                  and os.access(self.path("part_a.dll"), os.W_OK))
        kernel32.CloseHandle(new_a)
        kernel32.CloseHandle(old_b)
        self.want_start("old", r"an update was cut short")
        self.cut_short("L12 a list that cannot be read", "die:9")
        handle = self.hold("_update_swap.txt", 0)
        self.want_stop(r"an update's list cannot be read", "If this message comes again: Unpack the game's download")
        kernel32.CloseHandle(handle)
        self.want_start("old", r"an update was cut short")

    def asking(self, press="", seconds=8, **more):
        """A start that asks the stand-in by itself; `press`: the answer to the question, "yes", "not now" or "skip"."""
        env = dict(more.pop("more", {}), DT_UPDATE_AT_START="1")
        return self.start(press=press, seconds=seconds, more=env, **more)

    def asked(self):
        """How often the stand-in was asked for the list of releases."""
        return len([p for p, _ in self.server.requests if p.endswith("/releases")])

    def want_game(self, code, question):
        """The game came up, with or without the question before it, and the old version and the player's ini are as they were."""
        self.want("the question %s" % ("came first" if question else "did not come"),
                  question == bool(re.search(r"Launcher: update question: v", self.log)))
        self.want("the game starts and ends by itself", code == 0 and "settings menu is in use" in self.log, "exit code %s" % code)
        self.want_whole("old")
        self.want("nothing is downloaded", not any(".zip" in p for p, _ in self.server.requests))

    def group_M(self):
        ini = INI.encode()
        line = r"update check at start: "
        self.fresh("M1 yes")
        self.collect(self.asking("yes", seconds=25))
        self.want_log("the question comes", r"Launcher: update question: v9\.9\.9")
        self.want_log("it is installed", r"update install: Updated to v9\.9\.9")
        self.want_log("the new version starts by itself", r"the updated program was started; closing this one")
        self.want("the game came up in it", "settings menu is in use" in self.log)
        self.want_whole("new")
        self.want_kept()
        self.want_tidy()
        self.want("daytona.ini is untouched", self.read("daytona.ini") == ini)
        self.want("one question to the stand-in", self.asked() == 1, str(self.asked()))
        self.fresh("M2 not now")
        for which in ("the first start", "the next one, which asks again"):
            self.server.requests.clear()
            self.say("   " + which)
            self.want_game(self.collect(self.asking("not now")), question=True)
            self.want("one question to the stand-in", self.asked() == 1, str(self.asked()))
            self.want("daytona.ini is untouched", self.read("daytona.ini") == ini)
        self.want_tidy()
        self.fresh("M3 skip")
        self.want_game(self.collect(self.asking("skip")), question=True)
        skipped = ini + b"\n[Updates]\nskip_version = v9.9.9\n"
        self.want("daytona.ini has the skipped version and is else as it was", self.read("daytona.ini") == skipped, repr(self.read("daytona.ini")))
        self.want_game(self.collect(self.asking("yes")), question=False)
        self.want_log("the log says why", line + r"v9\.9\.9 is out, and the player skipped it")
        self.collect(self.start(update=True))
        self.want_log("the Updates page offers it all the same", r"update check: v9\.9\.9 is available")
        self.server.release("v10.0.0", self.zip, self.sha)
        self.server.requests.clear()
        self.want_game(self.collect(self.asking("not now")), question=True)
        self.want_log("a newer one is asked about", r"Launcher: update question: v10\.0\.0")
        self.want("daytona.ini still has the skipped version", self.read("daytona.ini") == skipped)
        self.fresh("M4 yes, and the install fails")
        self.server.release(TAG, self.zip, b"0" * 64 + b"  bundle.zip\n")
        code = self.collect(self.asking("yes", seconds=14))
        self.want_log("the page says why", r"update install: .*does not match its checksum; nothing was changed")
        self.want("the window stays, and no game starts behind it", code == 0 and "settings menu is in use" not in self.log, "exit code %s" % code)
        self.want_whole("old")
        self.want_tidy()
        for case, prepare, why in (("M5 up to date", lambda: self.server.release("v0.0.1", self.zip, self.sha), r"v\S+ is newer than the newest"),
                                   ("M6 a release without its files", lambda: self.server.release(TAG), r"v9\.9\.9 is out but its files are not there yet"),
                                   ("M7 no answer in time", lambda: setattr(self.server, "late", 8), r"no answer within 3 s")):
            self.fresh(case)
            prepare()
            self.want_game(self.collect(self.asking("yes")), question=False)
            self.want_log("the log says why", line + why)
            self.want("one question to the stand-in", self.asked() == 1, str(self.asked()))
            self.want("daytona.ini is untouched", self.read("daytona.ini") == ini)
        self.fresh("M8 no network")  # port 0: the updater answers as when the name is not found, and asks nobody
        self.want_game(self.collect(self.asking("yes", more={"RECOMP_UPDATE_TEST_URL": "http://127.0.0.1:0"})), question=False)
        self.want_log("the log has one line about it", line + r"\S")
        self.fresh("M9 switched off", ini=INI + "[Updates]\ncheck_at_start = false\n")
        self.want_game(self.collect(self.asking("yes")), question=False)
        self.want_log("the log says why", line + r"none, switched off")
        self.want("nobody was asked", self.asked() == 0, str(self.asked()))
        self.fresh("M10 RecompLauncher updates the game")
        self.want_game(self.collect(self.asking("yes", more={"RECOMPLAUNCHER": "1"})), question=False)
        self.want_log("the log says why", line + r"none, RecompLauncher")
        self.want("nobody was asked", self.asked() == 0, str(self.asked()))
        self.fresh("M11 a run nobody watches")
        self.want_game(self.collect(self.start(press="yes")), question=False)
        self.want_log("the log says why", line + r"none, a run nobody watches")
        self.want("nobody was asked", self.asked() == 0, str(self.asked()))
        self.fresh("M12 --update asks by itself, once")
        self.collect(self.asking("not now", update=True))
        self.want_log("the page has its answer", r"update check: v9\.9\.9 is available")
        self.want("no question", "update question" not in self.log)
        self.want("one question to the stand-in", self.asked() == 1, str(self.asked()))
        self.fresh("M13 the window closed while the start waits")
        self.server.late = 8
        process = self.asking("yes", seconds=20)
        self.wait_requests(1)
        until, closed = time.time() + 2, False
        while time.time() < until and not closed:
            closed = self.close_window(process)
            time.sleep(0.05)
        began = time.time()
        code = self.collect(process)
        self.want("the window was there to be closed", closed)
        self.want("it ends at once", code == 0 and time.time() - began < 4, "exit code %s, %.1f s" % (code, time.time() - began))
        self.want_log("the start was waiting", line + r"waiting for the answer")
        self.want("no game starts", "settings menu is in use" not in self.log)

    def run(self):
        for letter in "ABCDEFGHIJKLM":
            if not self.args.only or letter in self.args.only.upper():
                self.say("== " + letter)
                getattr(self, "group_" + letter)()
        self.wait_ended()
        self.say("UPDATE CHECK: %s  (%d pass, %d fail, in %d cases)" % ("PASS" if not self.failed else "FAIL", self.passed, self.failed,
                                                                       len(self.cases)))
        return (0 if self.failed else 1) if self.args.broken else (1 if self.failed else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser.add_argument("--cur", required=True)
    parser.add_argument("--new", required=True)
    parser.add_argument("--third")
    parser.add_argument("--game", required=True)
    parser.add_argument("--out", default=os.path.join(root, "out", "update_check"))
    parser.add_argument("--only", default="")
    parser.add_argument("--broken", action="store_true")
    args = parser.parse_args()
    if os.name != "nt":
        sys.exit("Windows only: nothing is installed elsewhere")
    args.game = os.path.abspath(args.game)
    for path, version in ((args.new, b"9.9.9"), (args.third, b"8.8.8")):
        if path and b"Daytona USA v" + version not in open(path, "rb").read():
            sys.exit("%s does not call itself %s" % (path, version.decode()))
    if b"RECOMP_NO_BOXES" not in open(args.cur, "rb").read():
        sys.exit("%s would put message boxes on the screen" % args.cur)
    if not os.path.isfile(os.path.join(args.game, "default.xex")):
        sys.exit("no default.xex in " + args.game)
    # Never start a program that loads a graphics driver from a very long path: one has been seen to take the whole PC down.
    if len(os.path.abspath(args.out).encode("utf-8")) > 180 or not os.path.abspath(args.out).isascii():
        sys.exit("--out has to be a short, plain path")
    if os.path.isdir(args.out) and os.listdir(args.out) and not os.path.isfile(os.path.join(args.out, MARK)):
        sys.exit("%s is not a folder of this script's; it is not touched" % args.out)
    if os.path.isdir(args.out):
        remove_tree(args.out)
    os.makedirs(args.out)
    open(os.path.join(args.out, MARK), "w").close()
    sys.exit(Check(args).run())


if __name__ == "__main__":
    main()
