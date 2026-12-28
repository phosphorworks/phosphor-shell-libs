// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QtClassHelperMacros>

#include <memory>
#include <utility>

#include <dirent.h>

namespace PhosphorServiceFiles {

/// A file descriptor that closes itself.
class Descriptor
{
public:
    explicit Descriptor(int fd = -1)
        : m_fd(fd)
    {
    }
    Descriptor(Descriptor&& other) noexcept
        : m_fd(std::exchange(other.m_fd, -1))
    {
    }
    Descriptor& operator=(Descriptor&& other) noexcept
    {
        std::swap(m_fd, other.m_fd);
        return *this;
    }
    Q_DISABLE_COPY(Descriptor)
    ~Descriptor();

    [[nodiscard]] int get() const
    {
        return m_fd;
    }
    /// Gives the descriptor away. The caller closes it.
    [[nodiscard]] int release()
    {
        return std::exchange(m_fd, -1);
    }
    [[nodiscard]] bool isValid() const
    {
        return m_fd >= 0;
    }

private:
    int m_fd = -1;
};

struct CloseListing
{
    void operator()(DIR* listing) const;
};
using Listing = std::unique_ptr<DIR, CloseListing>;

/// Opens the list of the names in a folder. `name` is relative to the open
/// folder, and a link is not followed. On failure, the result is empty and
/// `errno` tells why.
[[nodiscard]] Listing openListing(int folder, const char* name = ".");

/// The next name but "." and "..", or null. At the end `errno` is 0.
[[nodiscard]] const char* nextName(const Listing& listing);

} // namespace PhosphorServiceFiles
