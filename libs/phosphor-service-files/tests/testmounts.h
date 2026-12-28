// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>

#include <cstdio>

/// Real disks for a test: a tmpfs in a user namespace of a child process. Only
/// that child sees the mounts, and they are in the folder of its guard.
///
/// `main()` calls `isMountChild()` and `enterNamespace()` first, and the test
/// function calls `runChild()`.
namespace TestMounts {

/// The exit code of a child on a kernel that gives no namespace.
inline constexpr int kNoNamespace = 77;

[[nodiscard]] bool isMountChild();
/// The process must have one thread, so it comes before each object of Qt.
[[nodiscard]] bool enterNamespace();
/// `options` are those of the tmpfs, such as "size=1m".
[[nodiscard]] bool mountAt(const QByteArray& path, const QByteArray& options = {});
/// The library gets the real lines of the mounts in the test folder. It counts
/// no tmpfs as a disk, so the lines get another type.
[[nodiscard]] bool listMounts();

struct ChildEnd
{
    bool isSkipped = false;
    bool isOk = false;
    QByteArray errors;
};
/// Starts this program again as a child, and waits for its end.
[[nodiscard]] ChildEnd runChild();

} // namespace TestMounts

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                               \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)
