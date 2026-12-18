// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellFilePicker/phosphorshellfilepicker_export.h>

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace PhosphorShellFilePicker {

/// One rule inside a file filter, matching xdg-desktop-portal's `(us)` wire format.
struct PHOSPHORSHELLFILEPICKER_EXPORT FilterRule
{
    enum class Kind : quint32 {
        Glob = 0,
        MimeType = 1,
    };

    Kind kind = Kind::Glob;
    QString pattern;

    [[nodiscard]] bool operator==(const FilterRule& other) const = default;
};

/// A named file filter with one or more glob or MIME rules.
struct PHOSPHORSHELLFILEPICKER_EXPORT FileFilter
{
    QString label;
    QList<FilterRule> rules;

    [[nodiscard]] bool operator==(const FileFilter& other) const = default;
};

/// Filesystem and places model backing a file picker dialog.
///
/// It enumerates places, breadcrumbs, and sorted directory entries.
/// It also handles filter matching, raster thumbnails, overwrite detection,
/// and validated folder creation.
class PHOSPHORSHELLFILEPICKER_EXPORT FilePickerModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QString currentPath READ currentPath WRITE setCurrentPath NOTIFY currentPathChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY breadcrumbsChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(QVariantList filters READ filters WRITE setFilters NOTIFY filtersChanged)
    Q_PROPERTY(int activeFilterIndex READ activeFilterIndex WRITE setActiveFilterIndex NOTIFY activeFilterIndexChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(bool fileExists READ fileExists NOTIFY fileExistsChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit FilePickerModel(QObject* parent = nullptr);
    ~FilePickerModel() override;

    [[nodiscard]] QString mode() const;
    void setMode(const QString& mode);

    [[nodiscard]] QString currentPath() const;
    void setCurrentPath(const QString& path);

    [[nodiscard]] QVariantList places() const;
    [[nodiscard]] QVariantList breadcrumbs() const;
    [[nodiscard]] QVariantList entries() const;

    [[nodiscard]] QVariantList filters() const;
    void setFilters(const QVariantList& filters);

    [[nodiscard]] QList<FileFilter> structuredFilters() const;
    void setStructuredFilters(const QList<FileFilter>& filters, int activeIndex = 0);

    [[nodiscard]] int activeFilterIndex() const;
    void setActiveFilterIndex(int index);

    [[nodiscard]] QString fileName() const;
    void setFileName(const QString& fileName);

    [[nodiscard]] bool fileExists() const;

    [[nodiscard]] bool showHidden() const;
    void setShowHidden(bool showHidden);

    [[nodiscard]] QString lastError() const;

    /// Populate places and navigate to the home directory on first use.
    /// Safe to call repeatedly. Performs no I/O once initialized.
    Q_INVOKABLE void ensureInitialized();

    /// Apply mode, filters, initial folder, and initial filename in one scan.
    /// Falls back to the current path, home, or `/` when `directory` is empty
    /// or inaccessible, and clears `lastError` on successful fallback.
    void configure(const QString& mode, const QList<FileFilter>& filters, int activeFilterIndex,
                   const QString& directory, const QString& fileName);

    /// Navigate to `path`, resolving leading `~` and validating that the target
    /// is an existing readable directory. Returns false and sets `lastError` on failure.
    Q_INVOKABLE bool navigateTo(const QString& path);

    /// Validate `name` and create a new directory inside `currentPath`.
    /// Returns false and sets `lastError` on invalid names or filesystem failure.
    Q_INVOKABLE bool createFolder(const QString& name);

    /// Reload places, entries, breadcrumbs, and `fileExists`.
    Q_INVOKABLE void refresh();

    /// Resolve a save target inside `currentPath`, returning an empty string when
    /// `name` is empty, contains path separators, or refers to `.` or `..`.
    [[nodiscard]] Q_INVOKABLE QString resolveSavePath(const QString& name) const;

    /// Validate a single file or folder basename (no separators, NUL, or control chars).
    [[nodiscard]] static bool isValidEntryName(const QString& name, QString* error = nullptr);

    /// Format a byte count into a short human-readable label (e.g. `2.4 MB`).
    [[nodiscard]] static QString formatByteSize(qint64 bytes);

Q_SIGNALS:
    void modeChanged();
    void currentPathChanged();
    void placesChanged();
    void breadcrumbsChanged();
    void entriesChanged();
    void filtersChanged();
    void activeFilterIndexChanged();
    void fileNameChanged();
    void fileExistsChanged();
    void showHiddenChanged();
    void lastErrorChanged();

private:
    bool setLastErrorState(const QString& error);
    bool rebuildPlacesState();
    bool rebuildBreadcrumbsState();
    bool rebuildEntriesState();
    bool updateFileExistsState();
    bool resolveDirectory(const QString& path, QString* resolvedPath, QString* error) const;

    bool m_initialized = false;
    QString m_mode = QStringLiteral("open");
    QString m_currentPath;
    QVariantList m_places;
    QVariantList m_breadcrumbs;
    QVariantList m_entries;
    QList<FileFilter> m_filters;
    QVariantList m_filterList;
    int m_activeFilterIndex = 0;
    QString m_fileName;
    bool m_fileExists = false;
    bool m_showHidden = false;
    QString m_lastError;
};

} // namespace PhosphorShellFilePicker
