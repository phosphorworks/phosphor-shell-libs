// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceIconTheme/phosphorserviceicontheme_export.h>

#include <QImage>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSize>
#include <QString>

#include <memory>

namespace PhosphorServiceIconTheme {

/// XDG Icon Theme Specification 0.13 resolver.
/// https://specifications.freedesktop.org/icon-theme-spec/latest/
///
/// Singleton because the parsed theme index is expensive to build
/// (walking /usr/share/icons/* parses dozens of index.theme files)
/// and the same theme tree is reused across every tray item.
/// `iconForName()` returns the best-match QImage by walking the
/// active theme + inherited parents + Hicolor fallback, using the
/// spec's distance algorithm to pick a size when no exact match
/// exists.
class PHOSPHORSERVICEICONTHEME_EXPORT IconThemeResolver : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(IconThemeResolver)
    Q_PROPERTY(QString themeName READ themeName WRITE setThemeName NOTIFY themeChanged)
public:
    /// Process-wide singleton. Created lazily on first call.
    static IconThemeResolver* instance();

    /// Force a theme override. Empty string => fall back to detection
    /// via `QIcon::themeName()`, which the Qt platform plugin sources
    /// from the platform theme, GTK, or xsettings as available.
    void setThemeName(const QString& themeName);
    [[nodiscard]] QString themeName() const;

    /// Look up an icon by name. `extraThemeDir` is the SNI item's
    /// IconThemePath (if any); when set, it is probed as a flat
    /// directory containing raw `<name>.{png,svg,xpm}` files BEFORE
    /// the themed walk runs, matching the SNI convention that most
    /// apps dump custom icons straight into the override dir rather
    /// than a themed `NN/context` subtree. Unsafe paths (`..`, NUL,
    /// `\\`, `/../` patterns) are rejected at the boundary; safe
    /// paths must be absolute. `size` is the desired logical-pixel
    /// size; `scale` is the device pixel ratio (1 for traditional,
    /// 2 for HiDPI). Returns an empty QImage when no match exists,
    /// when `name` is empty, or when either `size` or `scale` is
    /// non-positive.
    [[nodiscard]] Q_INVOKABLE QImage iconForName(const QString& name, int size, int scale = 1,
                                                 const QString& extraThemeDir = {}) const;

    /// True when the icon that `iconForName()` gives for the same arguments
    /// leaves its text color to the desktop. The name is symbolic, or the SVG
    /// file has a `.ColorScheme-Text` style rule, as the small Breeze icons
    /// have. Other colors of such an icon are its own.
    [[nodiscard]] bool followsTextColor(const QString& name, int size, int scale = 1,
                                        const QString& extraThemeDir = {}) const;

    /// Bypass theme lookup and decode a raw IconPixmap byte stream
    /// straight off the wire (ARGB32 in network byte order). Picks
    /// the pixmap closest to `size` from the list and converts.
    [[nodiscard]] static QImage decodePixmaps(const QList<QPair<QSize, QByteArray>>& pixmaps, int size);

    /// True when all visible pixels of `image` have one neutral color, such
    /// as the white or the dark gray of a symbolic icon. A host can draw such
    /// an image as a mask in its own text color. An icon that has a color or
    /// more than one shade of gray is no mask.
    [[nodiscard]] static bool isMask(const QImage& image);

Q_SIGNALS:
    void themeChanged();

private:
    explicit IconThemeResolver(QObject* parent = nullptr);
    ~IconThemeResolver() override;

    class Private;
    std::unique_ptr<Private> d;
};

} // namespace PhosphorServiceIconTheme
