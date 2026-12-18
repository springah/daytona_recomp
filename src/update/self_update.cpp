/**
 * @file        self_update.cpp
 * @brief       See self_update.h. SHARED between the recomp ports: keep the copies identical.
 */
#include "update/self_update.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// windows.h has to come first: the others use its types.
// clang-format off
#include <windows.h>

#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>
// clang-format on
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>

extern char** environ;
#endif

namespace recomp::update {

namespace {

constexpr const char* kWorkFolder = "_update_tmp";
constexpr const char* kOldSuffix = ".old";            // a replaced file, moved aside until the next start
constexpr const char* kOldList = "_update_old.txt";   // their names, one per line, relative to the exe folder
constexpr const char* kTestUrlVariable = "RECOMP_UPDATE_TEST_URL";
constexpr size_t kListLimit = 4 * 1024 * 1024;  // the list of releases is a few hundred kB at most

struct Version {
  int part[3] = {0, 0, 0};
  bool prerelease = false;
  int pre_number = 0;
};

Version ParseVersion(const std::string& text) {
  Version v;
  size_t i = 0;
  while (i < text.size() && !std::isdigit(static_cast<unsigned char>(text[i]))) {
    ++i;  // "v"
  }
  for (int k = 0; k < 3 && i < text.size(); ++k) {
    int n = 0;
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
      n = n * 10 + (text[i] - '0');
      ++i;
    }
    v.part[k] = n;
    if (i < text.size() && text[i] == '.') {
      ++i;
    } else {
      break;
    }
  }
  // Anything after the three numbers makes it a pre-release: "-rc1", and also
  // "rc1" or "b2" written straight on (v1.3.0rc1), which until 2026-12-18 read
  // as the full v1.3.0.
  if (i < text.size()) {
    v.prerelease = true;
    while (i < text.size() && !std::isdigit(static_cast<unsigned char>(text[i]))) {
      ++i;
    }
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
      v.pre_number = v.pre_number * 10 + (text[i] - '0');
      ++i;
    }
  }
  return v;
}

// -1, 0, 1 on the three numbers alone.
int CompareNumbers(const std::string& a, const std::string& b) {
  const Version va = ParseVersion(a), vb = ParseVersion(b);
  for (int k = 0; k < 3; ++k) {
    if (va.part[k] != vb.part[k]) {
      return va.part[k] < vb.part[k] ? -1 : 1;
    }
  }
  return 0;
}

bool SafeTag(const std::string& tag) {
  if (tag.empty() || tag.size() > 64) {
    return false;
  }
  for (char c : tag) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '_') {
      return false;
    }
  }
  return true;
}

bool SafeName(const std::string& name) {
  if (name.empty() || name.size() > 64) {
    return false;
  }
  for (char c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '_') {
      return false;
    }
  }
  return true;
}

// Every string value of `key` in `json`, in order. A small scan, no JSON library: the values wanted here (tags,
// URLs) hold no escaped quote.
std::vector<std::string> StringValues(const std::string& json, const std::string& key) {
  std::vector<std::string> values;
  const std::string quoted = "\"" + key + "\"";
  size_t i = 0;
  while ((i = json.find(quoted, i)) != std::string::npos) {
    i += quoted.size();
    size_t j = i;
    while (j < json.size() && std::isspace(static_cast<unsigned char>(json[j]))) {
      ++j;
    }
    if (j >= json.size() || json[j] != ':') {
      continue;
    }
    ++j;
    while (j < json.size() && std::isspace(static_cast<unsigned char>(json[j]))) {
      ++j;
    }
    if (j >= json.size() || json[j] != '"') {
      continue;
    }
    const size_t end = json.find('"', j + 1);
    if (end == std::string::npos) {
      break;
    }
    values.push_back(json.substr(j + 1, end - j - 1));
    i = end + 1;
  }
  return values;
}

