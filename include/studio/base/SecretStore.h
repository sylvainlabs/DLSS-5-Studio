// SPDX-License-Identifier: GPL-3.0-only
// Sign-ins and pairing keys on disk: one place for the folder, the encryption and
// the file writes, so every streaming source protects them the same way.
//
// Sealed with Windows DPAPI for the current Windows user. The purpose is part of the
// seal: a file made for one use does not open as another, nor by a program that only
// knows the generic DPAPI call. It is not a defence against malware already running
// as the same Windows user; no local storage is.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace studio::secrets {

void wipe(void* data, size_t size) noexcept;
void wipe(std::string& text) noexcept;   // whole capacity, then empties it

// Plain secret bytes, zeroed when they go away.
struct Bytes {
    std::vector<uint8_t> data;
    Bytes() = default;
    explicit Bytes(std::vector<uint8_t> value) : data(std::move(value)) {}
    Bytes(Bytes&&) noexcept = default;
    Bytes& operator=(Bytes&& other) noexcept;
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes();
};

// %LOCALAPPDATA%\DLSS 5 Studio, on this PC only: never inside the portable folder, which
// gets copied and zipped, and never shared with another program's sign-ins. Throws when
// Windows cannot name the folder.
std::filesystem::path root();

std::vector<uint8_t> seal(std::span<const uint8_t> plain, const wchar_t* purpose);   // empty on failure
std::optional<Bytes> unseal(std::span<const uint8_t> sealed, const wchar_t* purpose);

// Temporary file, flush, then replace. The previous file survives a failure.
bool writeFile(const std::filesystem::path& file, std::span<const uint8_t> bytes);
// True when the file is gone, also when it never existed.
bool removeFile(const std::filesystem::path& file);

} // namespace studio::secrets
