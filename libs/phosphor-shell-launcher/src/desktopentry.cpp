// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/DesktopEntry.h>

#include <QByteArray>
#include <QByteArrayView>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSet>
#include <QStandardPaths>

#include <vector>

namespace {
// The scan is deliberately lenient: one packager's malformed file must not
// stop the launcher listing everything else. But "do not fail" and "leave no
// trace" are different decisions, and without a category an application that
// never appears in the launcher gives the user no row, no log line and
// nothing to grep.
Q_LOGGING_CATEGORY(lcDesktopEntry, "phosphorshelllauncher.desktopentry")
} // namespace

namespace PhosphorShellLauncher {

namespace {

bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

bool isAsciiAlnum(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

QByteArrayView trimAscii(QByteArrayView view)
{
    qsizetype start = 0;
    qsizetype end = view.size();
    while (start < end && isAsciiSpace(view[start])) {
        ++start;
    }
    while (end > start && isAsciiSpace(view[end - 1])) {
        --end;
    }
    return view.sliced(start, end - start);
}

// Unescape a Desktop Entry string value: \s \n \t \r \\ per the spec.
QString unescape(QString raw)
{
    if (!raw.contains(u'\\')) {
        return raw;
    }
    QString out;
    out.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QChar c = raw[i];
        if (c != u'\\' || i + 1 >= raw.size()) {
            out.append(c);
            continue;
        }
        const QChar next = raw[++i];
        switch (next.unicode()) {
        case u's':
            out.append(u' ');
            break;
        case u'n':
            out.append(u'\n');
            break;
        case u't':
            out.append(u'\t');
            break;
        case u'r':
            out.append(u'\r');
            break;
        case u'\\':
            out.append(u'\\');
            break;
        case u';':
            // The list-separator escape. Only meaningful inside a list
            // value, but harmless elsewhere, and handling it here keeps
            // splitList's scan to one job: finding unescaped separators.
            out.append(u';');
            break;
        default:
            // Unknown escape: keep both characters, the spec does not say
            // to drop them and a launcher should show something.
            out.append(c);
            out.append(next);
            break;
        }
    }
    return out;
}

// A `;`-separated list value. `\;` is a literal semicolon.
//
// Empty elements are dropped WHEREVER they occur, not only the trailing one
// the spec's convention produces, so `A;;B;` and `A;B;` parse alike.
QStringList splitList(QStringView raw)
{
    if (raw.isEmpty()) {
        return {};
    }
    QStringList out;
    QString current;
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QChar c = raw[i];
        // A backslash escapes whatever follows, so carry the PAIR through
        // verbatim and let the single unescape below resolve it. Consuming
        // only `\;` here would misread the second backslash of an escaped
        // backslash as escaping a following separator, merging two list
        // elements into one: raw `a\\;b;` is "a\" and "b", not "a\;b".
        if (c == u'\\' && i + 1 < raw.size()) {
            current.append(c);
            current.append(raw[i + 1]);
            ++i;
            continue;
        }
        if (c == u';') {
            if (!current.isEmpty()) {
                out.append(unescape(std::move(current)));
                current = QString();
            }
            continue;
        }
        current.append(c);
    }
    if (!current.isEmpty()) {
        out.append(unescape(std::move(current)));
    }
    return out;
}

bool isValidKeyUnicode(QStringView key)
{
    QStringView bare = key;
    const qsizetype open = key.indexOf(u'[');
    if (open >= 0) {
        if (!key.endsWith(u']') || open == 0 || key.size() - open < 3) {
            return false;
        }
        bare = key.left(open);
        const QStringView locale = key.mid(open + 1, key.size() - open - 2);
        for (QChar c : locale) {
            if (!c.isLetterOrNumber() && c != u'_' && c != u'.' && c != u'@' && c != u'-') {
                return false;
            }
        }
    }
    if (bare.isEmpty()) {
        return false;
    }
    for (QChar c : bare) {
        if (!c.isLetterOrNumber() && c != u'-') {
            return false;
        }
    }
    return true;
}

// Fast ASCII validation of `Key` or `Key[locale]` directly on UTF-8 bytes,
// falling back to QString only if a non-ASCII byte appears.
bool isValidKeyUtf8(QByteArrayView key, qsizetype& openBracketOut)
{
    openBracketOut = -1;
    if (key.isEmpty()) {
        return false;
    }
    for (qsizetype i = 0; i < key.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(key[i]);
        if (ch >= 128) {
            const QString u = QString::fromUtf8(key);
            if (!isValidKeyUnicode(u)) {
                return false;
            }
            openBracketOut = key.indexOf('[');
            return true;
        }
        if (key[i] == '[' && openBracketOut < 0) {
            openBracketOut = i;
        }
    }

    QByteArrayView bare = key;
    if (openBracketOut >= 0) {
        if (key.back() != ']' || openBracketOut == 0 || key.size() - openBracketOut < 3) {
            return false;
        }
        bare = key.first(openBracketOut);
        const QByteArrayView loc = key.sliced(openBracketOut + 1, key.size() - openBracketOut - 2);
        for (char c : loc) {
            if (!isAsciiAlnum(c) && c != '_' && c != '.' && c != '@' && c != '-') {
                return false;
            }
        }
    }
    if (bare.isEmpty()) {
        return false;
    }
    for (char c : bare) {
        if (!isAsciiAlnum(c) && c != '-') {
            return false;
        }
    }
    return true;
}

// The locale fallback order the spec prescribes for `Key[LOCALE]`:
// lang_COUNTRY.ENCODING@MODIFIER -> lang_COUNTRY@MODIFIER -> lang_COUNTRY ->
// lang@MODIFIER -> lang -> unlocalized. Encoding is always ignored.
std::vector<QByteArray> localeCandidatesUtf8(const QString& locale)
{
    if (locale.isEmpty()) {
        return {};
    }
    QString base = locale;
    QString modifier;
    const qsizetype at = base.indexOf(u'@');
    if (at >= 0) {
        modifier = base.mid(at + 1);
        base.truncate(at);
    }
    const qsizetype dot = base.indexOf(u'.');
    if (dot >= 0) {
        base.truncate(dot);
    }
    const QStringList parts = base.split(u'_', Qt::SkipEmptyParts);
    const QString lang = parts.isEmpty() ? base : parts.first();
    QString script;
    QString country;
    if (parts.size() == 2) {
        country = parts.at(1);
    } else if (parts.size() >= 3) {
        script = parts.at(1);
        country = parts.at(2);
    }

    QStringList forms;
    const auto offer = [&forms, &modifier](const QString& form) {
        if (form.isEmpty()) {
            return;
        }
        if (!modifier.isEmpty()) {
            forms.append(form + u'@' + modifier);
        }
        forms.append(form);
    };
    if (!script.isEmpty() && !country.isEmpty()) {
        offer(lang + u'_' + script + u'_' + country);
        offer(lang + u'_' + country);
        offer(lang + u'_' + script);
    } else if (!country.isEmpty()) {
        offer(lang + u'_' + country);
    }
    offer(lang);
    forms.removeDuplicates();

    std::vector<QByteArray> out;
    out.reserve(static_cast<std::size_t>(forms.size()));
    for (const QString& f : std::as_const(forms)) {
        out.push_back(f.toUtf8());
    }
    return out;
}

// The desktop-file id for a file under `root`: relative path, '/' -> '-',
// suffix stripped.
QString idFor(const QDir& root, const QString& filePath)
{
    static constexpr QLatin1String kSuffix(".desktop");
    QString rel = root.relativeFilePath(filePath);
    if (rel.endsWith(kSuffix)) {
        rel.chop(kSuffix.size());
    }
    rel.replace(u'/', u'-');
    return rel;
}

struct LocalizedField
{
    QByteArrayView raw;
    int bestRank = 0;
};

struct RawField
{
    QByteArrayView raw;
    bool seen = false;
};

QString decodeTrimmed(QByteArrayView view)
{
    if (view.isEmpty()) {
        return {};
    }
    return QString::fromUtf8(view).trimmed();
}

std::optional<DesktopEntry> parseWithLocales(const QString& filePath, const std::vector<QByteArray>& locales,
                                             const QString& id, QByteArray& readBuf)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }

    const qint64 fileSize = file.size();
    if (fileSize > 0) {
        readBuf.resize(static_cast<qsizetype>(fileSize));
        const qint64 bytesRead = file.read(readBuf.data(), fileSize);
        if (bytesRead < 0) {
            return std::nullopt;
        }
        readBuf.resize(static_cast<qsizetype>(bytesRead));
    } else {
        readBuf = file.readAll();
    }

    QByteArrayView content(readBuf);
    // Strip optional UTF-8 BOM to match QTextStream behavior.
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF
        && static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        content = content.sliced(3);
    }

    const int unlocalizedRank = static_cast<int>(locales.size());
    const int unsetRank = unlocalizedRank + 1;

    LocalizedField nameField{{}, unsetRank};
    LocalizedField genericNameField{{}, unsetRank};
    LocalizedField commentField{{}, unsetRank};
    LocalizedField keywordsField{{}, unsetRank};

    RawField typeField;
    RawField iconField;
    RawField execField;
    RawField dbusActivatableField;
    RawField pathField;
    RawField categoriesField;
    RawField terminalField;
    RawField noDisplayField;
    RawField hiddenField;
    RawField onlyShowInField;
    RawField notShowInField;
    RawField tryExecField;
    RawField startupWMClassField;

    const auto recordRaw = [](RawField& f, QByteArrayView val) {
        if (!f.seen) {
            f.seen = true;
            f.raw = val;
        }
    };
    const auto recordLocalized = [](LocalizedField& f, int rank, QByteArrayView val) {
        // Strictly lower rank wins. Equal rank means a duplicate of the same
        // exact key, so the first occurrence wins per spec.
        if (rank < f.bestRank) {
            f.bestRank = rank;
            f.raw = val;
        }
    };

    bool inEntryGroup = false;
    bool sawEntryGroup = false;
    qsizetype pos = 0;
    const qsizetype total = content.size();
    while (pos < total) {
        qsizetype nl = pos;
        while (nl < total && content[nl] != '\n') {
            ++nl;
        }
        QByteArrayView lineView = content.sliced(pos, nl - pos);
        pos = nl < total ? nl + 1 : total;

        const QByteArrayView view = trimAscii(lineView);
        if (view.isEmpty() || view[0] == '#') {
            continue;
        }
        if (view[0] == '[') {
            if (view.back() != ']') {
                qCDebug(lcDesktopEntry) << "ignoring malformed group header in" << filePath << ":"
                                        << QString::fromUtf8(lineView);
                continue;
            }
            inEntryGroup = (view == "[Desktop Entry]");
            sawEntryGroup = sawEntryGroup || inEntryGroup;
            continue;
        }
        if (!inEntryGroup) {
            continue;
        }
        const qsizetype eq = view.indexOf('=');
        if (eq <= 0) {
            continue;
        }
        const QByteArrayView keyView = trimAscii(view.first(eq));
        qsizetype openBracket = -1;
        if (!isValidKeyUtf8(keyView, openBracket)) {
            qCDebug(lcDesktopEntry) << "ignoring malformed key in" << filePath << ":" << QString::fromUtf8(lineView);
            continue;
        }
        const QByteArrayView valView = trimAscii(view.sliced(eq + 1));

        if (openBracket < 0) {
            // Unlocalized key dispatch.
            switch (keyView[0]) {
            case 'T':
                if (keyView == "Type") {
                    recordRaw(typeField, valView);
                } else if (keyView == "Terminal") {
                    recordRaw(terminalField, valView);
                } else if (keyView == "TryExec") {
                    recordRaw(tryExecField, valView);
                }
                break;
            case 'N':
                if (keyView == "Name") {
                    recordLocalized(nameField, unlocalizedRank, valView);
                } else if (keyView == "NoDisplay") {
                    recordRaw(noDisplayField, valView);
                } else if (keyView == "NotShowIn") {
                    recordRaw(notShowInField, valView);
                }
                break;
            case 'G':
                if (keyView == "GenericName") {
                    recordLocalized(genericNameField, unlocalizedRank, valView);
                }
                break;
            case 'C':
                if (keyView == "Comment") {
                    recordLocalized(commentField, unlocalizedRank, valView);
                } else if (keyView == "Categories") {
                    recordRaw(categoriesField, valView);
                }
                break;
            case 'I':
                if (keyView == "Icon") {
                    recordRaw(iconField, valView);
                }
                break;
            case 'E':
                if (keyView == "Exec") {
                    recordRaw(execField, valView);
                }
                break;
            case 'D':
                if (keyView == "DBusActivatable") {
                    recordRaw(dbusActivatableField, valView);
                }
                break;
            case 'P':
                if (keyView == "Path") {
                    recordRaw(pathField, valView);
                }
                break;
            case 'K':
                if (keyView == "Keywords") {
                    recordLocalized(keywordsField, unlocalizedRank, valView);
                }
                break;
            case 'H':
                if (keyView == "Hidden") {
                    recordRaw(hiddenField, valView);
                }
                break;
            case 'O':
                if (keyView == "OnlyShowIn") {
                    recordRaw(onlyShowInField, valView);
                }
                break;
            case 'S':
                if (keyView == "StartupWMClass") {
                    recordRaw(startupWMClassField, valView);
                }
                break;
            default:
                break;
            }
        } else if (!locales.empty()) {
            const QByteArrayView bare = keyView.first(openBracket);
            LocalizedField* target = nullptr;
            if (bare == "Name") {
                target = &nameField;
            } else if (bare == "GenericName") {
                target = &genericNameField;
            } else if (bare == "Comment") {
                target = &commentField;
            } else if (bare == "Keywords") {
                target = &keywordsField;
            }
            if (!target) {
                continue;
            }
            const QByteArrayView loc = keyView.sliced(openBracket + 1, keyView.size() - openBracket - 2);
            for (int r = 0; r < unlocalizedRank; ++r) {
                if (r >= target->bestRank) {
                    break;
                }
                if (loc == locales[static_cast<std::size_t>(r)]) {
                    recordLocalized(*target, r, valView);
                    break;
                }
            }
        }
    }

    if (!sawEntryGroup || !typeField.seen || typeField.raw != "Application") {
        return std::nullopt;
    }

    QString name = unescape(decodeTrimmed(nameField.raw));
    if (name.isEmpty()) {
        return std::nullopt;
    }

    QString exec = unescape(decodeTrimmed(execField.raw));
    const bool dbusActivatable = dbusActivatableField.seen && dbusActivatableField.raw == "true";
    if (exec.isEmpty() && !dbusActivatable) {
        return std::nullopt;
    }

    if (tryExecField.seen && !tryExecField.raw.isEmpty()) {
        const QString tryExec = unescape(decodeTrimmed(tryExecField.raw));
        if (!tryExec.isEmpty()) {
            const bool found = QDir::isAbsolutePath(tryExec) ? QFileInfo(tryExec).isExecutable()
                                                             : !QStandardPaths::findExecutable(tryExec).isEmpty();
            if (!found) {
                return std::nullopt;
            }
        }
    }

    DesktopEntry entry;
    entry.id = id.isEmpty() ? idFor(QFileInfo(filePath).dir(), filePath) : id;
    entry.filePath = filePath;
    entry.name = std::move(name);
    entry.genericName = unescape(decodeTrimmed(genericNameField.raw));
    entry.comment = unescape(decodeTrimmed(commentField.raw));
    entry.icon = unescape(decodeTrimmed(iconField.raw));
    entry.exec = std::move(exec);
    entry.path = unescape(decodeTrimmed(pathField.raw));
    entry.startupWMClass = unescape(decodeTrimmed(startupWMClassField.raw));
    entry.keywords = splitList(decodeTrimmed(keywordsField.raw));
    entry.categories = splitList(decodeTrimmed(categoriesField.raw));
    entry.terminal = terminalField.seen && terminalField.raw == "true";
    entry.noDisplay = noDisplayField.seen && noDisplayField.raw == "true";
    entry.hidden = hiddenField.seen && hiddenField.raw == "true";
    entry.onlyShowIn = splitList(decodeTrimmed(onlyShowInField.raw));
    entry.notShowIn = splitList(decodeTrimmed(notShowInField.raw));
    return entry;
}

} // namespace