// The tags of the full releases in GitHub's release list, in order: a release marked as a pre-release
// or a draft is left out, and so is a tag with a suffix after its three numbers (v1.3.0-rc1), however
// it is marked. Until 2026-12-18 every tag in the list counted, and the comparison with this build's
// own version looked at the numbers alone: a release candidate published for testers would have been
// offered to every player as "v1.3.0-rc1 is available", and installed.
//
// Each release object of the list names its tag before its "draft" and "prerelease" flags, and those
// before its assets and its text, so the first of each KEY after a tag and before the next tag is that
// release's own. A key, not the same word as a value: a release or a branch named "prerelease" comes
// between the tag and the flags, and is passed over because no colon follows it.
std::vector<std::string> FullReleaseTags(const std::string& json) {
  const auto flag_after = [&json](const char* key, size_t from, size_t until) {
    const std::string quoted = std::string("\"") + key + "\"";
    for (size_t i = json.find(quoted, from); i != std::string::npos && i < until;
         i = json.find(quoted, i + quoted.size())) {
      size_t j = i + quoted.size();
      while (j < json.size() && std::isspace(static_cast<unsigned char>(json[j]))) {
        ++j;
      }
      if (j >= json.size() || json[j] != ':') {
        continue;  // the word as a value
      }
      ++j;
      while (j < json.size() && std::isspace(static_cast<unsigned char>(json[j]))) {
        ++j;
      }
      return json.compare(j, 4, "true") == 0;
    }
    return false;
  };
  std::vector<std::string> tags;
  const std::string tag_key = "\"tag_name\"";
  size_t at = json.find(tag_key);
  while (at != std::string::npos) {
    const size_t next = json.find(tag_key, at + tag_key.size());
    const size_t until = next == std::string::npos ? json.size() : next;
    const std::vector<std::string> one = StringValues(json.substr(at, until - at), "tag_name");
    if (!one.empty() && !flag_after("prerelease", at, until) && !flag_after("draft", at, until) &&
        !ParseVersion(one.front()).prerelease) {
      tags.push_back(one.front());
    }
    at = next;
  }
  return tags;
}

// "" for the real service, else the local test server's base (http://127.0.0.1:<port>, nothing else).
std::string TestBase() {
#ifdef _WIN32
  char value[64] = {};
  const DWORD n = GetEnvironmentVariableA(kTestUrlVariable, value, sizeof(value));
  if (n == 0 || n >= sizeof(value)) {
    return {};
  }
#else
  const char* value = std::getenv(kTestUrlVariable);
  if (value == nullptr) {
    return {};
  }
#endif
  const std::string text(value);
  const std::string prefix = "http://127.0.0.1:";
  if (text.rfind(prefix, 0) != 0 || text.size() == prefix.size() || text.size() > prefix.size() + 5) {
    return {};
  }
  for (size_t i = prefix.size(); i < text.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
      return {};
    }
  }
  return text;
}

std::string ApiUrl(const Config& config) {
  const std::string test = TestBase();
  return (test.empty() ? std::string("https://api.github.com") : test) + "/repos/" + config.owner + "/" + config.repo +
         "/releases?per_page=20";
}

std::string DownloadPrefix(const Config& config) {
  const std::string test = TestBase();
  return (test.empty() ? std::string("https://github.com") : test) + "/" + config.owner + "/" + config.repo +
         "/releases/download/";
}

std::string PageUrl(const Config& config, const std::string& tag) {
  return "https://github.com/" + config.owner + "/" + config.repo + "/releases/tag/" + tag;
}

void SetStage(Progress* progress, const char* stage) {
  if (progress) {
    std::lock_guard<std::mutex> lock(progress->mutex);
    progress->stage = stage;
  }
}

#ifdef _WIN32

std::wstring Widen(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(size_t(n > 0 ? n - 1 : 0), L'\0');
  if (n > 0) {
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  }
  return w;
}

struct Internet {
  HINTERNET h = nullptr;
  ~Internet() {
    if (h) {
      WinHttpCloseHandle(h);
    }
  }
};

struct FileHandle {
  HANDLE h = INVALID_HANDLE_VALUE;
  ~FileHandle() {
    if (h != INVALID_HANDLE_VALUE) {
      CloseHandle(h);
    }
  }
};

