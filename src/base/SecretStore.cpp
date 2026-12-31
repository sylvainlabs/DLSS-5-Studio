// SPDX-License-Identifier: GPL-3.0-only
#include "studio/base/SecretStore.h"

#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <limits>
#include <stdexcept>

namespace studio::secrets {
namespace {

struct LocalBlob {
    DATA_BLOB value{};
    ~LocalBlob() {
        if (value.pbData) { SecureZeroMemory(value.pbData, value.cbData); LocalFree(value.pbData); }
    }
};

std::wstring entropyFor(const wchar_t* purpose) { return std::wstring(L"DLSS 5 Studio/1/") + purpose; }

DATA_BLOB blobOf(std::wstring& text) {
    return {DWORD(text.size() * sizeof(wchar_t)), reinterpret_cast<BYTE*>(text.data())};
}

DATA_BLOB blobOf(std::span<const uint8_t> bytes) {
    return {DWORD(bytes.size()), const_cast<BYTE*>(bytes.data())};
}

} // namespace

void wipe(void* data, size_t size) noexcept {
    if (data && size) SecureZeroMemory(data, size);
}

void wipe(std::string& text) noexcept {
    // resize within the capacity does not allocate, and reaches what a longer value left behind.
    text.resize(text.capacity());
    wipe(text.data(), text.size());
    text.clear();
}

Bytes& Bytes::operator=(Bytes&& other) noexcept {
    if (this != &other) { wipe(data.data(), data.size()); data = std::move(other.data); }
    return *this;
}
Bytes::~Bytes() { wipe(data.data(), data.size()); }

std::filesystem::path root() {
    PWSTR raw = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw);
    if (FAILED(hr)) { CoTaskMemFree(raw); throw std::runtime_error("Cannot resolve the user data directory"); }
    std::filesystem::path result(raw);
    CoTaskMemFree(raw);
    return result / L"DLSS 5 Studio";
}

std::vector<uint8_t> seal(std::span<const uint8_t> plain, const wchar_t* purpose) {
    if (plain.empty() || plain.size() > (std::numeric_limits<DWORD>::max)()) return {};
    DATA_BLOB input = blobOf(plain);
    std::wstring entropyText = entropyFor(purpose);
    DATA_BLOB entropy = blobOf(entropyText);
    LocalBlob out;
    if (!CryptProtectData(&input, L"DLSS 5 Studio", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out.value)) return {};
    return {out.value.pbData, out.value.pbData + out.value.cbData};
}

std::optional<Bytes> unseal(std::span<const uint8_t> sealed, const wchar_t* purpose) {
    if (sealed.empty() || sealed.size() > (std::numeric_limits<DWORD>::max)()) return std::nullopt;
    DATA_BLOB input = blobOf(sealed);
    std::wstring entropyText = entropyFor(purpose);
    DATA_BLOB entropy = blobOf(entropyText);
    LocalBlob out;
    if (!CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out.value)) return std::nullopt;
    return Bytes(std::vector<uint8_t>(out.value.pbData, out.value.pbData + out.value.cbData));
}

bool writeFile(const std::filesystem::path& file, std::span<const uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > (std::numeric_limits<DWORD>::max)()) return false;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec) return false;
    auto temp = file;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId()) + L"." +
            std::to_wstring(GetTickCount64()) + L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(handle, bytes.data(), DWORD(bytes.size()), &written, nullptr) && written == bytes.size();
    if (ok) ok = FlushFileBuffers(handle) != FALSE;
    CloseHandle(handle);
    if (ok) ok = MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) DeleteFileW(temp.c_str());
    return ok;
}

bool removeFile(const std::filesystem::path& file) {
    if (DeleteFileW(file.c_str())) return true;
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

} // namespace studio::secrets
