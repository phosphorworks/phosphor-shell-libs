// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"
#include "filecopy.h"

#include <QByteArray>
#include <QtClassHelperMacros>

#include <expected>
#include <memory>

namespace PhosphorServiceFiles {

/// True when an entry can go into an archive with this path, so that each program unpacks the same
/// names. The names there are UTF-8, some programs take a backslash for a slash, and a path has
/// 65535 bytes at most.
[[nodiscard]] bool canPackPath(const QByteArray& path);

/// Writes a zip archive into an open, new file.
///
/// The archive has the content, the names, the rights and the times. It has no owner. The
/// faults of the archive are `Target` and have no path. An object works in one thread, and
/// that thread has another character set of the C library until the object goes.
class ZipWriter
{
public:
    /// `file` must live as long as the writer.
    explicit ZipWriter(const Descriptor& file);
    Q_DISABLE_COPY_MOVE(ZipWriter)
    /// Without `finish()`, the file has no list of its entries, so no program takes it for an
    /// archive.
    ~ZipWriter();

    [[nodiscard]] std::expected<void, CopyFault> begin();
    /// `path` is the one in the archive, with "/" between the names.
    [[nodiscard]] std::expected<void, CopyFault> addFolder(const QByteArray& path, const Node& node);
    [[nodiscard]] std::expected<void, CopyFault> addLink(const QByteArray& path, const Node& node,
                                                         const QByteArray& target);
    /// Reads all of `source`. `node` is its state from before. The fault is `Changed` when the file is
    /// another one at the end, also when it has the same size.
    [[nodiscard]] std::expected<void, CopyFault> addFile(const QByteArray& path, const Node& node,
                                                         const Descriptor& source, const CopyMeter& meter);
    /// Writes the list of the entries. The archive is complete then.
    [[nodiscard]] std::expected<void, CopyFault> finish();

private:
    class Work;
    const std::unique_ptr<Work> m_work;
};

} // namespace PhosphorServiceFiles