// GET `url` (http or https). The body goes to `body` (at most `body_limit` bytes) or, when `file` is given, to that
// file with `progress` counting. False with `error` set; `status` is the HTTP status when there was an answer.
bool HttpGet(const std::string& url, const std::string& user_agent, const wchar_t* accept, std::string* body,
             size_t body_limit, const std::filesystem::path* file, Progress* progress, long& status,
             std::string& error) {
  status = 0;
  bool secure = false;
  std::string rest;
  if (url.rfind("https://", 0) == 0) {
    secure = true;
    rest = url.substr(8);
  } else if (url.rfind("http://", 0) == 0) {
    rest = url.substr(7);
  } else {
    error = "not an http address";
    return false;
  }
  const size_t slash = rest.find('/');
  std::string host = rest.substr(0, slash);
  const std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
  INTERNET_PORT port = secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
  if (const size_t colon = host.find(':'); colon != std::string::npos) {
    port = static_cast<INTERNET_PORT>(std::atoi(host.c_str() + colon + 1));
    host.resize(colon);
  }

  Internet session, connect, request;
  session.h = WinHttpOpen(Widen(user_agent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session.h) {
    error = "WinHTTP is unavailable (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  WinHttpSetTimeouts(session.h, 10000, 10000, 15000, file ? 30000 : 15000);
  connect.h = WinHttpConnect(session.h, Widen(host).c_str(), port, 0);
  if (!connect.h) {
    error = "cannot reach " + host + " (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  request.h = WinHttpOpenRequest(connect.h, L"GET", Widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
  if (!request.h) {
    error = "the request could not be made (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  std::wstring headers = L"Accept: ";
  headers += accept;
  if (!WinHttpSendRequest(request.h, headers.c_str(), DWORD(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.h, nullptr)) {
    const DWORD e = GetLastError();
    error = e == ERROR_WINHTTP_TIMEOUT             ? "no answer from " + host + " (timed out)"
            : e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "cannot reach " + host + " (offline?)"
            : e == ERROR_WINHTTP_CANNOT_CONNECT    ? "cannot connect to " + host
                                                   : "the request failed (error " + std::to_string(e) + ")";
    return false;
  }
  DWORD code = 0, code_size = sizeof(code);
  WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                      &code, &code_size, WINHTTP_NO_HEADER_INDEX);
  status = static_cast<long>(code);
  if (status != 200) {
    return true;  // the caller words the status
  }

  FileHandle out;
  if (file) {
    out.h = CreateFileW(file->c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out.h == INVALID_HANDLE_VALUE) {
      error = "cannot write the download (error " + std::to_string(GetLastError()) + ")";
      return false;
    }
    if (progress) {
      wchar_t length_text[32] = {};
      DWORD length_size = sizeof(length_text);
      if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length_text,
                              &length_size, WINHTTP_NO_HEADER_INDEX)) {
        progress->total.store(_wcstoui64(length_text, nullptr, 10));
      }
      progress->done.store(0);
    }
  }
  std::vector<char> chunk(256 * 1024);
  for (;;) {
    if (progress && progress->cancel.load()) {
      error = "cancelled";
      return false;
    }
    DWORD read = 0;
    if (!WinHttpReadData(request.h, chunk.data(), static_cast<DWORD>(chunk.size()), &read)) {
      error = "the download broke off (error " + std::to_string(GetLastError()) + ")";
      return false;
    }
    if (read == 0) {
      break;
    }
    if (file) {
      DWORD written = 0;
      if (!WriteFile(out.h, chunk.data(), read, &written, nullptr) || written != read) {
        error = "cannot write the download (disk full?)";
        return false;
      }
      if (progress) {
        progress->done.fetch_add(read);
      }
    } else if (body) {
      if (body->size() + read > body_limit) {
        error = "the answer is larger than expected";
        return false;
      }
      body->append(chunk.data(), read);
    }
  }
  return true;
}

// Lower-case hex SHA-256 of a file, or "" on failure.
std::string Sha256OfFile(const std::filesystem::path& path, Progress* progress) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  std::string hex;
  FileHandle in;
  in.h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                     nullptr);
  if (in.h == INVALID_HANDLE_VALUE) {
    return hex;
  }
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
    return hex;
  }
  if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
    std::vector<unsigned char> buffer(1024 * 1024);
    bool ok = true;
    for (;;) {
      DWORD read = 0;
      if (!ReadFile(in.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
        ok = false;
        break;
      }
      if (read == 0) {
        break;
      }
      if (BCryptHashData(hash, buffer.data(), read, 0) < 0 || (progress && progress->cancel.load())) {
        ok = false;
        break;
      }
    }
    unsigned char digest[32] = {};
    if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
      static const char* kHex = "0123456789abcdef";
      for (unsigned char byte : digest) {
        hex.push_back(kHex[byte >> 4]);
        hex.push_back(kHex[byte & 15]);
      }
    }
    BCryptDestroyHash(hash);
  }
  BCryptCloseAlgorithmProvider(algorithm, 0);
  return hex;
}

