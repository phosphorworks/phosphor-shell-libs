// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorDesktopLaunch/ValueText.h>

#include <QStringDecoder>

namespace PhosphorDesktopLaunch {

QString decodeUtf8(const QByteArray& bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    return decoder.decode(bytes);
}

QString shortText(const QString& value)
{
    constexpr qsizetype most = 256;
    if (value.size() <= most) {
        return value;
    }
    return value.first(value[most - 1].isHighSurrogate() ? most - 1 : most) + u'\u2026';
}

QByteArray unescapedValue(QByteArrayView value, QByteArrayView others)
{
    QByteArray text;
    text.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 == value.size()) {
            text.append(value[i]);
            continue;
        }
        const char escape = value[++i];
        switch (escape) {
        case 's':
            text.append(' ');
            break;
        case 'n':
            text.append('\n');
            break;
        case 't':
            text.append('\t');
            break;
        case 'r':
            text.append('\r');
            break;
        case '\\':
            text.append('\\');
            break;
        default:
            if (!others.contains(escape)) {
                text.append('\\');
            }
            text.append(escape);
        }
    }
    return text;
}

} // namespace PhosphorDesktopLaunch