std::optional<DesktopEntry> DesktopEntry::parse(const QString& filePath, const QString& locale, const QString& id)
{
    const std::vector<QByteArray> locales = localeCandidatesUtf8(locale);
    QByteArray readBuf;
    return parseWithLocales(filePath, locales, id, readBuf);
}

QStringList DesktopEntry::execArgs() const
{
    // The spec's quoting: arguments are separated by spaces; an argument
    // containing spaces or reserved characters is double-quoted, and
    // inside quotes a backslash escapes " ` $ \. Field codes are then
    // removed from the resulting arguments, and %% is a literal percent.
    QStringList args;
    QString current;
    bool inQuotes = false;
    bool haveArg = false;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        const QChar c = exec[i];
        if (inQuotes) {
            // Only " ` $ and \\ may be escaped inside quotes. A backslash
            // before anything else is a literal backslash, and swallowing it
            // corrupted a Windows-style path or a regex in an Exec line.
            if (c == u'\\' && i + 1 < exec.size()
                && (exec[i + 1] == u'"' || exec[i + 1] == u'`' || exec[i + 1] == u'$' || exec[i + 1] == u'\\')) {
                current.append(exec[++i]);
            } else if (c == u'"') {
                inQuotes = false;
            } else {
                current.append(c);
            }
            continue;
        }
        if (c == u'"') {
            inQuotes = true;
            haveArg = true;
            continue;
        }
        if (c.isSpace()) {
            if (haveArg) {
                args.append(current);
                current.clear();
                haveArg = false;
            }
            continue;
        }
        current.append(c);
        haveArg = true;
    }
    if (haveArg) {
        args.append(current);
    }

    // Field codes. A whole argument that is one code (the common "%U")
    // disappears; a code embedded in an argument is cut out of it.
    QStringList out;
    out.reserve(args.size());
    for (const QString& arg : std::as_const(args)) {
        QString cleaned;
        cleaned.reserve(arg.size());
        for (qsizetype i = 0; i < arg.size(); ++i) {
            if (arg[i] != u'%' || i + 1 >= arg.size()) {
                cleaned.append(arg[i]);
                continue;
            }
            const QChar code = arg[++i];
            if (code == u'%') {
                cleaned.append(u'%');
            }
            // Every other code (f u F U d D n N i c k v m) is dropped.
        }
        // An argument that was ONLY a field code contributes nothing; an
        // argument that was empty to begin with ("") is kept.
        if (!cleaned.isEmpty() || arg.isEmpty()) {
            out.append(std::move(cleaned));
        }
    }
    return out;
}