// Unpacks a zip with Windows' own tar.exe (bsdtar; part of Windows 10 1803 and later).
bool Unpack(const std::filesystem::path& zip, const std::filesystem::path& dest, Progress* progress,
            std::string& error) {
  wchar_t system_dir[MAX_PATH] = {};
  if (!GetSystemDirectoryW(system_dir, MAX_PATH)) {
    error = "the Windows folder was not found";
    return false;
  }
  const std::filesystem::path tar = std::filesystem::path(system_dir) / L"tar.exe";
  std::error_code ec;
  if (!std::filesystem::exists(tar, ec)) {
    error = "this Windows has no tar.exe to unpack the download with";
    return false;
  }
  std::wstring command = L"\"" + tar.wstring() + L"\" -xf \"" + zip.wstring() + L"\" -C \"" + dest.wstring() + L"\"";
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  if (!CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                      &startup, &process)) {
    error = "tar.exe could not be started (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  bool cancelled = false;
  while (WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT) {
    if (progress && progress->cancel.load()) {
      TerminateProcess(process.hProcess, 1);
      cancelled = true;
    }
  }
  DWORD exit_code = 1;
  GetExitCodeProcess(process.hProcess, &exit_code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  if (cancelled) {
    error = "cancelled";
    return false;
  }
  if (exit_code != 0) {
    error = "the download could not be unpacked (tar.exe exit code " + std::to_string(exit_code) + ")";
    return false;
  }
  return true;
}

bool LooksLikeProgram(const std::filesystem::path& exe) {
  std::error_code ec;
  if (std::filesystem::file_size(exe, ec) < 1024 * 1024 || ec) {
    return false;
  }
  FileHandle in;
  in.h = CreateFileW(exe.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  char magic[2] = {};
  DWORD read = 0;
  return in.h != INVALID_HANDLE_VALUE && ReadFile(in.h, magic, 2, &read, nullptr) && read == 2 && magic[0] == 'M' &&
         magic[1] == 'Z';
}

bool SameName(std::string a, std::string b) {
  auto lower = [](std::string& s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  };
  lower(a);
  lower(b);
  return a == b;
}

// The list of releases as GitHub's JSON. False with `error` set; `status` is the HTTP status when there was an answer.
bool FetchReleaseList(const Config& config, std::string& body, long& status, std::string& error) {
  return HttpGet(ApiUrl(config), config.product + "/" + config.current_version, L"application/vnd.github+json", &body,
                 kListLimit, nullptr, nullptr, status, error);
}

#else  // Linux and macOS: the check only, asked through the system's own curl; nothing is downloaded or installed.

// The environment for a program of the system (curl, the browser's opener): this one's, without this program's own
// folder in LD_LIBRARY_PATH. A bundle's start script puts that folder there so that the game finds its own libraries,
// and a system program must not load those in place of the system's.
std::vector<std::string> SystemEnvironment() {
  std::vector<std::string> out;
  std::error_code ec;
  std::filesystem::path own;
#ifdef __linux__
  own = std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
  const std::string key = "LD_LIBRARY_PATH=";
  for (char** e = environ; e != nullptr && *e != nullptr; ++e) {
    std::string entry(*e);
    if (!own.empty() && entry.rfind(key, 0) == 0) {
      std::string kept;
      size_t i = key.size();
      while (i <= entry.size()) {
        size_t colon = entry.find(':', i);
        if (colon == std::string::npos) {
          colon = entry.size();
        }
        const std::string dir = entry.substr(i, colon - i);
        i = colon + 1;
        if (dir.empty()) {
          continue;
        }
        std::error_code dir_ec;
        if (std::filesystem::weakly_canonical(dir, dir_ec) == own && !dir_ec) {
          continue;
        }
        kept += (kept.empty() ? "" : ":") + dir;
      }
      if (kept.empty()) {
        continue;
      }
      entry = key + kept;
    }
    out.push_back(std::move(entry));
  }
  return out;
}

struct ChildResult {
  bool started = false;    // false: the program is not on this system (or could not be started)
  bool timed_out = false;  // it was stopped after `timeout`
  bool too_large = false;  // it was stopped after writing more than `limit` bytes
  int exit_code = -1;      // its exit code when it ended by itself
};

// Starts `arguments` (the first is the program, looked up on PATH; no shell is involved) with nothing to read and its
// error output thrown away. With `output`, its standard output is collected (at most `limit` bytes) and the call
// waits for it to end, at most `timeout`; it is killed after that. Without `output` the program is left to run and
// the call returns at once.
ChildResult RunSystemProgram(const std::vector<std::string>& arguments, std::string* output, size_t limit,
                             std::chrono::milliseconds timeout) {
  ChildResult result;
  if (arguments.empty()) {
    return result;
  }
  std::vector<char*> argv;
  for (const std::string& a : arguments) {
    argv.push_back(const_cast<char*>(a.c_str()));
  }
  argv.push_back(nullptr);
  const std::vector<std::string> environment = SystemEnvironment();
  std::vector<char*> envp;
  for (const std::string& e : environment) {
    envp.push_back(const_cast<char*>(e.c_str()));
  }
  envp.push_back(nullptr);

  int out_pipe[2] = {-1, -1};
  if (output != nullptr) {
    if (pipe(out_pipe) != 0) {
      return result;
    }
    fcntl(out_pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(out_pipe[1], F_SETFD, FD_CLOEXEC);
  }
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  if (output != nullptr) {
    posix_spawn_file_actions_adddup2(&actions, out_pipe[1], STDOUT_FILENO);
  } else {
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  }
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  pid_t pid = -1;
  const int spawn_error = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), envp.data());
  posix_spawn_file_actions_destroy(&actions);
  if (output != nullptr) {
    close(out_pipe[1]);
  }
  if (spawn_error != 0) {
    if (output != nullptr) {
      close(out_pipe[0]);
    }
    return result;
  }
  result.started = true;
  if (output == nullptr) {
    // Left to run; only collected when it ends, so that it does not stay behind as a dead process.
    std::thread([pid] {
      int status = 0;
      while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
      }
    }).detach();
    return result;
  }

  const auto deadline = std::chrono::steady_clock::now() + timeout;
  char chunk[16 * 1024];
  for (;;) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    if (left <= 0) {
      result.timed_out = true;
      break;
    }
    pollfd fd = {out_pipe[0], POLLIN, 0};
    const int ready = poll(&fd, 1, static_cast<int>(std::min<long long>(left, 250)));
    if (ready < 0 && errno != EINTR) {
      break;
    }
    if (ready <= 0) {
      continue;
    }
    const ssize_t n = read(out_pipe[0], chunk, sizeof(chunk));
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      break;  // it closed its output: it has ended, or is about to
    }
    if (output->size() + static_cast<size_t>(n) > limit) {
      result.too_large = true;
      break;
    }
    output->append(chunk, static_cast<size_t>(n));
  }
  close(out_pipe[0]);
  if (result.timed_out || result.too_large) {
    kill(pid, SIGKILL);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (!result.timed_out && !result.too_large && WIFEXITED(status)) {
    result.exit_code = WEXITSTATUS(status);
  }
  // A C library that cannot say "no such program" from the start itself reports it as exit code 127.
  if (result.exit_code == 127 && output->empty()) {
    result.started = false;
  }
  return result;
}

