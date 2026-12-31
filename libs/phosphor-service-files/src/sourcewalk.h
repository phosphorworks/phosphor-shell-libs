// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "copyfault.h"
#include "descriptor.h"
#include "entrymove.h"

#include <QByteArray>
#include <QByteArrayList>

#include <expected>
#include <optional>
#include <vector>

namespace PhosphorServiceFiles {

/// Goes through an entry with all that is in it, one step at a time.
///
/// It works with open folders, one at a time, so a deep tree takes no stack and
/// no more descriptors. It follows no link and enters no other mount. It opens
/// only folders. Each other entry comes as a descriptor with `O_PATH`, which
/// does not wait for a pipe and does nothing to a device.
///
/// It leaves out the hidden part of each other copy of this process that runs
/// (`RunningCopies`).
class SourceWalk
{
public:
    enum class Step : quint8 {
        /// A file or a link.
        Entry,
        /// A folder. `folder()` is this one now.
        Enter,
        /// The end of a folder. `folder()` is the one that holds it, and for the
        /// first entry it is not valid.
        Leave,
        End,
    };
    struct Item
    {
        Step step = Step::End;
        QByteArray name = {};
        /// For `Leave`, it is what `Enter` gave.
        Node node = {};
        /// For `Entry` and `Leave`, the entry itself. The one of a folder can be
        /// read.
        Descriptor file{};
    };

    /// What a pipe, a socket or a device is for the walk. It is never opened.
    enum class Specials : quint8 {
        /// The fault `SpecialFile`.
        Refuse,
        /// An entry as each other one.
        Allow,
    };

    /// `parent` must live as long as the walk. `forbidden` is a folder that the
    /// walk must not find (`IntoItself`).
    SourceWalk(const Descriptor& parent, QByteArray name, std::optional<NodeId> forbidden = std::nullopt,
               Specials specials = Specials::Refuse);

    /// After a fault of one entry of a folder, the next call goes on with the entry
    /// after it. After each other fault, the walk has no more steps.
    [[nodiscard]] std::expected<Item, CopyFault> next();
    [[nodiscard]] const Descriptor& folder() const
    {
        return m_folder;
    }
    /// The path of an entry of `folder()`, from the first entry on.
    [[nodiscard]] QByteArray pathOf(const QByteArray& name) const;
    /// The path of the entry that `next()` gave last.
    [[nodiscard]] QByteArray pathOf(const Item& item) const
    {
        return item.step == Step::Enter ? pathOf(QByteArray()).chopped(1) : pathOf(item.name);
    }

private:
    struct Level
    {
        QByteArray name;
        Node node;
        /// The folder that holds it.
        NodeId parent;
        QByteArrayList names;
        qsizetype next = 0;
    };

    /// Nothing for an entry to leave out.
    [[nodiscard]] std::expected<std::optional<Item>, CopyFault> open(const Descriptor& parent, const QByteArray& name);
    [[nodiscard]] std::expected<Item, CopyFault> leave();

    const Descriptor& m_parent;
    const QByteArray m_name;
    const std::optional<NodeId> m_forbidden;
    const Specials m_specials;
    /// The first entry. Its mount is the one of the walk.
    std::optional<Node> m_start;
    Descriptor m_folder;
    std::vector<Level> m_levels;
};

/// Opens a file that a walk found, to read it. It is that file also when a pipe has its name now. When
/// the result is not valid, `errno` tells why.
[[nodiscard]] Descriptor openFound(const Descriptor& file);

} // namespace PhosphorServiceFiles
