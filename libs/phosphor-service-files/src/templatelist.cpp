// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/TemplateList.h>

#include "folderscanner.h"
#include "nametext.h"
#include "stalefolders.h"

#include <PhosphorNameOrder/NameCollator.h>
#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/NodeId.h>

#include <QCollator>
#include <QFile>
#include <QHash>

#include <algorithm>
#include <utility>
#include <vector>

namespace PhosphorServiceFiles {

namespace {

bool isTemplate(const FileEntry& entry)
{
    // A pipe, a socket and a device have a type such as "inode/fifo". An entry with no id cannot be read.
    return !entry.isHidden && !entry.isSymlink && entry.kind != EntryKind::Folder && entry.id != NodeId{}
    && !entry.mimeType.startsWith(QLatin1String("inode/")) && !entry.fileName.endsWith(".desktop");
}

QString labelWithNoExtension(const QByteArray& fileName)
{
    QString label = displayText(decodeUtf8(numberedName(fileName, false).stem));
    return hasVisibleText(label) ? label : displayText(decodeUtf8(fileName));
}

QStringList labelsOf(const std::vector<FileEntry>& templates)
{
    QStringList labels;
    for (const FileEntry& entry : templates) {
        labels.append(labelWithNoExtension(entry.fileName));
    }
    // A full name can be equal to the short one of another file, so each change needs another look.
    for (bool isChanged = true; isChanged;) {
        isChanged = false;
        // A letter with an accent can be one character or two, and both look the same.
        QHash<QString, int> counts;
        for (const QString& label : std::as_const(labels)) {
            ++counts[label.normalized(QString::NormalizationForm_C)];
        }
        for (qsizetype i = 0; i < labels.size(); ++i) {
            const QString full = displayText(templates[std::size_t(i)].name);
            if (counts.value(labels[i].normalized(QString::NormalizationForm_C)) > 1 && labels[i] != full) {
                labels[i] = full;
                isChanged = true;
            }
        }
    }
    return labels;
}

} // namespace

TemplateList::TemplateList(QObject* parent)
    : QObject(parent)
    , m_scanner(std::make_unique<FolderScanner>(QStandardPaths::TemplatesLocation, QStringLiteral("template-folder")))
{
    connect(m_scanner->worker(), &FolderWorker::resultReady, this, &TemplateList::takeResult);
    connect(m_scanner->worker(), &FolderWorker::userDirsChanged, this, &TemplateList::refresh);
    connect(&StaleFolders::shared(), &StaleFolders::found, this, &TemplateList::refresh);
    refresh();
}

TemplateList::~TemplateList() = default;

QStringList TemplateList::labels() const
{
    return m_lists.labels;
}

QByteArrayList TemplateList::paths() const
{
    return m_lists.paths;
}

QStringList TemplateList::fileIds() const
{
    return m_lists.fileIds;
}

void TemplateList::refresh()
{
    const QString folder = m_scanner->start();
    if (std::exchange(m_folder, folder) != folder) {
        setLists({}); // they are of the old folder
    }
}

void TemplateList::takeResult()
{
    std::optional<FolderResult> result = m_scanner->take();
    if (!result) {
        return;
    }
    std::vector<FileEntry> templates = std::move(result->entries);
    std::erase_if(templates, [](const FileEntry& entry) {
        return !isTemplate(entry);
    });
    const QCollator collator = PhosphorNameOrder::nameCollator();
    std::ranges::sort(templates, [&collator](const FileEntry& a, const FileEntry& b) {
        const int order = PhosphorNameOrder::compareNames(collator, a.name, b.name);
        return order != 0 ? order < 0 : a.fileName < b.fileName;
    });
    if (templates.size() > std::size_t(kMaxTemplates)) {
        templates.resize(std::size_t(kMaxTemplates));
    }

    Lists lists;
    lists.labels = labelsOf(templates);
    const QByteArray folder = QFile::encodeName(m_folder) + '/';
    for (const FileEntry& entry : templates) {
        lists.paths.append(folder + entry.fileName);
        lists.fileIds.append(toText(entry.id));
    }
    setLists(std::move(lists));
}

void TemplateList::setLists(Lists lists)
{
    if (lists != m_lists) {
        m_lists = std::move(lists);
        Q_EMIT changed();
    }
}

} // namespace PhosphorServiceFiles