// The list of releases as GitHub's JSON, asked through curl (part of SteamOS, every desktop Linux and macOS): one
// GET, no cookie, no token, nothing written to disk. False with `error` set; `status` is the HTTP status when there
// was an answer.
bool FetchReleaseList(const Config& config, std::string& body, long& status, std::string& error) {
  status = 0;
  const std::string url = ApiUrl(config);
  const bool test = !TestBase().empty();
  const std::string host = test ? "the test server" : "api.github.com";
  // curl writes the answer, then a line of its own with the HTTP status.
  const std::vector<std::string> arguments = {
      "curl",
      "--silent",
      "--location",
      "--max-redirs",
      "3",
      "--proto",
      test ? "=http" : "=https",
      "--proto-redir",
      test ? "=http" : "=https",
      "--connect-timeout",
      "10",
      "--max-time",
      "15",
      "--user-agent",
      config.product + "/" + config.current_version,
      "--header",
      "Accept: application/vnd.github+json",
      "--write-out",
      "\\n%{http_code}",
      url,
  };
  std::string output;
  const ChildResult child = RunSystemProgram(arguments, &output, kListLimit + 16, std::chrono::seconds(20));
  if (!child.started) {
    error = "this system has no curl program to ask GitHub with";
    return false;
  }
  if (child.too_large) {
    error = "the answer is larger than expected";
    return false;
  }
  if (child.timed_out || child.exit_code == 28) {
    error = "no answer from " + host + " (timed out)";
    return false;
  }
  if (child.exit_code == 6) {
    error = "cannot reach " + host + " (offline?)";
    return false;
  }
  if (child.exit_code == 7) {
    error = "cannot connect to " + host;
    return false;
  }
  if (child.exit_code != 0) {
    error = "the request failed (curl " +
            (child.exit_code < 0 ? std::string("was stopped") : "error " + std::to_string(child.exit_code)) + ")";
    return false;
  }
  const size_t last_line = output.rfind('\n');
  if (last_line == std::string::npos) {
    error = "curl gave no answer";
    return false;
  }
  status = std::atol(output.c_str() + last_line + 1);
  body.assign(output, 0, last_line);
  return true;
}

#endif  // _WIN32

