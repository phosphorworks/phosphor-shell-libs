// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QCollator>
#include <QLocale>
#include <QStringView>

namespace PhosphorNameOrder {

/// The collator for names that a person reads. A capital letter is beside its
/// small one, a letter with an accent beside the same letter without it, and 2
/// comes before 10. The C locale compares the codes of the letters, so it gets
/// the English order. Two threads must not share a collator.
[[nodiscard]] inline QCollator nameCollator()
{
    const QLocale locale = QLocale().collation();
    QCollator collator(locale.language() == QLocale::C ? QLocale(QLocale::English) : locale);
    collator.setNumericMode(true);
    return collator;
}

/// Below 0 when `a` comes first. It is 0 only for equal names.
[[nodiscard]] inline int compareNames(const QCollator& collator, QStringView a, QStringView b)
{
    const int order = collator.compare(a, b);
    return order != 0 ? order : a.compare(b);
}

} // namespace PhosphorNameOrder
