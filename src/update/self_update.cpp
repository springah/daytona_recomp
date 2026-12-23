/**
 * @file        self_update.cpp
 * @brief       See self_update.h. SHARED between the recomp ports: keep the copies identical.
 */
#include "update/self_update.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
constexpr const char* kNewSuffix = ".new";            // a new file on its way in, where it has to be copied
constexpr const char* kSwapList = "_update_swap.txt";  // on the disk before the first file moves, removed by the next start once it
                                                       // has checked every file against it (SwapRecordText)
constexpr const char* kLockFile = "_update_lock";      // open in the one process that is at work on the folder (FolderLock)
constexpr int kLockWaitMs = 15000;                     // how long a start waits for that process
constexpr const char* kTestUrlVariable = "RECOMP_UPDATE_TEST_URL";
constexpr const char* kTestSwapVariable = "RECOMP_UPDATE_TEST_SWAP";  // only together with the variable above
constexpr const char* kNoBoxesVariable = "RECOMP_NO_BOXES";
constexpr size_t kListLimit = 4 * 1024 * 1024;  // the list of releases is a few hundred kB at most

// The swap of the program's files and the end of the process shut each other out.
enum : int { kGateFree, kGateSwapping, kGateExiting };
std::atomic<int> g_gate{kGateFree};

// A name out of one of the lists: relative, inside the exe folder.
bool PlainName(const std::string& name) {
  if (name.empty() || name.find("..") != std::string::npos || name.find(':') != std::string::npos) {
    return false;
  }
  // No empty part (one at the start would lead out of the folder), and none that Windows reads as another name.
  size_t from = 0;
  for (size_t i = 0; i <= name.size(); ++i) {
    if (i == name.size() || name[i] == '/' || name[i] == '\\') {
      if (i == from || name[i - 1] == '.' || name[i - 1] == ' ') {
        return false;
      }
      from = i + 1;
    }
  }
  return true;
}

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

// v1.2.3 or 1.2.3, and what may follow that (-rc1); no number of more than six digits. A tag of another kind is no version.
bool NamesVersion(const std::string& tag) {
  size_t i = !tag.empty() && (tag[0] == 'v' || tag[0] == 'V') ? 1 : 0;
  const auto digits = [&tag, &i] {
    const size_t from = i;
    while (i < tag.size() && std::isdigit(static_cast<unsigned char>(tag[i]))) {
      ++i;
    }
    return i - from;
  };
  for (int k = 0; k < 3; ++k) {
    if (k > 0 && (i >= tag.size() || tag[i++] != '.')) {
      return false;
    }
    if (const size_t n = digits(); n < 1 || n > 6) {
      return false;
    }
  }
  while (i < tag.size()) {
    if (digits() > 6) {
      return false;
    }
    i += i < tag.size();
  }
  return true;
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

// A stand-in for GitHub was asked for, rightly spelled or not. When not, nothing is asked of GitHub in its place (kBadStandIn).
bool StandInNamed() {
#ifdef _WIN32
  return GetEnvironmentVariableA(kTestUrlVariable, nullptr, 0) > 1;
#else
  const char* const value = std::getenv(kTestUrlVariable);
  return value != nullptr && *value != '\0';
#endif
}

constexpr const char* kBadStandIn = "RECOMP_UPDATE_TEST_URL is not http://127.0.0.1:<port>";

// The local test server's base (http://127.0.0.1:<port>, nothing else), else "": the real service, unless StandInNamed.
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

std::string Narrow(const std::wstring& w) {
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n > 0 ? n : 0), '\0');
  if (n > 0) {
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  }
  return s;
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

// Windows' reason for the last step on a file that failed on this thread.
thread_local DWORD t_reason = 0;

// What a file holds.
struct Digest {
  uint64_t size = 0;
  std::string sha;  // SHA-256, lower-case hex; empty: the file is not there or could not be read
  uint32_t crc = 0;  // as a zip's own list has it
  bool Same(const Digest& other) const { return !sha.empty() && size == other.size && sha == other.sha; }
};

uint32_t Crc32(uint32_t crc, const unsigned char* data, size_t size) {
  static const std::vector<uint32_t> table = [] {
    std::vector<uint32_t> t(256);
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      }
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) {
    crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  }
  return ~crc;
}

Digest DigestOfFile(const std::filesystem::path& path, Progress* progress = nullptr) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  Digest result;
  std::string& hex = result.sha;
  FileHandle in;
  in.h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                     FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (in.h == INVALID_HANDLE_VALUE) {
    t_reason = GetLastError();
    return result;
  }
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
    return result;
  }
  if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
    std::vector<unsigned char> buffer(1024 * 1024);
    bool ok = true;
    for (;;) {
      DWORD read = 0;
      if (!ReadFile(in.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
        t_reason = GetLastError();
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
      result.size += read;
      result.crc = Crc32(result.crc, buffer.data(), read);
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
  return result;
}

// Unpacks a zip into a folder beside it with Windows' own tar.exe (bsdtar; part of Windows 10 1803 and later). It runs in that place
// and is given the two names alone: a path with letters outside Windows' code page is one it cannot open.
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
  std::wstring command = L"\"" + tar.wstring() + L"\" -xf \"" + zip.filename().wstring() + L"\" -C \"" + dest.filename().wstring() + L"\"";
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  if (!CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                      zip.parent_path().c_str(), &startup, &process)) {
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

struct ZipEntry {
  std::string name;  // relative, forward slashes
  uint64_t size = 0;
  uint32_t crc = 0;
};

// The files a zip says it holds: its own list, at its end. False when there is none this can read (a zip of 4 GB or more too).
bool ReadZipList(const std::filesystem::path& zip, std::vector<ZipEntry>& entries) {
  std::FILE* in = _wfopen(zip.c_str(), L"rb");
  if (in == nullptr) {
    return false;
  }
  struct Closer {
    std::FILE* f;
    ~Closer() { std::fclose(f); }
  } closer{in};
  const auto u16 = [](const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; };
  const auto u32 = [&u16](const unsigned char* p) { return u16(p) | u16(p + 2) << 16; };
  _fseeki64(in, 0, SEEK_END);
  const long long file_size = _ftelli64(in);
  const long long tail_size = std::min<long long>(file_size, 22 + 65535);
  if (tail_size < 22) {
    return false;
  }
  std::vector<unsigned char> tail(static_cast<size_t>(tail_size));
  _fseeki64(in, file_size - tail_size, SEEK_SET);
  if (std::fread(tail.data(), 1, tail.size(), in) != tail.size()) {
    return false;
  }
  size_t at = tail.size() - 22;
  while (u32(&tail[at]) != 0x06054b50u) {
    if (at-- == 0) {
      return false;
    }
  }
  const uint32_t count = u16(&tail[at + 10]), size = u32(&tail[at + 12]), offset = u32(&tail[at + 16]);
  if (count == 0 || count == 0xFFFF || offset == 0xFFFFFFFFu || static_cast<long long>(offset) + size > file_size) {
    return false;
  }
  std::vector<unsigned char> list(size);
  _fseeki64(in, offset, SEEK_SET);
  if (std::fread(list.data(), 1, list.size(), in) != list.size()) {
    return false;
  }
  size_t p = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (p + 46 > list.size() || u32(&list[p]) != 0x02014b50u) {
      return false;
    }
    const size_t name_size = u16(&list[p + 28]), skip = u16(&list[p + 30]) + u16(&list[p + 32]);
    if (p + 46 + name_size > list.size()) {
      return false;
    }
    ZipEntry e;
    e.crc = u32(&list[p + 16]);
    e.size = u32(&list[p + 24]);
    e.name.assign(reinterpret_cast<const char*>(&list[p + 46]), name_size);
    std::replace(e.name.begin(), e.name.end(), '\\', '/');
    p += 46 + name_size + skip;
    if (!e.name.empty() && e.name.back() == '/') {
      continue;  // a folder
    }
    if (!PlainName(e.name) || e.name.find('\n') != std::string::npos) {
      return false;
    }
    entries.push_back(std::move(e));
  }
  return true;
}

// ---- the pieces of the file swap; what they add up to is at the top of self_update.h

bool Exists(const std::filesystem::path& path) {
  if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
    return true;
  }
  const DWORD e = GetLastError();
  return e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND && e != ERROR_INVALID_NAME && e != ERROR_BAD_PATHNAME;
}