Release RunCheck(const Config& config) {
  Release release;
  if (!SafeName(config.owner) || !SafeName(config.repo)) {
    release.message = "Could not check for updates: this build names no repository";
    return release;
  }
  std::string body, error;
  long status = 0;
  if (!FetchReleaseList(config, body, status, error)) {
    release.message = "Could not check for updates: " + error;
    return release;
  }
  if (status == 404) {
    release.message = "Could not check for updates: this project's releases are not public";
    return release;
  }
  if (status == 403 || status == 429) {
    release.message = "Could not check for updates: GitHub refused for now (rate limit); try again later";
    return release;
  }
  if (status != 200) {
    release.message = "Could not check for updates: the server answered HTTP " + std::to_string(status);
    return release;
  }
  std::string best;
  for (const std::string& tag : FullReleaseTags(body)) {
    if (SafeTag(tag) && (best.empty() || CompareVersions(tag, best) > 0)) {
      best = tag;
    }
  }
  if (best.empty()) {
    release.message = "Could not check for updates: no release is published yet";
    return release;
  }
  release.tag = best;
  release.page_url = PageUrl(config, best);
#ifdef _WIN32
  // Only Windows installs; elsewhere the two stay empty and the player is sent to the release page.
  const std::string zip_url = DownloadPrefix(config) + best + "/" + config.asset_prefix + best + ".zip";
  for (const std::string& url : StringValues(body, "browser_download_url")) {
    if (url == zip_url) {
      release.zip_url = url;
    } else if (url == zip_url + ".sha256") {
      release.sha_url = url;
    }
  }
#endif
  if (CompareNumbers(config.current_version, best) < 0) {
    release.status = Release::Status::kNewer;
    release.message = best + " is available (this is v" + config.current_version + ")";
  } else {
    release.status = Release::Status::kUpToDate;
    release.message = "You are up to date (v" + config.current_version + "; the newest release is " + best + ")";
  }
  return release;
}

InstallResult RunInstall(const Config& config, const Release& release, const std::filesystem::path& exe_dir,
                         Progress* progress) {
  InstallResult result;
#ifdef _WIN32
  namespace fs = std::filesystem;
  const std::string prefix = DownloadPrefix(config);
  if (release.zip_url.rfind(prefix, 0) != 0 || release.sha_url.rfind(prefix, 0) != 0) {
    result.message = "This release has no download with a checksum for this build; get it from the release page";
    return result;
  }
  const fs::path exe = exe_dir / fs::path(Widen(config.exe_name));
  const fs::path work = exe_dir / kWorkFolder;
  const fs::path zip = work / "bundle.zip";
  const fs::path unpacked = work / "new";
  std::error_code ec;
  fs::remove_all(work, ec);
  fs::create_directories(unpacked, ec);
  if (ec) {
    result.message = "Cannot write next to the game (" + ec.message() + "); is the folder read-only?";
    return result;
  }
  struct WorkRemover {
    fs::path path;
    ~WorkRemover() {
      std::error_code ignored;
      fs::remove_all(path, ignored);
    }
  } remover{work};
  const std::string agent = config.product + "/" + config.current_version;
  std::string error;
  long status = 0;

  // The checksum first: without it nothing is installed.
  SetStage(progress, "Downloading");
  std::string sha_text;
  if (!HttpGet(release.sha_url, agent, L"*/*", &sha_text, 4096, nullptr, nullptr, status, error) || status != 200) {
    result.message =
        "The checksum could not be downloaded: " + (error.empty() ? "HTTP " + std::to_string(status) : error);
    return result;
  }
  std::string expected;
  for (char c : sha_text) {
    if (!std::isxdigit(static_cast<unsigned char>(c))) {
      break;
    }
    expected.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  }
  if (expected.size() != 64) {
    result.message = "The release's checksum file is not a SHA-256";
    return result;
  }
  if (!HttpGet(release.zip_url, agent, L"*/*", nullptr, 0, &zip, progress, status, error) || status != 200) {
    result.message = error == "cancelled"
                         ? "Cancelled; nothing was changed"
                         : "The download failed: " + (error.empty() ? "HTTP " + std::to_string(status) : error);
    return result;
  }
  SetStage(progress, "Checking");
  const std::string actual = Sha256OfFile(zip, progress);
  if (actual != expected) {
    result.message = progress && progress->cancel.load()
                         ? "Cancelled; nothing was changed"
                         : "The download does not match its checksum; nothing was changed";
    return result;
  }
  SetStage(progress, "Unpacking");
  if (!Unpack(zip, unpacked, progress, error)) {
    result.message = error == "cancelled" ? "Cancelled; nothing was changed" : "Update failed: " + error;
    return result;
  }
  fs::path new_exe;
  for (fs::recursive_directory_iterator it(unpacked, ec), end; !ec && it != end; it.increment(ec)) {
    if (it->is_regular_file(ec) && SameName(it->path().filename().string(), config.exe_name)) {
      new_exe = it->path();
      break;
    }
  }
  if (new_exe.empty() || !LooksLikeProgram(new_exe)) {
    result.message = "The download holds no " + config.exe_name + "; nothing was changed";
    return result;
  }
  if (progress && progress->cancel.load()) {
    result.message = "Cancelled; nothing was changed";
    return result;
  }

  // From here the folder changes. A running program and the DLLs it has loaded cannot be overwritten, but they can
  // be renamed: every file the bundle replaces is first moved aside as <name>.old, then the new one is moved in. If
  // any step fails, everything goes back as it was.
  SetStage(progress, "Installing");
  const fs::path bundle_root = new_exe.parent_path();
  struct Item {
    fs::path source, target, aside;
    bool moved_aside = false;
    bool placed = false;
  };
  std::vector<Item> items;
  for (fs::recursive_directory_iterator it(bundle_root, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code file_ec;
    if (!it->is_regular_file(file_ec)) {
      continue;
    }
    const fs::path relative = fs::relative(it->path(), bundle_root, file_ec);
    if (file_ec || relative.empty()) {
      continue;
    }
    const fs::path target = exe_dir / relative;
    bool kept = false;
    for (const std::string& keep : config.keep) {
      kept = kept || SameName(relative.generic_string(), keep);
    }
    if (kept && fs::exists(target, file_ec)) {
      continue;  // the player's own copy stays
    }
    fs::path aside = target;
    aside += kOldSuffix;
    items.push_back({it->path(), target, aside});
  }
  const auto undo = [&items]() {
    std::error_code undo_ec;
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
      if (it->placed) {
        fs::remove(it->target, undo_ec);
      }
      if (it->moved_aside) {
        fs::rename(it->aside, it->target, undo_ec);
      }
    }
  };
  for (Item& item : items) {
    std::error_code file_ec;
    if (!fs::exists(item.target, file_ec)) {
      fs::create_directories(item.target.parent_path(), file_ec);
      continue;
    }
    fs::remove(item.aside, file_ec);
    fs::rename(item.target, item.aside, file_ec);
    if (file_ec) {
      undo();
      result.message = item.target.filename().string() + " could not be moved aside (" + file_ec.message() +
                       "); nothing was changed";
      return result;
    }
    item.moved_aside = true;
  }
  for (Item& item : items) {
    std::error_code file_ec;
    fs::rename(item.source, item.target, file_ec);
    if (file_ec) {
      file_ec.clear();
      fs::copy_file(item.source, item.target, fs::copy_options::overwrite_existing, file_ec);
    }
    if (file_ec) {
      const std::string why = file_ec.message();
      fs::remove(item.target, file_ec);
      undo();
      result.message = item.target.filename().string() + " could not be put in place (" + why +
                       "); the old files are back, nothing was changed";
      return result;
    }
    item.placed = true;
  }
  // What was moved aside is listed, so the next start removes exactly those files and nothing else.
  {
    std::string list;
    for (const Item& item : items) {
      std::error_code file_ec;
      if (item.moved_aside) {
        list += fs::relative(item.aside, exe_dir, file_ec).generic_string() + "\n";
      }
    }
    FileHandle out;
    out.h = CreateFileW((exe_dir / kOldList).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    if (out.h != INVALID_HANDLE_VALUE) {
      WriteFile(out.h, list.data(), DWORD(list.size()), &written, nullptr);
    }
  }
  result.ok = true;
  result.message = "Updated to " + release.tag + ". Restart to use it.";
#else
  (void)config;
  (void)release;
  (void)exe_dir;
  (void)progress;
  result.message = "Updates are not available in this build";
#endif
  return result;
}

}  // namespace

