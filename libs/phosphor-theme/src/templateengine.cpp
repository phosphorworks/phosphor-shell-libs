// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/TemplateEngine.h>

#include "phosphortheme_logging.h"
#include "themecore.h"

#include <QColor>
#include <QDebug>
#include <QFile>
#include <QSaveFile>
#include <QString>
#include <QVarLengthArray>
#include <QVariant>

#include <algorithm>
#include <cstdint>

// Definition of the library-wide logging category declared in
// phosphortheme_logging.h. Lives here (any one TU works) so the
// QLoggingCategory storage exists exactly once.
Q_LOGGING_CATEGORY(lcPhosphorTheme, "phosphor.theme")

namespace PhosphorTheme {

QString TemplateEngine::render(const QString& templateSource, const QVariantMap& tokens)
{
    const QStringView source(templateSource);
    ThemeCore::PlaceholderSpan span;
    if (!ThemeCore::findNextPlaceholder(source, 0, span)) {
        return templateSource;
    }

    // QVariantMap iterates in ascending key order, so one pass builds a
    // pre-sorted stack SoA table for palettes up to 128 tokens. Binary search
    // then resolves placeholders directly by QStringView.
    constexpr qsizetype kInlineTokens = 128;
    QVarLengthArray<QStringView, kInlineTokens> tokenNames;
    QVarLengthArray<uint32_t, kInlineTokens> tokenArgb;
    QVarLengthArray<float, kInlineTokens> tokenAlphaF;
    QVarLengthArray<uint8_t, kInlineTokens> tokenValid;
    const qsizetype count = tokens.size();
    tokenNames.reserve(count);
    tokenArgb.reserve(count);
    tokenAlphaF.reserve(count);
    tokenValid.reserve(count);
    for (auto it = tokens.constBegin(); it != tokens.constEnd(); ++it) {
        tokenNames.append(QStringView(it.key()));
        const QColor c = it.value().value<QColor>();
        if (c.isValid()) {
            tokenArgb.append(static_cast<uint32_t>(c.rgba()));
            tokenAlphaF.append(c.alphaF());
            tokenValid.append(1u);
        } else {
            tokenArgb.append(0u);
            tokenAlphaF.append(0.0f);
            tokenValid.append(0u);
        }
    }

    QString result;
    result.reserve(templateSource.size() + count * 16);

    char16_t formatBuf[48];
    qsizetype cursor = 0;
    do {
        result.append(source.mid(cursor, span.start - cursor));

        const auto found = std::lower_bound(tokenNames.cbegin(), tokenNames.cend(), span.name);
        if (found == tokenNames.cend() || *found != span.name) {
            qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme: unknown token in template:" << span.name;
            result.append(source.mid(span.start, span.end - span.start));
        } else {
            const qsizetype idx = found - tokenNames.cbegin();
            if (tokenValid[idx] == 0u) {
                qCWarning(lcPhosphorTheme).noquote()
                    << "phosphor-theme: template token" << span.name
                    << "has a non-color value; render() expects a QColor-normalized token map. Leaving placeholder in "
                       "place";
                result.append(source.mid(span.start, span.end - span.start));
            } else {
                const ThemeCore::ColorField field = ThemeCore::parseColorField(span.field);
                if (field == ThemeCore::ColorField::Unknown) {
                    qCWarning(lcPhosphorTheme).noquote() << "phosphor-theme: unknown template field" << span.field
                                                         << "on token" << span.name << ", falling back to hex";
                }
                const qsizetype written =
                    ThemeCore::formatColorField(tokenArgb[idx], tokenAlphaF[idx], field, formatBuf);
                result.append(QStringView(formatBuf, written));
            }
        }
        cursor = span.end;
    } while (ThemeCore::findNextPlaceholder(source, cursor, span));

    result.append(source.mid(cursor));
    return result;
}

bool TemplateEngine::renderFile(const QString& templatePath, const QString& outPath, const QVariantMap& tokens)
{
    QFile in(templatePath);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qCWarning(lcPhosphorTheme).noquote()
            << "phosphor-theme: cannot open template" << templatePath << ", " << in.errorString();
        return false;
    }
    const auto raw = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        qCWarning(lcPhosphorTheme).noquote()
            << "phosphor-theme: short read on template" << templatePath << ", " << in.errorString();
        return false;
    }
    const auto src = QString::fromUtf8(raw);
    in.close();

    const auto rendered = render(src, tokens);
    const auto payload = rendered.toUtf8();

    QSaveFile out(outPath);
    out.setDirectWriteFallback(true);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qCWarning(lcPhosphorTheme).noquote()
            << "phosphor-theme: cannot write rendered output" << outPath << ", " << out.errorString();
        return false;
    }
    const qint64 written = out.write(payload);
    if (written != payload.size()) {
        qCWarning(lcPhosphorTheme).noquote()
            << "phosphor-theme: short write on rendered output" << outPath << ", " << out.errorString();
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        qCWarning(lcPhosphorTheme).noquote()
            << "phosphor-theme: commit failed on rendered output" << outPath << ", " << out.errorString();
        return false;
    }
    return true;
}

} // namespace PhosphorTheme