bool HeldByAnother() {
  return t_reason == ERROR_SHARING_VIOLATION || t_reason == ERROR_LOCK_VIOLATION || t_reason == ERROR_ACCESS_DENIED ||
         t_reason == ERROR_USER_MAPPED_FILE;
}

std::string Reason() {
  return HeldByAnother()                                                          ? "is another program using it?"
         : t_reason == ERROR_DISK_FULL || t_reason == ERROR_HANDLE_DISK_FULL ? "the disk is full"
                                                                                  : "Windows error " + std::to_string(t_reason);
}

// The scripted checks' wishes for the swap (self_update.h); empty for everybody else.
std::string TestSwap() {
  char value[64] = {};
  const DWORD n = TestBase().empty() ? 0 : GetEnvironmentVariableA(kTestSwapVariable, value, sizeof(value));
  return n < sizeof(value) ? std::string(value) : std::string();
}

int TestNumber(const std::string& wishes, const char* name) {
  const size_t at = wishes.find(name);
  return at == std::string::npos ? 0 : std::atoi(wishes.c_str() + at + std::strlen(name));
}

// The files that make the version: the program and its libraries. The texts beside them are the player's to edit or remove.
bool IsProgramFile(const std::string& name) {
  return name.size() > 4 && (SameName(name.substr(name.size() - 4), ".exe") || SameName(name.substr(name.size() - 4), ".dll"));
}

// Another program (a virus scanner above all) may hold a file for a moment: tries again for about two seconds.
template <typename Attempt>
bool Patiently(Attempt attempt) {
  const ULONGLONG until = GetTickCount64() + 2000;
  for (;;) {
    if (attempt()) {
      return true;
    }
    if (GetTickCount64() >= until) {
      return false;
    }
    Sleep(50);
  }
}

bool RemoveFile(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::remove(path, ec);
  if (ec) {
    t_reason = DWORD(ec.value());
  }
  return !Exists(path);
}

bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to) {
  if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    return true;
  }
  t_reason = GetLastError();
  return false;
}

// What the file holds is on the disk after this, not only its name.
bool FlushFile(const std::filesystem::path& path) {
  SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
  FileHandle file;
  file.h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, 0, nullptr);
  if (file.h != INVALID_HANDLE_VALUE && FlushFileBuffers(file.h)) {
    return true;
  }
  t_reason = GetLastError();
  return false;
}

bool WriteFlushed(const std::filesystem::path& path, const std::string& text) {
  FileHandle out;
  out.h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  DWORD written = 0;
  if (out.h != INVALID_HANDLE_VALUE && WriteFile(out.h, text.data(), DWORD(text.size()), &written, nullptr) &&
      written == text.size() && FlushFileBuffers(out.h)) {
    return true;
  }
  t_reason = GetLastError();
  return false;
}

std::filesystem::path WithSuffix(std::filesystem::path path, const char* suffix) {
  path += suffix;
  return path;
}

// One copy of the program at a time works on the folder. The file is open without sharing for as long as that takes; Windows closes
// and removes it when the process ends, however it ends. One that a power cut left behind is open in no process and stops nobody.
struct FolderLock {
  FileHandle file;
  bool busy = false;  // after a Take that failed: another process has it. Else this folder cannot be written to.
  bool Take(const std::filesystem::path& exe_dir) {
    file.h = CreateFileW((exe_dir / kLockFile).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    busy = file.h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    return file.h != INVALID_HANDLE_VALUE;
  }
};

struct SwapFile {
  std::string name;  // relative to the exe folder
  bool replaces = false;
  Digest fresh, old;
};

struct SwapRecord {
  bool there = false;
  bool unreadable = false;  // reading it broke off: what is here may not be all of it
  bool stamped = false;  // its line with the two versions is there
  bool whole = false;    // its last line is there; it is on the disk before the first file moves
  std::string old_version, new_tag;
  std::vector<SwapFile> files;  // the exe is the last one
};

// "v" the two versions; for each file "r" (it replaces one) or "n" (new), "h" what the new one holds, "o" what the old one held.
std::string SwapRecordText(const SwapRecord& record) {
  std::string text = "v " + record.old_version + " " + record.new_tag + "\n";
  for (const SwapFile& f : record.files) {
    text += (f.replaces ? "r " : "n ") + f.name + "\n";
    text += "h " + std::to_string(f.fresh.size) + " " + f.fresh.sha + " " + f.name + "\n";
    if (f.replaces) {
      text += "o " + std::to_string(f.old.size) + " " + f.old.sha + " " + f.name + "\n";
    }
  }
  return text + "end\n";
}

SwapRecord ReadSwapRecord(const std::filesystem::path& path) {
  SwapRecord record;
  std::FILE* in = _wfopen(path.c_str(), L"rb");
  if (in == nullptr) {
    return record;
  }
  record.there = true;
  char line[1024];
  while (std::fgets(line, sizeof(line), in)) {
    std::string text(line);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
      text.pop_back();
    }
    const std::string rest = text.size() > 2 ? text.substr(2) : std::string();
    if (text == "end") {
      record.whole = true;
    } else if (text.rfind("v ", 0) == 0) {
      record.stamped = true;
      const size_t space = rest.find(' ');
      record.old_version = rest.substr(0, space);
      record.new_tag = space == std::string::npos ? std::string() : rest.substr(space + 1);
    } else if ((text.rfind("r ", 0) == 0 || text.rfind("n ", 0) == 0) && PlainName(rest)) {
      record.files.push_back({rest, text[0] == 'r', {}, {}});
    } else if ((text.rfind("h ", 0) == 0 || text.rfind("o ", 0) == 0) && !record.files.empty()) {
      const size_t a = rest.find(' '), b = a == std::string::npos ? a : rest.find(' ', a + 1);
      if (b != std::string::npos && rest.substr(b + 1) == record.files.back().name) {
        Digest& digest = text[0] == 'h' ? record.files.back().fresh : record.files.back().old;
        digest.size = _strtoui64(rest.c_str(), nullptr, 10);
        digest.sha = rest.substr(a + 1, b - a - 1);
      }
    }
  }
  record.unreadable = std::ferror(in) != 0;
  std::fclose(in);
  return record;
}

