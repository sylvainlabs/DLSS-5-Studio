#pragma once

#include "studio/base/PortableFiles.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

// The distributed ZIP is one folder with the program at its root, next to the user's
// runtime_local and logs. An update is unpacked in .studio-update/next, tried there, then
// swapped in file by file once the program has closed. Only files named by a package are
// ever moved: everything else in the folder belongs to the user.
namespace studio::portable {

inline constexpr auto packageFiles = L"package-files.txt";
inline constexpr auto nextFolder = L"next";
inline constexpr auto previousFolder = L"previous";

inline bool flatInstall(const std::filesystem::path& root) {
    return !root.empty() && !packageFlavor(root).empty() && !installedVersions(root).current.empty()
        && plainPath(root / studioName, false) && plainPath(root / workerName, false)
        && plainPath(root / packageFiles, false);
}

// True when this version was unpacked and started successfully, and only waits for a restart.
inline bool flatPrepared(const std::filesystem::path& root, std::string_view version, std::string_view digest) {
    const auto updates = root / updateFolder;
    const auto receipt = updates / preparedState;
    if (!plainPath(receipt, false)
        || readSmallFile(receipt) != std::string(version) + "\n" + std::string(digest) + "\n") return false;
    const auto next = updates / nextFolder;
    return plainPath(next, true) && flatInstall(next) && installedVersions(next).current == version
        && packageFlavor(next) == packageFlavor(root);
}

inline bool safeRelative(const std::filesystem::path& path) {
    if (path.empty() || path.has_root_path()) return false;
    for (const auto& part : path) {
        const auto& name = part.native();
        if (name.empty() || name == L"." || name == L".." || name.find(L':') != std::wstring::npos) return false;
    }
    const auto first = path.begin()->native();
    return _wcsicmp(first.c_str(), updateFolder) != 0;
}

// The list written by the package script: one relative UTF-8 path per line.
inline std::vector<std::filesystem::path> readPackageFiles(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> files;
    const auto text = readSmallFile(root / packageFiles, 4u << 20);
    for (size_t start = 0; start < text.size();) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        auto line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        start = end + 1;
        std::filesystem::path path(std::u8string(line.begin(), line.end()));
        path.make_preferred(); // an extended-length path takes no forward slash
        if (safeRelative(path)) files.push_back(path);
    }
    return files;
}

inline std::wstring foldedPath(const std::filesystem::path& path) {
    auto name = std::filesystem::path(path).make_preferred().native();
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    return name;
}

// Replaces the program's files with those of .studio-update/next. The former files stay in
// .studio-update/previous until the new version is running, so undo() can put them back.
class FlatSwap {
public:
    explicit FlatSwap(std::filesystem::path root, int patienceMs = 15000)
        : root_(extendedPath(root)), next_(root_ / updateFolder / nextFolder),
          previous_(root_ / updateFolder / previousFolder), patienceMs_(patienceMs) {}

    bool apply() {
        removeDirectoryTree(previous_);
        std::error_code error;
        if (std::filesystem::exists(previous_, error) || error) return false;
        std::vector<std::filesystem::path> incoming;
        for (std::filesystem::recursive_directory_iterator it(next_, error), end; !error && it != end; it.increment(error)) {
            if (plainPath(it->path(), true)) continue;
            const auto relative = it->path().lexically_relative(next_);
            if (!plainPath(it->path(), false) || !safeRelative(relative)) return false;
            incoming.push_back(relative);
        }
        if (error || incoming.empty()) return false;
        // The program itself goes last: an interrupted swap never leaves a new one without its files.
        std::stable_partition(incoming.begin(), incoming.end(), [](const auto& path) {
            return _wcsicmp(path.c_str(), studioName) != 0;
        });
        std::set<std::wstring> kept;
        for (const auto& path : incoming) kept.insert(foldedPath(path));
        for (const auto& path : readPackageFiles(root_))
            if (!kept.contains(foldedPath(path)) && plainPath(root_ / path, false)
                && !move(root_ / path, previous_ / path)) return undo(), false;
        for (const auto& path : incoming) {
            const auto target = root_ / path;
            if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES
                && (!plainPath(target, false) || !move(target, previous_ / path))) return undo(), false;
            if (!move(next_ / path, target)) return undo(), false;
        }
        return true;
    }

    // Newest move first, so every file returns exactly where it was.
    bool undo() {
        bool restored = true;
        patienceMs_ = (std::max)(patienceMs_, 15000);
        for (auto it = moves_.rbegin(); it != moves_.rend(); ++it)
            restored = moveOne(it->second, it->first) && restored;
        moves_.clear();
        return restored;
    }

private:
    bool move(const std::filesystem::path& from, const std::filesystem::path& to) {
        if (!moveOne(from, to)) return false;
        moves_.emplace_back(from, to);
        return true;
    }
    // A scanner can hold a file for a moment. The patience covers the whole swap.
    bool moveOne(const std::filesystem::path& from, const std::filesystem::path& to) {
        std::error_code error;
        std::filesystem::create_directories(to.parent_path(), error);
        if (error) return false;
        for (;;) {
            if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
            const auto reason = GetLastError();
            if ((reason != ERROR_SHARING_VIOLATION && reason != ERROR_ACCESS_DENIED && reason != ERROR_LOCK_VIOLATION)
                || patienceMs_ <= 0) return false;
            Sleep(100);
            patienceMs_ -= 100;
        }
    }
    std::filesystem::path root_, next_, previous_;
    int patienceMs_;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> moves_;
};

} // namespace studio::portable