int CompareVersions(const std::string& a, const std::string& b) {
  if (const int numbers = CompareNumbers(a, b)) {
    return numbers;
  }
  const Version va = ParseVersion(a), vb = ParseVersion(b);
  if (va.prerelease != vb.prerelease) {
    return va.prerelease ? -1 : 1;
  }
  if (va.pre_number != vb.pre_number) {
    return va.pre_number < vb.pre_number ? -1 : 1;
  }
  return 0;
}

std::future<Release> Check(const Config& config) {
  std::promise<Release> promise;
  std::future<Release> future = promise.get_future();
  std::thread([promise = std::move(promise), config]() mutable { promise.set_value(RunCheck(config)); }).detach();
  return future;
}

std::future<InstallResult> DownloadAndInstall(const Config& config, const Release& release,
                                              const std::filesystem::path& exe_dir,
                                              std::shared_ptr<Progress> progress) {
  std::promise<InstallResult> promise;
  std::future<InstallResult> future = promise.get_future();
  std::thread([promise = std::move(promise), config, release, exe_dir, progress]() mutable {
    promise.set_value(RunInstall(config, release, exe_dir, progress.get()));
  }).detach();
  return future;
}

bool Relaunch(const Config& config, const std::filesystem::path& exe_dir) {
#ifdef _WIN32
  const std::filesystem::path exe = exe_dir / std::filesystem::path(Widen(config.exe_name));
  std::wstring command = L"\"" + exe.wstring() + L"\"";
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir.c_str(), &startup,
                      &process)) {
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
#else
  (void)config;
  (void)exe_dir;
  return false;
#endif
}