// Windows does not let a write-protected file be replaced in one step. Answers with the attributes it had, 0 when it was not one.
DWORD Writable(const std::filesystem::path& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_READONLY) == 0 ||
      !SetFileAttributesW(path.c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY))) {
    return 0;
  }
  return attributes;
}

// Puts one old file back in its place. Its place may hold the new file, nothing, or the same old file under both names.
bool PutBack(const std::filesystem::path& target, const std::filesystem::path& aside) {
  if (!Exists(aside)) {
    return Exists(target);
  }
  Writable(target);
  std::error_code ec;
  if (Exists(target) && std::filesystem::equivalent(target, aside, ec)) {
    return Patiently([&aside] { return RemoveFile(aside); });
  }
  return Patiently([&target, &aside] { return MoveOver(aside, target); });
}

std::string Number(const std::string& version) {
  return version.substr(!version.empty() && (version[0] == 'v' || version[0] == 'V'));
}

// After an install whose new program cannot be started: the old version back into its place, by the old program, which still runs.
// Nothing moves unless all of the old version is there. False: it is as the install left it, or half way back; a next start looks.
bool TakeBack(const Config& config, const std::filesystem::path& exe_dir) {
  FolderLock lock;
  if (!lock.Take(exe_dir)) {
    return false;
  }
  const std::filesystem::path list = exe_dir / kSwapList;
  const SwapRecord record = ReadSwapRecord(list);
  if (!record.whole || !record.stamped || record.unreadable || Number(record.old_version) != Number(config.current_version)) {
    return false;
  }
  const auto target_of = [&exe_dir](const SwapFile& f) { return exe_dir / std::filesystem::path(Widen(f.name)); };
  for (const SwapFile& f : record.files) {
    if (f.replaces && IsProgramFile(f.name) && !DigestOfFile(target_of(f)).Same(f.old) &&
        !DigestOfFile(WithSuffix(target_of(f), kOldSuffix)).Same(f.old)) {
      return false;
    }
  }
  bool whole = true;
  for (size_t i = record.files.size(); i-- > 0;) {  // the exe first: from there on there is a program that can do the rest
    const SwapFile& f = record.files[i];
    const std::filesystem::path target = target_of(f), aside = WithSuffix(target, kOldSuffix);
    if (f.replaces && Exists(aside)) {
      whole = PutBack(target, aside) && whole;
    } else if (!f.replaces && DigestOfFile(target).Same(f.fresh)) {
      whole = Patiently([&target] { return RemoveFile(target); }) && whole;
    }
  }
  if (!whole) {
    return false;
  }
  RemoveFile(exe_dir / kOldList);
  return Patiently([&list] { return RemoveFile(list); });
}

// As CommandLineToArgvW, and so every program's start, takes it apart again.
std::wstring QuotedArgument(const std::wstring& argument) {
  if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) {
    return argument;
  }
  std::wstring quoted = L"\"";
  size_t slashes = 0;
  for (const wchar_t c : argument) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    quoted.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    quoted += c;
  }
  quoted.append(slashes * 2, L'\\');
  return quoted + L"\"";
}

