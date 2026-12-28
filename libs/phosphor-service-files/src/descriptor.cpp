// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "descriptor.h"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

Descriptor::~Descriptor()
{
    if (m_fd >= 0) {
        ::close(m_fd);
    }
}

void CloseListing::operator()(DIR* listing) const
{
    ::closedir(listing);
}

Listing openListing(int folder, const char* name)
{
    // closedir() closes the descriptor that fdopendir() gets, so it gets one of
    // its own.
    const int fd = ::openat(folder, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return {};
    }
    Listing listing(::fdopendir(fd));
    if (!listing) {
        const int error = errno;
        ::close(fd);
        errno = error;
    }
    return listing;
}

const char* nextName(const Listing& listing)
{
    for (;;) {
        errno = 0;
        const dirent* const item = ::readdir(listing.get());
        if (!item) {
            return nullptr;
        }
        if (std::strcmp(item->d_name, ".") != 0 && std::strcmp(item->d_name, "..") != 0) {
            return item->d_name;
        }
    }
}

} // namespace PhosphorServiceFiles
