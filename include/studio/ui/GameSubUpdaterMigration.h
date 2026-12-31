// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "studio/base/PortableFiles.h"

#include <QCryptographicHash>
#include <QSaveFile>

namespace studio::ui {

enum class GameSubMigration { Skipped, Updated, WriteFailed };

// 2.2.5 / 2.2.6 RadioSub keep their updater outside the replaceable app directory.
// Match only exact distributed stock scripts (both CRLF and LF), never a local fork.
inline GameSubMigration upgradeGameSubUpdater(const std::filesystem::path& root,
                                            std::string_view hostVersion) {
    using enum GameSubMigration;
    const bool is226 = hostVersion == "2.2.6";
    const bool is227 = hostVersion == "2.2.7";
    if ((!is226 && !is227) || !portable::plainPath(root, true)) return Skipped;
    const auto app = root / L"app";
    const auto folder = app / L"gamesub";
    const auto script = folder / L"update_manager.py";
    std::error_code ec;
    // A managed plug-in already selects its own host via update-version.json.
    if (std::filesystem::exists(root / L"update-version.json", ec) || ec
        || !portable::plainPath(root / L"engine.json", false)
        || !portable::plainPath(root / L"runtime", true)
        || !portable::plainPath(root / L"runtime" / L"python.exe", false)
        || !portable::plainPath(app, true) || !portable::plainPath(folder, true)
        || !portable::plainPath(script, false)) return Skipped;

    const auto size = std::filesystem::file_size(script, ec);
    if (ec || (size != 16586 && size != 16967 && size != 16595 && size != 16976)) return Skipped;
    const auto original = portable::readSmallFile(script, 16976);
    auto updated = QByteArray::fromStdString(original);
    const auto sha = QCryptographicHash::hash(updated, QCryptographicHash::Sha256).toHex();
    const bool stock225 = sha == "03104fbda6515afd18f2c0e0aea22912b08d68af7b252d0d4baca5bfc42ce499"
        || sha == "44b68f61e7fe3b0f452638b26836d8e73da3ee36db289233b8fb2c58f2a68161";
    const bool stock226 = sha == "85faec4e860aea9fdf7989bf45f657d7978a7f7bc93956aa420591ebd322e063"
        || sha == "b6a03e9d49eac21aa82a2ca29ee34a01bc55bedf1300fcebf27fd2fe7f07ed5f";
    if (is226) {
        if (!stock225) return Skipped;
        updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))",
                        "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))");
    } else {
        if (stock225) {
            updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))",
                            "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6', '2.2.7'))");
        } else if (stock226) {
            updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))",
                            "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6', '2.2.7'))");
        } else {
            return Skipped;
        }
    }
    QSaveFile output(QString::fromStdWString(script.wstring()));
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(updated) != updated.size())
        return WriteFailed;
    if (portable::readSmallFile(script, 16976) != original) return Skipped;
    return output.commit() ? Updated : WriteFailed;
}

} // namespace studio::ui
