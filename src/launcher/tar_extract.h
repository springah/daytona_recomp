/**
 * @file        tar_extract.h
 * @brief       Opens zip / 7z / rar archives with Windows' own tar.exe (bsdtar, %SystemRoot%\System32\tar.exe).
 *
 * No inflate and no library of our own: the archive is handed to the tool Windows ships. The full path is used
 * (never a PATH lookup) and the process runs without a console window. Windows only; elsewhere every call fails.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace daytona::launcher {

bool TarAvailable();

// Sums the sizes `tar -t` lists (the unpacked size). False with `error` set when tar cannot read the archive.
bool TarListBytes(const std::filesystem::path& archive, uint64_t& total_bytes, std::string& error,
                  const std::atomic<bool>& cancel);

// Unpacks `archive` into the (existing, empty) folder `dest`. False with `error` (tar's own words) on failure or
// when `cancel` went true (error "cancelled").
bool TarExtract(const std::filesystem::path& archive, const std::filesystem::path& dest, std::string& error,
                const std::atomic<bool>& cancel);

}  // namespace daytona::launcher