bool DesktopEntry::showsOn(const QStringList& currentDesktop) const
{
    if (!onlyShowIn.isEmpty()) {
        bool listed = false;
        for (const QString& de : currentDesktop) {
            if (onlyShowIn.contains(de)) {
                listed = true;
                break;
            }
        }
        if (!listed) {
            return false;
        }
    }
    for (const QString& de : currentDesktop) {
        if (notShowIn.contains(de)) {
            return false;
        }
    }
    return true;
}

QStringList DesktopEntryScanner::defaultDirectories()
{
    return QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
}

QList<DesktopEntry> DesktopEntryScanner::scan(const QStringList& directories, const QString& locale,
                                              const QStringList& currentDesktop)
{
    QList<DesktopEntry> out;
    QSet<QString> seen;
    const std::vector<QByteArray> locales = localeCandidatesUtf8(locale);
    QByteArray readBuf;
    readBuf.reserve(8192);

    for (const QString& dirPath : directories) {
        const QDir root(dirPath);
        if (!root.exists()) {
            continue;
        }
        QDirIterator it(dirPath, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString filePath = it.next();
            const QString id = idFor(root, filePath);
            // First directory to define an id wins. Recorded BEFORE
            // parsing so a user's deliberately broken override still
            // shadows the system entry rather than letting it through.
            if (seen.contains(id)) {
                qCDebug(lcDesktopEntry) << "id" << id << "already claimed; ignoring" << filePath;
                continue;
            }
            seen.insert(id);
            auto entry = parseWithLocales(filePath, locales, id, readBuf);
            if (!entry) {
                qCDebug(lcDesktopEntry) << "skipping" << filePath
                                        << "(unreadable, not Type=Application, or missing Name or Exec)";
                continue;
            }
            if (entry->noDisplay || entry->hidden || !entry->showsOn(currentDesktop)) {
                qCDebug(lcDesktopEntry) << "hiding" << filePath << "(NoDisplay" << entry->noDisplay << "Hidden"
                                        << entry->hidden << "shows on" << currentDesktop
                                        << entry->showsOn(currentDesktop) << ")";
                continue;
            }
            out.append(std::move(*entry));
        }
    }
    return out;
}

} // namespace PhosphorShellLauncher
