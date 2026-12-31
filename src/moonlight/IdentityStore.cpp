// SPDX-License-Identifier: GPL-3.0-only
#include "studio/moonlight/IdentityStore.h"
#include "studio/base/SecretStore.h"

#include <windows.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace studio::moonlight {

namespace {

constexpr char kMagic[4] = {'V', 'M', 'L', '1'};

constexpr const wchar_t* kPurpose = L"moonlight identity";

void put(std::vector<uint8_t>& out, const std::string& text) {
    const uint32_t size = uint32_t(text.size());
    for (unsigned i = 0; i < 4; ++i) out.push_back(uint8_t(size >> (8 * i)));
    out.insert(out.end(), text.begin(), text.end());
}

bool take(const uint8_t*& cursor, const uint8_t* end, std::string& text) {
    if (end - cursor < 4) return false;
    const uint32_t size = uint32_t(cursor[0]) | (uint32_t(cursor[1]) << 8) | (uint32_t(cursor[2]) << 16) | (uint32_t(cursor[3]) << 24);
    cursor += 4;
    if (size > (1u << 16) || size_t(end - cursor) < size) return false;
    text.assign(reinterpret_cast<const char*>(cursor), size);
    cursor += size;
    return true;
}

} // namespace

std::filesystem::path dataDirectory() {
    // Tests and demos point this somewhere disposable; it is not a user setting.
    wchar_t override[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"STUDIO_MOONLIGHT_DATA", override, MAX_PATH) > 0) return std::filesystem::path(override);
    return secrets::root() / L"moonlight";
}

std::optional<Identity> loadIdentity(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::vector<uint8_t> encrypted((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (encrypted.empty() || encrypted.size() > (1u << 20)) return std::nullopt;
    const auto plain = secrets::unseal(encrypted, kPurpose);
    if (!plain) return std::nullopt;
    const uint8_t* cursor = plain->data.data();
    const uint8_t* end = cursor + plain->data.size();
    if (end - cursor < 4 || std::memcmp(cursor, kMagic, 4) != 0) return std::nullopt;
    cursor += 4;
    Identity identity;
    if (!take(cursor, end, identity.uniqueId) || !take(cursor, end, identity.certPem) || !take(cursor, end, identity.keyPem) || cursor != end)
        return std::nullopt;
    if (!identity.valid()) return std::nullopt;
    return identity;
}

bool saveIdentity(const std::filesystem::path& file, const Identity& identity) {
    if (!identity.valid()) return false;
    secrets::Bytes plain;
    // Reserved up front: growing would leave copies of the key behind.
    plain.data.reserve(16 + identity.uniqueId.size() + identity.certPem.size() + identity.keyPem.size());
    plain.data.insert(plain.data.end(), kMagic, kMagic + 4);
    put(plain.data, identity.uniqueId);
    put(plain.data, identity.certPem);
    put(plain.data, identity.keyPem);
    return secrets::writeFile(file, secrets::seal(plain.data, kPurpose));
}

Identity loadOrCreateIdentity(const std::filesystem::path& file, bool* created) {
    if (auto existing = loadIdentity(file)) {
        if (created) *created = false;
        return *existing;
    }
    Identity fresh = createIdentity();
    if (!saveIdentity(file, fresh)) throw std::runtime_error("The Moonlight identity could not be saved");
    if (created) *created = true;
    return fresh;
}

} // namespace studio::moonlight