bool RunPrompt(const Config& config, const std::filesystem::path& exe_dir) {
#ifdef _WIN32
  const std::wstring caption = Widen(config.title.empty() ? config.product : config.title) + L" - update";
  const auto box = [&caption](const std::string& text, UINT type) {
    return MessageBoxW(nullptr, Widen(text).c_str(), caption.c_str(), type | MB_SETFOREGROUND);
  };
  const Release release = RunCheck(config);
  if (release.status == Release::Status::kError) {
    box(release.message, MB_OK | MB_ICONWARNING);
    return false;
  }
  if (release.status == Release::Status::kUpToDate) {
    box(release.message, MB_OK | MB_ICONINFORMATION);
    return false;
  }
  if (release.zip_url.empty() || release.sha_url.empty()) {
    if (box(release.message + ".\n\nThat release has no download this program can install by itself. Open its page "
                              "in the browser?",
            MB_YESNO | MB_ICONINFORMATION) == IDYES) {
      OpenInBrowser(config, release.page_url);
    }
    return false;
  }
  std::string kept;
  for (const std::string& keep : config.keep) {
    kept += (kept.empty() ? "" : ", ") + keep;
  }
  if (box(release.message + ".\n\nDownload and install it now? This replaces the program files next to " +
              config.exe_name + ". Your game files, saved games" + (kept.empty() ? "" : " and " + kept) +
              " are not touched.\n\nNothing is shown while it downloads; a message follows when it is done.",
          MB_YESNO | MB_ICONQUESTION) != IDYES) {
    return false;
  }
  const InstallResult result = RunInstall(config, release, exe_dir, nullptr);
  if (!result.ok) {
    box(result.message, MB_OK | MB_ICONWARNING);
    return false;
  }
  if (box("Updated to " + release.tag + ".\n\nStart it now?", MB_YESNO | MB_ICONINFORMATION) != IDYES) {
    return false;
  }
  if (!Relaunch(config, exe_dir)) {
    box("The new program could not be started; start it yourself.", MB_OK | MB_ICONWARNING);
    return false;
  }
  return true;
#else
  // No message boxes and nothing to install here: the check's answer goes to the terminal.
  (void)exe_dir;
  const Release release = RunCheck(config);
  std::printf("%s\n", release.message.c_str());
  if (release.status == Release::Status::kNewer) {
    std::printf("%s\n", release.page_url.c_str());
  }
  return false;
#endif
}

void CleanUp(const Config& config, const std::filesystem::path& exe_dir) {
  if (config.exe_name.empty()) {
    return;
  }
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::remove(exe_dir / fs::path(config.exe_name + kOldSuffix), ec);
  // Only the files the last update listed, only inside the exe folder, only names that end in ".old".
  const fs::path list = exe_dir / kOldList;
  if (std::FILE* in = std::fopen(list.string().c_str(), "rb")) {
    char line[1024];
    while (std::fgets(line, sizeof(line), in)) {
      std::string name(line);
      while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) {
        name.pop_back();
      }
      const std::string suffix = kOldSuffix;
      const bool plain = !name.empty() && name.size() > suffix.size() &&
                         name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0 &&
                         name.find("..") == std::string::npos && name.find(':') == std::string::npos &&
                         name[0] != '/' && name[0] != '\\';
      if (plain) {
        fs::remove(exe_dir / fs::path(name), ec);
      }
    }
    std::fclose(in);
    fs::remove(list, ec);
  }
  fs::remove_all(exe_dir / kWorkFolder, ec);
}

bool OpenInBrowser(const Config& config, const std::string& url) {
  const std::string allowed = "https://github.com/" + config.owner + "/" + config.repo + "/";
  if (url.rfind(allowed, 0) != 0) {
    return false;
  }
#ifdef _WIN32
  const auto r =
      reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", Widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  return r > 32;
#else
  // The desktop's own opener; it is started and left to it (true says it was started, not that a browser came up).
#ifdef __APPLE__
  const char* opener = "open";
#else
  const char* opener = "xdg-open";
#endif
  return RunSystemProgram({opener, url}, nullptr, 0, std::chrono::milliseconds(0)).started;
#endif
}

bool OpenFolder(const std::filesystem::path& folder) {
  std::error_code ec;
  if (!std::filesystem::is_directory(folder, ec)) {
    return false;
  }
#ifdef _WIN32
  const auto r = reinterpret_cast<INT_PTR>(
      ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  return r > 32;
#else
#ifdef __APPLE__
  const char* opener = "open";
#else
  const char* opener = "xdg-open";
#endif
  return RunSystemProgram({opener, folder.string()}, nullptr, 0, std::chrono::milliseconds(0)).started;
#endif
}

}  // namespace recomp::update
