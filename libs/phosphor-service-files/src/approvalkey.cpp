// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "approvalkey.h"

#include "nametext.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>

#include <algorithm>

namespace PhosphorServiceFiles {

namespace {

QByteArray sha256(QByteArrayView bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

/// True when the command can have a part that is not in the content. In a line
/// that breaks the rules, a quote or a backslash can stand between the two
/// characters of a code. "%%k" counts too, and that only asks the user once
/// more.
bool usesFields(QByteArray exec)
{
    exec.replace('"', "").replace('\\', "");
    return exec.contains("%k") || exec.contains("%c");
}

} // namespace

QByteArray pathOfEntry(const QString& folder, const QByteArray& fileName)
{
    QByteArray path = QFile::encodeName(QDir::cleanPath(folder));
    if (!path.endsWith('/')) {
        path.append('/');
    }
    return path.append(fileName);
}

QString locationOf(const QByteArray& path)
{
    const QString text = decodeUtf8(path);
    return text.toUtf8() == path ? text : QString::fromLatin1("file://" + path.toPercentEncoding("/"));
}

QByteArray approvalKey(QByteArrayView content, const AppFile& app, const QString& location)
{
    const QByteArray digest = sha256(content);
    if (!usesFields(app.exec) && std::ranges::none_of(app.actions, [](const AppAction& action) {
            return usesFields(action.exec);
        })) {
        return digest;
    }
    // Each part has 32 bytes, so no two sets of values give the same bytes. The
    // start is no .desktop file, so no content gives them either.
    return sha256(
        QByteArray("app link with fields\n" + digest + sha256(location.toUtf8()) + sha256(app.name.toUtf8())));
}

} // namespace PhosphorServiceFiles