// False: the file that carries this program's name is another build than the one that runs (it was replaced after the start).
bool RunsFromFile(const std::filesystem::path& exe) {
  const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const auto* mine = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  FileHandle in;
  in.h = CreateFileW(exe.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                     nullptr);
  unsigned char head[4096] = {};
  DWORD read = 0;
  if (in.h == INVALID_HANDLE_VALUE || !ReadFile(in.h, head, sizeof(head), &read, nullptr) || read != sizeof(head)) {
    return true;  // cannot tell; the checksums decide
  }
  const LONG at = reinterpret_cast<const IMAGE_DOS_HEADER*>(head)->e_lfanew;
  if (at < 0 || at > LONG(sizeof(head) - sizeof(IMAGE_NT_HEADERS))) {
    return false;
  }
  const auto* there = reinterpret_cast<const IMAGE_NT_HEADERS*>(head + at);
  return there->FileHeader.TimeDateStamp == mine->FileHeader.TimeDateStamp &&
         there->OptionalHeader.SizeOfImage == mine->OptionalHeader.SizeOfImage &&
         there->OptionalHeader.AddressOfEntryPoint == mine->OptionalHeader.AddressOfEntryPoint;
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
  if (StandInNamed() && TestBase().empty()) {
    release.message = std::string("Could not check for updates: ") + kBadStandIn;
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
    if (SafeTag(tag) && NamesVersion(tag) && (best.empty() || CompareVersions(tag, best) > 0)) {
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
  if (StandInNamed() && TestBase().empty()) {
    result.message = std::string(kBadStandIn) + "; nothing was changed";
    return result;
  }
  const std::string prefix = DownloadPrefix(config);
  if (release.zip_url.rfind(prefix, 0) != 0 || release.sha_url.rfind(prefix, 0) != 0) {
    result.message = "This release has no download with a checksum for this build; get it from the release page";
    return result;
  }
  const std::string wishes = TestSwap();  // for the checks of this code alone (self_update.h)
  Sleep(DWORD(std::clamp(TestNumber(wishes, "wait:"), 0, 60000)));
  const fs::path work = exe_dir / kWorkFolder;
  const fs::path zip = work / "bundle.zip";
  const fs::path unpacked = work / "new";
  const fs::path swap_list = exe_dir / kSwapList;
  // Held to the end of this function: a copy of the program that starts meanwhile waits (FinishInterrupted).
  FolderLock lock;
  // (One that is just being let go refuses for a moment as if the folder could not be written to.)
  for (const ULONGLONG until = GetTickCount64() + 1000; !lock.Take(exe_dir) && !lock.busy && GetTickCount64() < until;) {
    Sleep(50);
  }
  if (lock.file.h == INVALID_HANDLE_VALUE) {
    result.message = lock.busy ? "Another copy of the game is installing an update; nothing was changed"
                               : "Cannot write next to the game; is the folder read-only?";
    return result;
  }
  if (Exists(swap_list)) {
    result.message = "The last update is waiting for the game to be started again; do that first. Nothing was changed";
    return result;
  }
  const int hold_ms = TestNumber(wishes, "hold:"), die_after = TestNumber(wishes, "die:"), lose = TestNumber(wishes, "lose:"),
            stuck = TestNumber(wishes, "stuck:");
  const bool no_links = wishes.find("nolink") != std::string::npos, by_copy = wishes.find("copy") != std::string::npos;
  int moves = 0;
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
  if (DigestOfFile(zip, progress).sha != expected) {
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
  // What is installed is what the zip's own list names, not what happens to lie in the folder: every file of it has to be there
  // and be what the list says (a virus scanner may have taken one away again), and is brought onto the disk before anything moves.
  SetStage(progress, "Checking");
  std::vector<ZipEntry> entries;
  if (!ReadZipList(zip, entries)) {
    result.message = "The download's list of files could not be read; nothing was changed";
    return result;
  }
  if (lose > 0 && size_t(lose) <= entries.size()) {
    fs::remove(unpacked / fs::path(Widen(entries[size_t(lose) - 1].name)), ec);
  }
  std::string root;  // the folder inside the zip that holds the exe, with its last slash
  bool found = false;
  for (const ZipEntry& e : entries) {
    const size_t slash = e.name.rfind('/');
    const std::string folder = slash == std::string::npos ? std::string() : e.name.substr(0, slash + 1);
    if (SameName(e.name.substr(folder.size()), config.exe_name) && (!found || folder.size() < root.size())) {
      root = folder;
      found = true;
    }
  }
  if (!found || !LooksLikeProgram(unpacked / fs::path(Widen(root + config.exe_name)))) {
    result.message = "The download holds no " + config.exe_name + "; nothing was changed";
    return result;
  }
  struct Item {
    fs::path source, target, aside;
    SwapFile file;
    bool moved_aside = false;
    bool placed = false;
    DWORD read_only = 0;  // its attributes when it was write protected
  };
  std::vector<Item> items;
  std::vector<std::string> names;  // of the bundle's files, in lower case
  for (const ZipEntry& e : entries) {
    if (progress && progress->cancel.load()) {
      result.message = "Cancelled; nothing was changed";
      return result;
    }
    const fs::path source = unpacked / fs::path(Widen(e.name));
    Digest fresh;
    Patiently([&fresh, &source] { return !(fresh = DigestOfFile(source)).sha.empty() || !Exists(source); });
    if (fresh.sha.empty() || fresh.size != e.size || fresh.crc != e.crc) {
      result.message = "The download did not unpack whole (" + e.name + " is missing or damaged; a virus scanner may have taken it); nothing was changed";
      return result;
    }
    if (e.name.rfind(root, 0) != 0) {
      continue;
    }
    const std::string name = e.name.substr(root.size());
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const auto ends = [&lower](const std::string& end) {
      return lower.size() >= end.size() && lower.compare(lower.size() - end.size(), end.size(), end) == 0;
    };
    // Looked at again without the root folder. Twice the same name would cost the old file, and the updater's own names are its own.
    if (!PlainName(name) || std::find(names.begin(), names.end(), lower) != names.end() || ends(kOldSuffix) || ends(kNewSuffix) ||
        lower.rfind("_update_", 0) == 0) {
      result.message = "The download holds a file name that cannot be used (" + e.name + "); nothing was changed";
      return result;
    }
    names.push_back(lower);
    const fs::path target = exe_dir / fs::path(Widen(name));
    const bool there = Exists(target);
    bool kept = false;
    for (const std::string& keep : config.keep) {
      kept = kept || SameName(name, keep);
    }
    if (kept && there) {
      continue;  // the player's own copy stays
    }
    if (!Patiently([&source] { return FlushFile(source); })) {
      result.message = "The new files could not be written to the disk (" + Reason() + "); nothing was changed";
      return result;
    }
    SwapFile file{name, there, fresh, {}};
    if (there) {
      Patiently([&file, &target] { return !(file.old = DigestOfFile(target)).sha.empty(); });
      if (file.old.sha.empty()) {
        result.message = name + " cannot be read; nothing was changed";
        return result;
      }
    }
    items.push_back({source, target, WithSuffix(target, kOldSuffix), std::move(file)});
  }
  // The exe last: as long as the old one is in its place, the next start is the old program, which can put everything back.
  std::stable_partition(items.begin(), items.end(), [&config](const Item& item) { return !SameName(item.file.name, config.exe_name); });
  if (progress && progress->cancel.load()) {
    result.message = "Cancelled; nothing was changed";
    return result;
  }

  // From here the folder changes. A running program and the DLLs it has loaded cannot be overwritten, but they can get a second
  // name (a hard link), <name>.old, and once they have one the new file can take the first name in one step: at no moment is that
  // file missing. Where Windows refuses the second name or the one step (FAT and exFAT, and perhaps a synchronised folder) the old
  // file is renamed and the new one moved in: for a moment there is none. If any step fails, everything goes back as it was.
  SetStage(progress, "Installing");

  // From here to the end of this function the process does not end in an orderly way (HoldExit).
  int free = kGateFree;
  if (!g_gate.compare_exchange_strong(free, kGateSwapping)) {
    result.message = "The program is closing; nothing was changed";
    return result;
  }
  struct GateOpener {
    ~GateOpener() { g_gate.store(kGateFree); }
  } opener;

  // An .old file from an update before this one would be taken for one of this swap's.
  for (const Item& item : items) {
    if (!RemoveFile(item.aside)) {
      result.message = item.aside.filename().string() + " is in the way and cannot be removed; nothing was changed";
      return result;
    }
  }
  // Written down first, and on the disk before the first file moves.
  {
    SwapRecord record;
    record.old_version = config.current_version;
    record.new_tag = release.tag;
    for (const Item& item : items) {
      record.files.push_back(item.file);
    }
    if (!WriteFlushed(swap_list, SwapRecordText(record))) {
      result.message = "Cannot write next to the game (" + Reason() + "); nothing was changed";
      RemoveFile(swap_list);
      return result;
    }
  }
  // Puts everything back. The list goes only when every program file is the old one again: else the next start tries once more, or
  // says what to do.
  const auto undo = [&items, &swap_list]() {
    bool whole = true;
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
      bool back = true;
      if (it->moved_aside) {
        back = Exists(it->aside) && PutBack(it->target, it->aside);
      } else if (it->placed) {
        back = Patiently([it] { return RemoveFile(it->target); });
      }
      if (back && it->file.replaces && IsProgramFile(it->file.name)) {
        Digest there;
        Patiently([&there, it] { return !(there = DigestOfFile(it->target)).sha.empty() || !Exists(it->target); });
        back = there.Same(it->file.old);
      }
      if (back && it->read_only != 0) {  // never onto a new file: the next start could not replace it
        SetFileAttributesW(it->target.c_str(), it->read_only);
      }
      whole = back && whole;
    }
    whole = whole && RemoveFile(swap_list);
    return std::string(whole ? "the old files are back, nothing was changed"
                             : "not every old file could be put back; start the game again, it tries once more or says what to do");
  };
  const auto moved = [&moves, die_after]() {
    if (die_after > 0 && ++moves == die_after) {
      TerminateProcess(GetCurrentProcess(), 77);
    }
  };
  for (size_t i = 0; i < items.size(); ++i) {
    Item& item = items[i];
    if (hold_ms > 0 && i == items.size() / 2) {
      Sleep(DWORD(std::min(hold_ms, 60000)));
    }
    std::error_code file_ec;
    const auto rename_aside = [&item] {
      return Patiently([&item] { return MoveOver(item.target, item.aside); });
    };
    bool linked = false;
    if (item.file.replaces) {
      item.read_only = Writable(item.target);
      linked = !no_links && CreateHardLinkW(item.aside.c_str(), item.target.c_str(), nullptr);
      if (!linked && !rename_aside()) {
        const std::string why = Reason();
        result.message = item.file.name + " could not be moved aside (" + why + "); " + undo();
        return result;
      }
      item.moved_aside = true;
      moved();
    } else {
      fs::create_directories(item.target.parent_path(), file_ec);
    }
    // The new file into the place, in one step: by moving it, or, where it cannot be moved, by a copy beside the place. The copy is
    // never written under its own name: one that breaks off would be taken for the file.
    const auto put_in = [&item, by_copy]() {
      if (!by_copy && Patiently([&item] { return MoveOver(item.source, item.target); })) {
        return true;
      }
      const fs::path copy = WithSuffix(item.target, kNewSuffix);
      std::error_code copy_ec;
      fs::copy_file(item.source, copy, fs::copy_options::overwrite_existing, copy_ec);
      if (copy_ec) {
        t_reason = DWORD(copy_ec.value());
      }
      if (!copy_ec && FlushFile(copy) && DigestOfFile(copy).Same(item.file.fresh) &&
          Patiently([&item, &copy] { return MoveOver(copy, item.target); })) {
        return true;
      }
      const DWORD why = t_reason;
      RemoveFile(copy);
      t_reason = why;
      return false;
    };
    bool placed = size_t(stuck) != i + 1 && put_in();
    // The disk has second names, but this file's place cannot be taken like that: two steps, for it alone.
    if (!placed && linked && wishes.find("onestep") == std::string::npos) {
      item.moved_aside = !RemoveFile(item.aside);
      if (item.moved_aside || !rename_aside()) {
        const std::string why = Reason();
        result.message = item.file.name + " could not be replaced (" + why + "); " + undo();
        return result;
      }
      item.moved_aside = true;
      placed = put_in();
    }
    if (!placed) {
      const std::string why = Reason();
      result.message = item.file.name + " could not be put in place (" + why + "); " + undo();
      return result;
    }
    item.placed = true;
    moved();
  }
  // Is all of it still there? A virus scanner may take a new program away, or cut it, just after it has come into its place, and
  // without it nothing could put the old one back. This program still can. Looked at twice, the second time after it had a moment.
  if (!wishes.empty()) {
    const fs::path& exe = items.back().target;
    if (wishes.find("lostold") != std::string::npos) {
      const auto dll = std::find_if(items.rbegin() + 1, items.rend(),
                                    [](const Item& item) { return item.file.replaces && IsProgramFile(item.file.name); });
      if (dll != items.rend()) {
        RemoveFile(dll->aside);
      }
    }
    if (wishes.find("gone") != std::string::npos) {
      RemoveFile(exe);
    } else if (wishes.find("harm") != std::string::npos) {
      const fs::path& hurt = wishes.find("harmdll") != std::string::npos && items.size() > 1 ? items[items.size() - 2].target : exe;
      if (std::FILE* f = _wfopen(hurt.c_str(), L"ab")) {
        std::fputs("harm", f);
        std::fclose(f);
      }
    }
  }
  for (int look = 0; look < 2; ++look) {
    if (look > 0) {
      Sleep(1500);
    }
    for (const Item& item : items) {
      if (!IsProgramFile(item.file.name)) {
        continue;
      }
      Digest there;
      Patiently([&there, &item] { return !(there = DigestOfFile(item.target)).sha.empty() || !Exists(item.target); });
      if (!there.Same(item.file.fresh)) {
        result.message = item.file.name + " was gone or changed right after it had been put in place (a virus scanner may have done that); " +
                         undo();
        return result;
      }
    }
  }
  // What was moved aside is listed, so that a later start removes exactly those files and nothing else (CleanUp).
  {
    std::string list;
    for (const Item& item : items) {
      if (item.moved_aside) {
        list += item.file.name + kOldSuffix + "\n";
      }
    }
    WriteFlushed(exe_dir / kOldList, list);
  }
  // The swap's list and the old files stay until the next start has checked the program's files against the list. After a power cut
  // that reads the disk; after a plain restart it reads Windows' cache, and what holds then is the flush before the first move.
  if (wishes.find("late") != std::string::npos) {
    RemoveFile(items.back().target);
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

bool Waiting(const std::filesystem::path& exe_dir) {
  std::error_code ec;
  if (std::filesystem::exists(exe_dir / kSwapList, ec)) {
    return true;
  }
#ifdef _WIN32
  // The list can be gone again: another start of the program has finished the update meanwhile.
  std::wstring mine(32768, L'\0');
  mine.resize(GetModuleFileNameW(nullptr, mine.data(), DWORD(mine.size())));
  return !Exists(mine) || !RunsFromFile(mine);
#else
  return false;
#endif
}

bool Relaunch(const Config& config, const std::filesystem::path& exe_dir, const std::vector<std::string>& without,
              std::string* message, const std::vector<std::string>& with) {
#ifdef _WIN32
  const std::filesystem::path exe = exe_dir / std::filesystem::path(Widen(config.exe_name));
  std::wstring command = L"\"" + exe.wstring() + L"\"";
  int count = 0;
  if (wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count)) {
    for (int i = 1; i < count; ++i) {
      const std::wstring argument = arguments[i];
      bool left_out = false;
      for (const std::string& entry : without) {
        std::wstring name = Widen(entry);
        const bool takes_value = !name.empty() && name.back() == L'=';
        if (takes_value) {
          name.pop_back();
        }
        if (argument == name) {
          left_out = true;
          i += takes_value ? 1 : 0;
          break;
        }
        left_out = left_out || argument.rfind(name + L"=", 0) == 0;
      }
      if (!left_out) {
        command += L" " + QuotedArgument(argument);
      }
    }
    LocalFree(arguments);
  }
  for (const std::string& argument : with) {
    command += L" " + QuotedArgument(Widen(argument));
  }
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process = {};
  // In the same working folder: an argument may name a file or a folder relative to it. (A scanner may hold a new program for a while.)
  bool started = false;
  Patiently([&] {
    std::wstring line = command;  // CreateProcessW writes into it
    started = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process) != 0;
    return started || !Exists(exe);
  });
  if (!started) {
    const bool back = TakeBack(config, exe_dir);
    if (message != nullptr) {
      *message = back ? "The new version could not be started (a virus scanner may have blocked or removed it). The version from before "
                        "the update is back in its place."
                      : "The new version could not be started; close this one and start it yourself. If " + config.exe_name +
                            " is gone from the folder, rename " + config.exe_name + kOldSuffix + " to " + config.exe_name + ".";
    }
    return false;
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
#else
  (void)config;
  (void)exe_dir;
  (void)without;
  (void)message;
  (void)with;
  return false;
#endif
}

bool RunPrompt(const Config& config, const std::filesystem::path& exe_dir, const std::vector<std::string>& without) {
#ifdef _WIN32
  const std::wstring caption = Widen(config.title.empty() ? config.product : config.title) + L" - update";
  const auto box = [&caption](const std::string& text, UINT type) {
    if (BoxesOff()) {
      const char* const answer = std::getenv(kNoBoxesVariable);
      std::fprintf(stderr, "message box (not shown): %s\n", text.c_str());
      std::fflush(stderr);
      // Yes only to a stand-in: nothing unattended installs a real release.
      const bool yes = answer != nullptr && std::strcmp(answer, "yes") == 0 && !TestBase().empty();
      return (type & MB_TYPEMASK) == MB_OK ? IDOK : yes ? IDYES : IDNO;
    }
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
  std::string why;
  if (!Relaunch(config, exe_dir, without, &why)) {
    box(why, MB_OK | MB_ICONWARNING);
    return false;
  }
  return true;
#else
  // No message boxes and nothing to install here: the check's answer goes to the terminal.
  (void)exe_dir;
  (void)without;
  const Release release = RunCheck(config);
  std::printf("%s\n", release.message.c_str());
  if (release.status == Release::Status::kNewer) {
    std::printf("%s\n", release.page_url.c_str());
  }
  return false;
#endif
}

bool BoxesOff() {
  const char* const off = std::getenv(kNoBoxesVariable);
  return (off != nullptr && *off != '\0' && std::strcmp(off, "0") != 0) || StandInNamed();
}

bool HasStandIn() { return !TestBase().empty(); }

bool HoldExit() {
  int free = kGateFree;
  return g_gate.compare_exchange_strong(free, kGateExiting) || free == kGateExiting;
}

void ReleaseExit() {
  int exiting = kGateExiting;
  g_gate.compare_exchange_strong(exiting, kGateFree);
}

Recovery FinishInterrupted(const Config& config, const std::filesystem::path& exe_dir) {
  Recovery result;
#ifdef _WIN32
  namespace fs = std::filesystem;
  using Next = Recovery::Next;
  if (config.exe_name.empty()) {
    return result;
  }
  const fs::path swap_list = exe_dir / kSwapList;
  if (!Exists(swap_list) && !Exists(exe_dir / kLockFile)) {
    return result;  // nearly every start
  }
  const auto stop = [&result](const std::string& log, const std::string& player) {
    result.next = Next::kStop;
    result.log = log;
    result.player = player;
    return result;
  };
  std::string kept;  // the zip may hold one too, a new one without the player's settings
  for (const std::string& keep : config.keep) {
    kept += (kept.empty() ? " except " : ", ") + keep;
  }
  const std::string by_hand = "Unpack the game's download (the zip) over this folder and let it replace every file" + kept +
                              ". Your saved games and game data stay as they are. If this message still comes after that, delete "
                              "the file _update_swap.txt in the game's folder.";
  // Another copy may be at work on these files at this moment. Its list is not a leftover and must not be touched.
  FolderLock lock;
  bool waited = false;
  const ULONGLONG began = GetTickCount64();
  for (ULONGLONG refused_since = 0; !lock.Take(exe_dir); Sleep(100)) {
    if (!lock.busy) {  // nobody has it. It may be going away at this moment; if that lasts, this folder cannot be written to
      const ULONGLONG at = GetTickCount64();
      refused_since = refused_since ? refused_since : at;
      if (at - refused_since < 1000) {
        continue;
      }
      if (!Exists(swap_list)) {
        result.log = "this folder cannot be written to; no update is waiting in it";
        return result;
      }
      return stop("an update is not finished and this folder cannot be written to",
                  "An update of the game is not finished, and the game's folder cannot be written to. Make the folder writable "
                  "and start the game again.");
    }
    refused_since = 0;
    waited = true;
    if (GetTickCount64() - began >= ULONGLONG(kLockWaitMs)) {
      return stop("another copy is installing an update; it is still at work after " + std::to_string(kLockWaitMs / 1000) + " s",
                  "Another copy of the game is installing an update right now. Wait until it is done, close it, and start the game "
                  "again.");
    }
  }
  const fs::path exe = exe_dir / fs::path(Widen(config.exe_name));
  if (waited || !RunsFromFile(exe)) {
    result.next = Next::kRestart;
    result.log = "another copy worked on the program's files while this one started: starting again";
    return result;
  }
  const SwapRecord record = ReadSwapRecord(swap_list);
  if (!record.there || record.unreadable) {
    if (Exists(swap_list)) {
      return stop("an update's list cannot be read",
                  "An update of the game is not finished and its list cannot be read. Close other programs and start the game again. "
                  "If this message comes again: " + by_hand);
    }
    return result;
  }

  const auto target_of = [&exe_dir](const SwapFile& f) { return exe_dir / fs::path(Widen(f.name)); };
  const auto aside_of = [&target_of](const SwapFile& f) { return WithSuffix(target_of(f), kOldSuffix); };
  const auto held = [&stop](const std::string& name) {
    if (!HeldByAnother()) {
      return stop("an update is not finished: " + name + ": " + Reason() + "; the next start tries again",
                  "An update of the game could not be put right yet: " + name + " could not be read or written (" + Reason() +
                      "). Make sure that the disk has free space and that the game's folder can be written to, then start the game again.");
    }
    return stop("an update is not finished: " + name + " is held by another program; nothing was removed, the next start tries again",
                "An update of the game could not be put right yet: another program is using " + name +
                    ". Close other programs, wait a moment and start the game again. (A virus scanner lets go of it by itself.)");
  };
  // What is in a file's place. `held_name` is set when the file is there and nobody lets this program read it.
  std::string held_name;
  const auto look = [&held_name](const fs::path& path, const std::string& name) {
    Digest digest;
    if (!Patiently([&digest, &path] {
          digest = DigestOfFile(path);
          return !digest.sha.empty() || !Exists(path);
        })) {
      held_name = name;
    }
    return digest;
  };
  // Removes the old files; those still in use go onto the list for CleanUp. Then the swap's list: from there on it is over.
  // `new_stays`: the new version is whole; a text of it that is gone was removed by the player, and its old file goes too.
  const auto over = [&](bool new_stays) {
    std::string still_there;
    const ULONGLONG until = GetTickCount64() + 1500;  // for all of them: after "Restart" the old program may be on its way out
    for (const SwapFile& f : record.files) {
      if (!Exists(target_of(f)) && (!new_stays || IsProgramFile(f.name))) {
        continue;  // never the only copy
      }
      RemoveFile(WithSuffix(target_of(f), kNewSuffix));
      while (!RemoveFile(aside_of(f)) && GetTickCount64() < until) {
        Sleep(50);
      }
      if (Exists(aside_of(f))) {
        still_there += f.name + kOldSuffix + "\n";
      }
    }
    if (still_there.empty()) {
      RemoveFile(exe_dir / kOldList);
    } else {
      WriteFlushed(exe_dir / kOldList, still_there);
    }
    return Patiently([&swap_list] { return RemoveFile(swap_list); });
  };

  // No file moves before the whole list is on the disk.
  if (record.files.empty() || !record.stamped || !record.whole) {
    for (const SwapFile& f : record.files) {
      if (Exists(aside_of(f))) {  // and yet one has: the list was damaged later
        return stop("an update's list is not whole, and " + f.name + kOldSuffix + " is there",
                    "An update of the game was cut short and its list is damaged. " + by_hand);
      }
    }
    RemoveFile(swap_list);
    result.log = "an update was cut short before it had moved a file: nothing to do";
    return result;
  }

  // Which of the two versions is this program? Its file says so, whatever name or way it came by.
  std::vector<Digest> now;
  for (const SwapFile& f : record.files) {
    if (!IsProgramFile(f.name)) {  // a text decides nothing, whatever the player did with it
      now.push_back(DigestOfFile(target_of(f)));
      continue;
    }
    now.push_back(look(target_of(f), f.name));
    if (!held_name.empty()) {
      return held(held_name);
    }
  }
  const auto exe_at = std::find_if(record.files.begin(), record.files.end(),
                                   [&config](const SwapFile& f) { return SameName(f.name, config.exe_name); });
  const size_t e = size_t(exe_at - record.files.begin());
  const bool is_new = e < now.size() && now[e].Same(record.files[e].fresh);
  const bool is_old = !is_new && e < now.size() && now[e].Same(record.files[e].old);
  // Neither, and yet it calls itself one of the two: its file is damaged. It goes the way back below, like any other damaged file.
  const bool damaged = !is_new && !is_old && (Number(config.current_version) == Number(record.new_tag) ||
                                              Number(config.current_version) == Number(record.old_version));
  if (!is_new && !is_old && !damaged) {
    // A third version was put here by hand. Its zip, unpacked over the folder, replaced every file; the exe alone did not. A file
    // that only the new version has says nothing when it is missing: the third version need not have it.
    int fresh = 0, old = 0;
    for (size_t i = 0; i < now.size(); ++i) {
      const SwapFile& f = record.files[i];
      if (!IsProgramFile(f.name)) {
        continue;
      }
      const bool missing = f.replaces && now[i].sha.empty(), unchanged = f.fresh.Same(f.old);
      fresh += missing || (now[i].Same(f.fresh) && !unchanged) ? 1 : 0;
      old += missing || (now[i].Same(f.old) && !unchanged) ? 1 : 0;
    }
    if (fresh > 0 && old > 0) {
      return stop("an update was cut short and " + config.exe_name + " is a third version: the files do not belong together",
                  "An update of the game was cut short, and the files in this folder are no longer one whole version. " + by_hand);
    }
    over(false);
    result.log = "an update was not finished, and another version was put in its place by hand: this one stays";
    return result;
  }
  std::string wrong;  // the new files that are not what the list says
  int checked = 0;
  for (size_t i = 0; i < now.size(); ++i) {
    if (!IsProgramFile(record.files[i].name)) {
      continue;
    }
    ++checked;
    if (!now[i].Same(record.files[i].fresh)) {
      wrong += (wrong.empty() ? "" : ", ") + record.files[i].name;
    }
  }
  if (is_new && wrong.empty()) {
    const bool done = over(true);
    result.log = "the update to " + record.new_tag + " is whole: " + std::to_string(checked) + " program file(s) checked, finished" +
                 (done ? "" : " (its list could not be removed; the next start does this again)");
    return result;
  }

  // Back to the old version, if all of it is there; else nothing is touched.
  for (size_t i = 0; i < now.size(); ++i) {
    const SwapFile& f = record.files[i];
    if (!f.replaces || now[i].Same(f.old) || !IsProgramFile(f.name)) {
      continue;
    }
    const Digest kept = look(aside_of(f), f.name + kOldSuffix);
    if (!held_name.empty()) {
      return held(held_name);
    }
    if (!kept.Same(f.old)) {
      return stop("an update was cut short; " + f.name + " is there neither whole and new nor whole and old",
                  "An update of the game was cut short, and the files in this folder are no longer one whole version (" + f.name +
                      "). " + by_hand);
    }
  }
  const std::string wishes = TestSwap();
  const int die_back = TestNumber(wishes, "back:");
  int back = 0;
  for (size_t i = 0; i < now.size(); ++i) {
    const SwapFile& f = record.files[i];
    const fs::path target = target_of(f), aside = aside_of(f);
    if (!IsProgramFile(f.name)) {  // as far as it goes, and never over what the player has written
      if (f.replaces && Exists(aside) && (now[i].Same(f.fresh) || !Exists(target))) {
        back += PutBack(target, aside) ? 1 : 0;
      } else if (!f.replaces && now[i].Same(f.fresh)) {
        RemoveFile(target);
      }
      continue;
    }
    if (!f.replaces) {
      if (now[i].Same(f.fresh) && !Patiently([&target] { return RemoveFile(target); })) {
        return held(f.name);
      }
      continue;
    }
    if (now[i].Same(f.old)) {
      continue;  // not reached, or back already; its second name goes with the rest
    }
    if (i == e) {  // this program itself, the new one: it gives up its name, as the old one did
      std::error_code ec;
      fs::create_directories(exe_dir / kWorkFolder, ec);
      if (ec) {
        t_reason = DWORD(ec.value());
        return held(f.name);
      }
      const fs::path second = exe_dir / kWorkFolder / "undone.exe", away = exe_dir / kWorkFolder / "undone2.exe";
      RemoveFile(second);
      RemoveFile(away);
      const bool linked = CreateHardLinkW(second.c_str(), target.c_str(), nullptr) != 0;
      if (!linked || wishes.find("refuse") != std::string::npos || !PutBack(target, aside)) {
        // No second name, or this Windows will not let the place of a running program be taken: it goes away by name first.
        if (!Patiently([&target, &away] { return MoveOver(target, away); })) {
          return held(f.name);
        }
        if (!PutBack(target, aside)) {
          const DWORD why = t_reason;
          MoveOver(away, target);  // so that there is a program to start
          t_reason = why;
          return held(f.name);
        }
      }
    } else if (!PutBack(target, aside)) {
      return held(f.name);
    }
    if (++back == die_back) {
      TerminateProcess(GetCurrentProcess(), 78);
    }
  }
  over(false);
  if (is_old) {
    result.log = "an update was cut short: " + std::to_string(back) + " old file(s) put back, this is the version from before it";
    return result;
  }
  return stop("the update to " + record.new_tag + " did not reach the disk whole (" + wrong + "): undone, " + std::to_string(back) +
                  " old file(s) put back",
              "The update to " + record.new_tag + " did not reach the disk whole and was undone. The version from before it is back: "
              "start the game again. You can repeat the update.");
#else
  (void)config;
  (void)exe_dir;
  return result;
#endif
}

std::string CleanUp(const Config& config, const std::filesystem::path& exe_dir) {
  std::string log;
  if (config.exe_name.empty()) {
    return log;
  }
#ifdef _WIN32
  namespace fs = std::filesystem;
  const fs::path list = exe_dir / kOldList, work = exe_dir / kWorkFolder;
  const fs::path old_exe = WithSuffix(exe_dir / fs::path(Widen(config.exe_name)), kOldSuffix);
  if (!Exists(list) && !Exists(work) && !Exists(old_exe)) {
    return log;
  }
  FolderLock lock;
  if (!lock.Take(exe_dir) || Exists(exe_dir / kSwapList)) {
    return log;  // another copy is at work here, or FinishInterrupted could not deal with it: what lies about may be the only copy
  }
  // Nothing is left of `aside` after a true. It is the only good copy when its successor is not there or holds nothing: an update by
  // a version without the list of checksums that was cut off leaves the one, a power cut right after it the other.
  const auto settle = [&log](const fs::path& aside) {
    if (!Exists(aside)) {
      return true;
    }
    fs::path target = aside;
    target.replace_extension();  // ".old"
    std::error_code size_ec, old_ec;
    const bool empty = fs::file_size(target, size_ec) == 0 && !size_ec && fs::file_size(aside, old_ec) > 0 && !old_ec;
    if (Exists(target) && !empty) {
      return RemoveFile(aside);
    }
    const bool back = PutBack(target, aside);
    log += (log.empty() ? "" : "; ") + std::string("an update left ") + (empty ? "an empty file" : "no file") + " for one of its .old files, " +
           (back ? "put back: " : "which could NOT be put back: ") + Narrow(target.filename().wstring());
    return back;
  };
  settle(old_exe);
  // Only the files the last update listed, only inside the exe folder, only names that end in ".old".
  if (std::FILE* in = _wfopen(list.c_str(), L"rb")) {
    std::string still_there;
    char line[1024];
    while (std::fgets(line, sizeof(line), in)) {
      std::string name(line);
      while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) {
        name.pop_back();
      }
      const std::string suffix = kOldSuffix;
      const bool plain = PlainName(name) && name.size() > suffix.size() &&
                         name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
      if (plain && !settle(exe_dir / fs::path(Widen(name)))) {
        still_there += name + "\n";
      }
    }
    std::fclose(in);
    if (still_there.empty()) {
      RemoveFile(list);
    } else {
      WriteFlushed(list, still_there);  // still in use: the next start tries again
    }
  }
  std::error_code ec;
  fs::remove_all(work, ec);
#else
  (void)exe_dir;
#endif
  return log;
}

bool OpenInBrowser(const Config& config, const std::string& url) {
  const std::string allowed = "https://github.com/" + config.owner + "/" + config.repo + "/";
  if (url.rfind(allowed, 0) != 0 || StandInNamed()) {  // a test run with a stand-in for GitHub opens no browser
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
