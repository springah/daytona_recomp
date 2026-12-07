/**
 * @file        tar_extract.cpp
 * @brief       See tar_extract.h.
 */
#include "launcher/tar_extract.h"

#include <algorithm>
#include <chrono>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace daytona::launcher {

#ifdef _WIN32

namespace {

std::filesystem::path TarPath() {
  wchar_t dir[MAX_PATH] = {};
  const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) {
    return {};
  }
  return std::filesystem::path(dir) / L"tar.exe";
}

std::string Tail(const std::string& text, size_t max_chars) {
  std::string t = text;
  while (!t.empty() && (t.back() == '\n' || t.back() == '\r' || t.back() == ' ')) {
    t.pop_back();
  }
  if (t.size() > max_chars) {
    t = "..." + t.substr(t.size() - max_chars);
  }
  return t;
}

// tar's own complaints (its lines that start with its name), without the listing it may have printed before them.
std::string ErrorLines(const std::string& output) {
  std::istringstream in(output);
  std::string line, joined;
  while (std::getline(in, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
      line.pop_back();
    }
    const size_t at = line.find("tar.exe: ");
    if (at != std::string::npos) {
      joined += (joined.empty() ? "" : "; ") + line.substr(at + 9);
    }
  }
  return joined.empty() ? Tail(output, 300) : Tail(joined, 300);
}

// Runs tar with `args` (already quoted). Output (stdout + stderr) is collected in `output`.
bool RunTar(const std::wstring& args, std::string& output, int& exit_code, const std::atomic<bool>& cancel,
            std::string& error) {
  const std::filesystem::path tar = TarPath();
  std::error_code ec;
  if (tar.empty() || !std::filesystem::is_regular_file(tar, ec)) {
    error = "Windows' tar.exe was not found";
    return false;
  }
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE read_pipe = nullptr, write_pipe = nullptr;
  if (!CreatePipe(&read_pipe, &write_pipe, &sa, 1 << 16)) {
    error = "could not create a pipe for tar.exe";
    return false;
  }
  SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);
  HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : nullptr;
  si.hStdOutput = write_pipe;
  si.hStdError = write_pipe;
  PROCESS_INFORMATION pi{};
  std::wstring cmd = L"\"" + tar.wstring() + L"\" " + args;
  const BOOL started = CreateProcessW(tar.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                      CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, nullptr, nullptr, &si, &pi);
  CloseHandle(write_pipe);
  if (nul != INVALID_HANDLE_VALUE) {
    CloseHandle(nul);
  }
  if (!started) {
    CloseHandle(read_pipe);
    error = "could not start tar.exe (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  bool cancelled = false;
  auto drain = [&] {
    for (;;) {
      DWORD avail = 0;
      if (!PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) {
        return;
      }
      char buffer[1 << 14];
      DWORD got = 0;
      if (!ReadFile(read_pipe, buffer, std::min<DWORD>(avail, sizeof(buffer)), &got, nullptr) || got == 0) {
        return;
      }
      if (output.size() < (64u << 20)) {
        output.append(buffer, got);
      }
    }
  };
  for (;;) {
    drain();
    if (cancel.load()) {
      TerminateProcess(pi.hProcess, 1);
      cancelled = true;
      WaitForSingleObject(pi.hProcess, 5000);
      break;
    }
    if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
      break;
    }
  }
  drain();
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  CloseHandle(read_pipe);
  exit_code = int(code);
  if (cancelled) {
    error = "cancelled";
    return false;
  }
  return true;
}

std::wstring Quote(const std::filesystem::path& p) { return L"\"" + p.wstring() + L"\""; }

}  // namespace

bool TarAvailable() {
  std::error_code ec;
  const auto tar = TarPath();
  return !tar.empty() && std::filesystem::is_regular_file(tar, ec);
}

bool TarListBytes(const std::filesystem::path& archive, uint64_t& total_bytes, std::string& error,
                  const std::atomic<bool>& cancel) {
  std::string output;
  int code = 0;
  if (!RunTar(L"-tvf " + Quote(archive), output, code, cancel, error)) {
    return false;
  }
  if (code != 0) {
    error = ErrorLines(output);
    if (error.empty()) {
      error = "tar.exe exited with code " + std::to_string(code);
    }
    return false;
  }
  total_bytes = 0;
  std::istringstream in(output);
  std::string line;
  while (std::getline(in, line)) {
    // "-rw-rw-r--  0 0      0      626688 Dec 24  1996 name": the size is the fifth field.
    if (line.empty() || (line[0] != '-' && line[0] != 'l')) {
      continue;
    }
    std::istringstream fields(line);
    std::string f;
    for (int i = 0; i < 5 && (fields >> f); ++i) {
    }
    if (!f.empty() && f.find_first_not_of("0123456789") == std::string::npos && f.size() < 19) {
      total_bytes += std::stoull(f);
    }
  }
  return true;
}

bool TarExtract(const std::filesystem::path& archive, const std::filesystem::path& dest, std::string& error,
                const std::atomic<bool>& cancel) {
  std::string output;
  int code = 0;
  if (!RunTar(L"-xf " + Quote(archive) + L" -C " + Quote(dest), output, code, cancel, error)) {
    return false;
  }
  if (code != 0) {
    error = ErrorLines(output);
    if (error.empty()) {
      error = "tar.exe exited with code " + std::to_string(code);
    }
    return false;
  }
  return true;
}

#else

bool TarAvailable() { return false; }
bool TarListBytes(const std::filesystem::path&, uint64_t&, std::string& error, const std::atomic<bool>&) {
  error = "archives are only opened on Windows";
  return false;
}
bool TarExtract(const std::filesystem::path&, const std::filesystem::path&, std::string& error,
                const std::atomic<bool>&) {
  error = "archives are only opened on Windows";
  return false;
}

#endif

}  // namespace daytona::launcher
