// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "ThemeIcon.h"
#include "XdgIconLookup.h"

#include <QCache>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImageReader>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QQmlEngine>
#include <QQmlImageProviderBase>
#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSGSimpleTextureNode>
#include <QSvgRenderer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtSvg/qtsvgglobal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace {

constexpr int kMaxPixelDim = 2048;
// Large enough to show each part of an icon.
constexpr int kSmallIconSize = 22;
constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024; // 16 MiB

// Watches application palette changes and per-window ThemeChange events to
// invalidate the XDG lookup cache and reload live ThemeIcon items.
class ThemeChangeWatcher final : public QObject
{
public:
    explicit ThemeChangeWatcher(QCoreApplication* app)
        : QObject(app)
        , m_app(app)
    {
        if (m_app) {
            m_app->installEventFilter(this);
        }
    }

    ~ThemeChangeWatcher() override
    {
        if (m_app) {
            m_app->removeEventFilter(this);
        }
        for (const WatchedWindow& entry : m_windows) {
            if (entry.window) {
                entry.window->removeEventFilter(this);
            }
        }
        m_windows.clear();
    }

    static ThemeChangeWatcher* existing() noexcept
    {
        return s_watcher.data();
    }

    static ThemeChangeWatcher* ensureInstalled()
    {
        QCoreApplication* app = QCoreApplication::instance();
        if (!app) {
            return nullptr;
        }
        if (!s_watcher) {
            s_watcher = new ThemeChangeWatcher(app);
        }
        return s_watcher.data();
    }

    void addIcon(ThemeIcon* icon)
    {
        if (std::find(m_icons.begin(), m_icons.end(), icon) == m_icons.end()) {
            m_icons.push_back(icon);
        }
    }

    void removeIcon(ThemeIcon* icon)
    {
        m_icons.erase(std::remove(m_icons.begin(), m_icons.end(), icon), m_icons.end());
    }

    void watchWindow(QQuickWindow* win)
    {
        if (!win) {
            return;
        }
        for (WatchedWindow& entry : m_windows) {
            if (entry.window == win) {
                ++entry.refCount;
                return;
            }
        }
        win->installEventFilter(this);
        QMetaObject::Connection conn = connect(win, &QObject::destroyed, this, [this, win]() {
            m_windows.erase(std::remove_if(m_windows.begin(), m_windows.end(),
                                           [win](const WatchedWindow& e) {
                                               return !e.window || e.window == win;
                                           }),
                            m_windows.end());
        });
        m_windows.push_back(WatchedWindow{QPointer<QQuickWindow>(win), 1, conn});
    }

    void unwatchWindow(QQuickWindow* win)
    {
        if (!win) {
            return;
        }
        for (auto it = m_windows.begin(); it != m_windows.end(); ++it) {
            if (it->window == win) {
                if (--it->refCount <= 0) {
                    win->removeEventFilter(this);
                    QObject::disconnect(it->destroyedConn);
                    m_windows.erase(it);
                }
                return;
            }
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        const QEvent::Type type = event->type();
        const bool isAppEvent =
            (watched == m_app.data()) && (type == QEvent::ApplicationPaletteChange || type == QEvent::ThemeChange);
        const bool isWindowThemeEvent = (watched != m_app.data()) && (type == QEvent::ThemeChange);

        if (isAppEvent || isWindowThemeEvent) {
            XdgIconLookup::instance().clearCache();
            std::vector<QPointer<ThemeIcon>> snapshot;
            snapshot.reserve(m_icons.size());
            for (ThemeIcon* icon : m_icons) {
                if (isAppEvent || icon->window() == watched) {
                    snapshot.emplace_back(icon);
                }
            }
            for (const QPointer<ThemeIcon>& icon : snapshot) {
                if (icon) {
                    icon->handleThemeChanged();
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    struct WatchedWindow
    {
        QPointer<QQuickWindow> window;
        int refCount = 0;
        QMetaObject::Connection destroyedConn;
    };

    inline static QPointer<ThemeChangeWatcher> s_watcher;
    QPointer<QCoreApplication> m_app;
    std::vector<ThemeIcon*> m_icons;
    std::vector<WatchedWindow> m_windows;
};

[[nodiscard]] bool isSourceEmpty(const QVariant& value)
{
    if (!value.isValid() || value.isNull()) {
        return true;
    }
    switch (value.typeId()) {
    case QMetaType::QString:
        return value.toString().isEmpty();
    case QMetaType::QUrl:
        return value.toUrl().isEmpty();
    case QMetaType::QIcon:
        return value.value<QIcon>().isNull();
    case QMetaType::QPixmap:
        return value.value<QPixmap>().isNull();
    case QMetaType::QImage:
        return value.value<QImage>().isNull();
    default:
        return value.toString().isEmpty();
    }
}

[[nodiscard]] bool variantsEqual(const QVariant& a, const QVariant& b)
{
    if (a.typeId() != b.typeId()) {
        return false;
    }
    if (!a.isValid()) {
        return true;
    }
    switch (a.typeId()) {
    case QMetaType::QString:
        return a.toString() == b.toString();
    case QMetaType::QUrl:
        return a.toUrl() == b.toUrl();
    case QMetaType::QIcon:
        return a.value<QIcon>().cacheKey() == b.value<QIcon>().cacheKey();
    case QMetaType::QPixmap:
        return a.value<QPixmap>().cacheKey() == b.value<QPixmap>().cacheKey();
    case QMetaType::QImage:
        return a.value<QImage>().cacheKey() == b.value<QImage>().cacheKey();
    default:
        return a == b;
    }
}

[[nodiscard]] QString qrcUrlToResourcePath(const QUrl& url)
{
    QString path = url.path();
    if (!path.startsWith(QLatin1Char('/'))) {
        path.prepend(QLatin1Char('/'));
    }
    return QLatin1Char(':') + path;
}

// The style rules for the text color of the desktop. A later rule wins, so each one counts.
[[nodiscard]] const QRegularExpression& schemeTextRule()
{
    static const QRegularExpression rule(
        QStringLiteral(R"((\.ColorScheme-Text\s*\{[^}]*?(?<![-\w])color\s*:\s*)[^;}]+)"));
    return rule;
}

[[nodiscard]] bool hasSchemeTextColor(const QByteArray& svg)
{
    return svg.contains("ColorScheme-Text") && QString::fromLatin1(svg).contains(schemeTextRule());
}

// Gives the text of the icon the color.
[[nodiscard]] QByteArray withSchemeTextColor(const QByteArray& svg, const QColor& color)
{
    // Latin-1 keeps each byte of the UTF-8 text.
    return QString::fromLatin1(svg)
        .replace(schemeTextRule(), QLatin1String("\\1") + color.name(QColor::HexRgb))
        .toLatin1();
}

// Puts each clip path that is not directly in <defs> into one, or gives the text back when it has none. Qt does not
// know <clipPath>, and draws the shapes in it as shapes of the picture. In <defs> it draws nothing. The large icons of
// Adwaita have clip paths of the size of the icon that are not in <defs>, so their ground was black. Qt does not cut a
// part of the picture along a clip path, also after this change. A compressed icon stays as it is.
[[nodiscard]] QByteArray withClipPathsInDefs(const QByteArray& svg)
{
    if (!svg.contains("clipPath")) {
        return svg;
    }
    // Latin-1 keeps each byte of the UTF-8 text, and each character is one place in the text. The reader does not know
    // the mark at the start of a UTF-8 file in this form.
    const QString text = QString::fromLatin1(svg.startsWith("\xEF\xBB\xBF") ? svg.sliced(3) : svg);
    QXmlStreamReader reader(text);
    // Qt draws an icon with a prefix that the file does not declare, so the reader must accept it too.
    reader.setNamespaceProcessing(false);
    const auto localName = [](QStringView name) {
        return name.sliced(name.lastIndexOf(u':') + 1);
    };
    QString result;
    qsizetype copied = 0;
    qsizetype last = 0;
    int clipDepth = 0; // The open clip paths, with the elements in them.
    std::vector<bool> openDefs; // For each open element around a clip path, if it is <defs>.
    bool isWrapped = false;
    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        const qsizetype end = reader.characterOffset();
        const QStringView qualified = reader.qualifiedName();
        const QStringView prefix = qualified.first(qualified.lastIndexOf(u':') + 1);
        if (token == QXmlStreamReader::StartElement) {
            const QStringView name = localName(qualified);
            // A picture beside the icon needs the path of the file.
            if (name == QLatin1String("image")
                && std::ranges::any_of(reader.attributes(), [&localName](const QXmlStreamAttribute& attribute) {
                       return localName(attribute.qualifiedName()) == QLatin1String("href")
                           && !attribute.value().startsWith(QLatin1String("data:"));
                   })) {
                return svg;
            }
            if (clipDepth > 0) {
                ++clipDepth;
            } else if (name == QLatin1String("clipPath")) {
                clipDepth = 1;
                isWrapped = openDefs.empty() || !openDefs.back();
                if (isWrapped) {
                    // The reader takes the "<" with the text before the tag.
                    const qsizetype start = last < text.size() && text.at(last) == u'<' ? last : last - 1;
                    // An entity can hide the place of the tag.
                    if (text.at(start) != u'<') {
                        return svg;
                    }
                    result += QStringView(text).sliced(copied, start - copied) + QLatin1String("<") + prefix
                        + QLatin1String("defs>");
                    copied = start;
                }
            } else {
                openDefs.push_back(name == QLatin1String("defs"));
            }
        } else if (token == QXmlStreamReader::EndElement) {
            if (clipDepth == 0) {
                openDefs.pop_back();
            } else if (--clipDepth == 0 && isWrapped) {
                result += QStringView(text).sliced(copied, end - copied) + QLatin1String("</") + prefix
                    + QLatin1String("defs>");
                copied = end;
            }
        }
        last = end;
    }
    if (reader.hasError() || copied == 0) {
        return svg;
    }
    return (result + QStringView(text).sliced(copied)).toLatin1();
}

// True if Qt draws the clip paths of this icon as shapes.
[[nodiscard]] bool drawsClipPaths(const QString& filePath)
{
    QFile file(filePath);
    if (!filePath.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive) || file.size() > kMaxFileBytes
        || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray svg = file.readAll();
    return withClipPathsInDefs(svg) != svg;
}

// `source` is the path of the file or its text. Only a path lets the icon use files beside it.
template<typename Source>
[[nodiscard]] QImage renderSvg(const Source& source, const QSize& pixelSize)
{
    QSvgRenderer renderer;
    renderer.setOptions(QtSvg::DisableAnimations);
    if (!renderer.load(source) || !renderer.isValid()) {
        return {};
    }
    QSize renderSize = pixelSize;
    const QSize defaultSize = renderer.defaultSize();
    if (defaultSize.isValid() && !defaultSize.isEmpty()) {
        renderSize = defaultSize.scaled(pixelSize, Qt::KeepAspectRatio);
        renderSize.setWidth(std::clamp(renderSize.width(), 1, kMaxPixelDim));
        renderSize.setHeight(std::clamp(renderSize.height(), 1, kMaxPixelDim));
    }
    QImage img(renderSize, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull()) {
        return {};
    }
    img.fill(Qt::transparent);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(0.0, 0.0, renderSize.width(), renderSize.height()));
    painter.end();
    return img;
}

constexpr int kColorTolerance = 24;
// A pixel with a lower alpha has no exact color.
constexpr int kMinAlpha = 64;

// The color of the picture, if all pixels that are not nearly transparent have about the same color.
[[nodiscard]] std::optional<QColor> oneColor(const QImage& image)
{
    const QImage pixels = image.convertToFormat(QImage::Format_ARGB32);
    std::array<int, 3> low{255, 255, 255};
    std::array<int, 3> high{0, 0, 0};
    bool any = false;
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            if (qAlpha(line[x]) < kMinAlpha) {
                continue;
            }
            any = true;
            const std::array<int, 3> channels{qRed(line[x]), qGreen(line[x]), qBlue(line[x])};
            for (std::size_t i = 0; i < channels.size(); ++i) {
                low[i] = std::min(low[i], channels[i]);
                high[i] = std::max(high[i], channels[i]);
                if (high[i] - low[i] > kColorTolerance) {
                    return std::nullopt;
                }
            }
        }
    }
    if (!any) {
        return std::nullopt;
    }
    return QColor((low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2);
}

// True if the color can be the text color of a desktop. The icon engine of KDE draws the text color of the
// palette, which can have a hue. Without it, the color of an icon theme is a gray.
[[nodiscard]] bool canBeTextColor(const QColor& color)
{
    const auto [low, high] = std::minmax({color.red(), color.green(), color.blue()});
    if (high - low <= kColorTolerance) {
        return true;
    }
    const QPalette palette = QGuiApplication::palette();
    return std::ranges::any_of(std::array{QPalette::WindowText, QPalette::Text, QPalette::HighlightedText},
                               [&](QPalette::ColorRole role) {
                                   const QColor text = palette.color(role);
                                   return std::abs(text.red() - color.red()) <= kColorTolerance
                                       && std::abs(text.green() - color.green()) <= kColorTolerance
                                       && std::abs(text.blue() - color.blue()) <= kColorTolerance;
                               });
}

// The text of an SVG file that uses the text color of the desktop, else empty. Many icons have the rule and
// do not use it, for example the large folder of Breeze. So this renders the icon with two colors.
[[nodiscard]] QByteArray schemeSvgOfFile(const QString& filePath)
{
    struct Entry
    {
        QDateTime modified;
        qint64 size = 0;
        QByteArray svg;
    };
    constexpr int kMaxEntries = 512;
    static QCache<QString, Entry> cache(kMaxEntries);

    if (!filePath.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
        return {};
    }
    const QFileInfo info(filePath);
    if (const Entry* known = cache.object(filePath);
        known && known->modified == info.lastModified() && known->size == info.size()) {
        return known->svg;
    }
    QFile file(filePath);
    if (info.size() > kMaxFileBytes || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QByteArray svg = file.readAll();
    const QSize size(kSmallIconSize, kSmallIconSize);
    if (!hasSchemeTextColor(svg)
        || renderSvg(withSchemeTextColor(svg, QColor(Qt::red)), size)
            == renderSvg(withSchemeTextColor(svg, QColor(Qt::blue)), size)) {
        svg.clear();
    }
    cache.insert(filePath, new Entry{info.lastModified(), info.size(), svg});
    return svg;
}

// Draws the SVG in a picture of this size. An engine fits the icon in the picture, or gives a picture that
// has the size of the fitted icon.
[[nodiscard]] QImage renderSvgIn(const QByteArray& svg, const QSize& size)
{
    QSvgRenderer renderer;
    renderer.setOptions(QtSvg::DisableAnimations);
    if (size.isEmpty() || !renderer.load(svg) || !renderer.isValid()) {
        return {};
    }
    QRectF target(QPointF(0.0, 0.0), size);
    const QSizeF own = renderer.defaultSize();
    if (!own.isEmpty()) {
        // An engine rounds one side of the fitted icon, so less than a pixel is no margin.
        const double fullHeight = size.width() * own.height() / own.width();
        const double fullWidth = size.height() * own.width() / own.height();
        if (std::abs(size.height() - fullHeight) >= 1.0 && std::abs(size.width() - fullWidth) >= 1.0) {
            const QSize whole = own.toSize().scaled(size, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
            target = QRectF(QPointF((size.width() - whole.width()) / 2, (size.height() - whole.height()) / 2), whole);
        }
    }
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        return {};
    }
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, target);
    painter.end();
    return image;
}

// Calls `visit(x, y)` for each pixel of the size.
template<typename Visit>
void forEachPixel(const QSize& size, Visit&& visit)
{
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            visit(x, y);
        }
    }
}

[[nodiscard]] QRgb pixelAt(const QImage& image, int x, int y)
{
    return reinterpret_cast<const QRgb*>(image.constScanLine(y))[x];
}

// How much of each pixel has the text color of the desktop, from 0 to 255. Null if no pixel has it. `render`
// draws an SVG in the same way as the picture that the share is for.
template<typename Render>
[[nodiscard]] QImage textShareOf(const QByteArray& svg, Render&& render)
{
    const QImage red = render(withSchemeTextColor(svg, QColor(Qt::red)));
    const QImage blue = render(withSchemeTextColor(svg, QColor(Qt::blue)));
    if (red.isNull() || blue.size() != red.size()) {
        return {};
    }
    const QSize size = red.size();
    QImage share(size, QImage::Format_Grayscale8);
    bool any = false;
    forEachPixel(size, [&](int x, int y) {
        const int value = std::max(0, qRed(pixelAt(red, x, y)) - qRed(pixelAt(blue, x, y)));
        share.scanLine(y)[x] = static_cast<uchar>(value);
        any = any || value > 0;
    });
    return any ? share : QImage();
}

// The one color of the pixels that the text color fills, if they have one color.
[[nodiscard]] std::optional<QColor> textColorIn(const QImage& picture, const QImage& share)
{
    constexpr int kMinTextShare = 230;
    QImage text = picture;
    int best = 0;
    QRgb bestPixel = 0;
    forEachPixel(picture.size(), [&](int x, int y) {
        const QRgb pixel = pixelAt(picture, x, y);
        // The shapes can differ by a pixel, so the pixel must be there in both.
        const int value = std::min<int>(share.constScanLine(y)[x], qAlpha(pixel));
        if (qAlpha(pixel) < kMinAlpha || value * 255 < kMinTextShare * qAlpha(pixel)) {
            reinterpret_cast<QRgb*>(text.scanLine(y))[x] = 0;
        } else if (value > best) {
            best = value;
            bestPixel = pixel;
        }
    });
    if (!oneColor(text)) {
        return std::nullopt;
    }
    return QColor(qUnpremultiply(bestPixel)).toRgb();
}

// True if the picture shows this SVG, with any text color. The shapes must be the same, and the parts that
// have the text color of the desktop must have one color that can be a text color. The other colors do not
// count, because the icon engine of KDE also changes the accent color.
[[nodiscard]] bool showsSchemeSvg(const QImage& picture, const QByteArray& svg, const QImage& share)
{
    constexpr double kMaxMeanAlphaDifference = 8.0;
    const QImage drawn = renderSvgIn(svg, picture.size());
    if (drawn.isNull() || share.isNull()) {
        return false;
    }
    qint64 sum = 0;
    forEachPixel(picture.size(), [&](int x, int y) {
        sum += std::abs(qAlpha(pixelAt(picture, x, y)) - qAlpha(pixelAt(drawn, x, y)));
    });
    if (static_cast<double>(sum) > kMaxMeanAlphaDifference * picture.width() * picture.height()) {
        return false;
    }
    const std::optional<QColor> color = textColorIn(picture, share);
    return color && canBeTextColor(*color);
}

// Adds the text color to each pixel in its share. A factor of -1 takes the color away.
[[nodiscard]] QImage addTextColor(QImage image, const QImage& share, const QColor& color, int factor = 1)
{
    forEachPixel(image.size(), [&](int x, int y) {
        const int value = share.constScanLine(y)[x] * factor;
        if (value == 0) {
            return;
        }
        QRgb& pixel = reinterpret_cast<QRgb*>(image.scanLine(y))[x];
        const int alpha = qAlpha(pixel);
        const auto channel = [&](int old, int text) {
            return std::clamp(old + qRound(value * text / 255.0), 0, alpha);
        };
        pixel = qRgba(channel(qRed(pixel), color.red()), channel(qGreen(pixel), color.green()),
                      channel(qBlue(pixel), color.blue()), alpha);
    });
    return image;
}

[[nodiscard]] QImage normalizeRasterImage(QImage img, const QSize& maxPixelSize)
{
    if (img.isNull()) {
        return {};
    }
    img.setDevicePixelRatio(1.0);
    if (maxPixelSize.isValid() && !maxPixelSize.isEmpty()
        && (img.width() > maxPixelSize.width() || img.height() > maxPixelSize.height())) {
        img = img.scaled(maxPixelSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img.format() != QImage::Format_ARGB32_Premultiplied) {
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    return img;
}

// The share of the text color in a picture of QIcon, or null if the picture has no such part. QIcon cannot
// give an icon the text color of our scheme and does not tell its file. The icon engine can take a file of
// another size than the lookup, so this compares the picture with the files of the usual sizes.
[[nodiscard]] QImage textShareOfPicture(const QString& name, const QImage& picture, int lookupSize, int lookupScale)
{
    constexpr std::array kSizes{16, 22, 24, 32, 48, 64};
    QStringList tried;
    const auto shareOf = [&](const QString& path) -> QImage {
        if (path.isEmpty() || tried.contains(path)) {
            return {};
        }
        tried.append(path);
        const QByteArray svg = schemeSvgOfFile(path);
        if (svg.isEmpty()) {
            return {};
        }
        const QImage share = textShareOf(svg, [&picture](const QByteArray& text) {
            return renderSvgIn(text, picture.size());
        });
        return showsSchemeSvg(picture, svg, share) ? share : QImage();
    };
    XdgIconLookup& lookup = XdgIconLookup::instance();
    QImage share = shareOf(lookup.resolveIconPath(name, lookupSize, lookupScale));
    for (const int size : kSizes) {
        if (!share.isNull()) {
            break;
        }
        share = shareOf(lookup.resolveIconPath(name, size, 1));
    }
    return share;
}

} // namespace

ThemeIcon::ThemeIcon(QQuickItem* parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setImplicitSize(32, 32);
    setSmooth(true);
    connect(this, &QQuickItem::smoothChanged, this, &QQuickItem::update);

    if (ThemeChangeWatcher* watcher = ThemeChangeWatcher::ensureInstalled()) {
        watcher->addIcon(this);
        if (QQuickWindow* win = window()) {
            watcher->watchWindow(win);
            m_watchedWindow = win;
        }
    }
}

ThemeIcon::~ThemeIcon()
{
    cancelAsyncResponse();
    if (ThemeChangeWatcher* watcher = ThemeChangeWatcher::existing()) {
        if (m_watchedWindow) {
            watcher->unwatchWindow(m_watchedWindow);
        }
        watcher->removeIcon(this);
    }
}

QVariant ThemeIcon::source() const
{
    return m_source;
}

void ThemeIcon::setSource(const QVariant& source)
{
    if (variantsEqual(m_source, source)) {
        return;
    }
    m_source = source;
    Q_EMIT sourceChanged();
    if (isComponentComplete()) {
        reloadIcon();
    }
}

QString ThemeIcon::fallback() const
{
    return m_fallback;
}

void ThemeIcon::setFallback(const QString& fallback)
{
    if (m_fallback == fallback) {
        return;
    }
    m_fallback = fallback;
    Q_EMIT fallbackChanged();
    if (isComponentComplete()) {
        reloadIcon();
    }
}

QColor ThemeIcon::color() const
{
    return m_color;
}

void ThemeIcon::setColor(const QColor& color)
{
    if (m_color == color) {
        return;
    }
    m_color = color;
    Q_EMIT colorChanged();
    if (isComponentComplete() && !m_baseImage.isNull()) {
        if (!m_schemeText.share.isNull()) {
            m_baseImage = m_schemeText.withColor(m_color);
            m_image = m_baseImage;
            m_textureDirty = true;
            update();
        }
        reapplyTint();
    }
}

bool ThemeIcon::isMask() const
{
    return m_isMask;
}

void ThemeIcon::setIsMask(bool isMask)
{
    if (m_isMask == isMask) {
        return;
    }
    m_isMask = isMask;
    Q_EMIT isMaskChanged();
    // The load of a masked icon does not look for the text color of the desktop.
    if (!m_isMask && isComponentComplete() && m_usedQIcon && m_schemeText.share.isNull()) {
        reloadIcon();
    } else if (isComponentComplete() && !m_baseImage.isNull()) {
        reapplyTint();
    }
}

bool ThemeIcon::isValid() const
{
    return m_status == Status::Ready;
}

ThemeIcon::Status ThemeIcon::status() const
{
    return m_status;
}

bool ThemeIcon::isActive() const
{
    return m_active;
}

void ThemeIcon::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    Q_EMIT activeChanged();
    if (isComponentComplete() && m_usedQIcon) {
        reloadIcon();
    }
}

bool ThemeIcon::isSelected() const
{
    return m_selected;
}

void ThemeIcon::setSelected(bool selected)
{
    if (m_selected == selected) {
        return;
    }
    m_selected = selected;
    Q_EMIT selectedChanged();
    if (isComponentComplete() && m_usedQIcon) {
        reloadIcon();
    }
}

QImage ThemeIcon::renderedImage() const
{
    return m_image;
}

void ThemeIcon::handleThemeChanged()
{
    if (isComponentComplete()) {
        reloadIcon();
    }
}

void ThemeIcon::componentComplete()
{
    QQuickItem::componentComplete();
    reloadIcon();
}

void ThemeIcon::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (!isComponentComplete()) {
        return;
    }
    if (newGeometry.size() == oldGeometry.size()) {
        return;
    }
    if (newGeometry.width() <= 0.0 || newGeometry.height() <= 0.0) {
        update();
        return;
    }
    const qreal dpr = effectiveDpr();
    const QSize nextPixelSize = targetPixelSize(targetLogicalSize(), dpr);
    if (nextPixelSize != m_renderedPixelSize) {
        reloadIcon();
    } else {
        update();
    }
}

void ThemeIcon::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        if (m_watchedWindow != value.window) {
            if (ThemeChangeWatcher* watcher = ThemeChangeWatcher::existing()) {
                if (m_watchedWindow) {
                    watcher->unwatchWindow(m_watchedWindow);
                }
                if (value.window) {
                    watcher->watchWindow(value.window);
                }
            }
            m_watchedWindow = value.window;
        }
        if (!isComponentComplete() || value.window == nullptr) {
            return;
        }
        const qreal dpr = effectiveDpr();
        if (!qFuzzyCompare(dpr, m_lastDpr)) {
            reloadIcon();
        }
        return;
    }
    if (change == ItemDevicePixelRatioHasChanged && isComponentComplete()) {
        const qreal dpr = effectiveDpr();
        if (!qFuzzyCompare(dpr, m_lastDpr)) {
            reloadIcon();
        }
    }
}

QSGNode* ThemeIcon::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    if (m_image.isNull() || width() <= 0.0 || height() <= 0.0 || !window()) {
        delete oldNode;
        return nullptr;
    }

    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(true);
        m_textureDirty = true;
    }

    if (m_textureDirty) {
        QSGTexture* texture = window()->createTextureFromImage(m_image, QQuickWindow::TextureHasAlphaChannel);
        if (!texture) {
            delete node;
            return nullptr;
        }
        node->setTexture(texture);
        m_textureDirty = false;
    }

    node->setFiltering(smooth() ? QSGTexture::Linear : QSGTexture::Nearest);

    const QSizeF imgSize(m_image.size());
    const QSizeF fitted = imgSize.scaled(width(), height(), Qt::KeepAspectRatio);
    const qreal x = (width() - fitted.width()) * 0.5;
    const qreal y = (height() - fitted.height()) * 0.5;
    node->setRect(QRectF(x, y, fitted.width(), fitted.height()));

    return node;
}

void ThemeIcon::setStatus(Status status)
{
    if (m_status == status) {
        return;
    }
    const bool wasValid = isValid();
    m_status = status;
    Q_EMIT statusChanged();
    if (wasValid != isValid()) {
        Q_EMIT validChanged();
    }
}

QIcon::Mode ThemeIcon::iconMode() const noexcept
{
    if (m_selected) {
        return QIcon::Selected;
    }
    if (m_active) {
        return QIcon::Active;
    }
    return QIcon::Normal;
}

qreal ThemeIcon::effectiveDpr() const
{
    if (const QQuickWindow* win = window()) {
        const qreal dpr = win->effectiveDevicePixelRatio();
        if (std::isfinite(dpr) && dpr > 0.0) {
            return dpr;
        }
    }
    if (const auto* app = qobject_cast<const QGuiApplication*>(QCoreApplication::instance())) {
        const qreal dpr = app->devicePixelRatio();
        if (std::isfinite(dpr) && dpr > 0.0) {
            return dpr;
        }
    }
    return 1.0;
}

QSize ThemeIcon::targetLogicalSize() const
{
    auto sanitizeDim = [](qreal primary, qreal fallback) -> int {
        const qreal chosen = (std::isfinite(primary) && primary > 0.0)
            ? primary
            : ((std::isfinite(fallback) && fallback > 0.0) ? fallback : 32.0);
        const double clamped =
            std::clamp(std::ceil(static_cast<double>(chosen)), 1.0, static_cast<double>(kMaxPixelDim));
        return static_cast<int>(clamped);
    };
    return QSize(sanitizeDim(width(), implicitWidth()), sanitizeDim(height(), implicitHeight()));
}

QSize ThemeIcon::targetPixelSize(const QSize& logicalSize, qreal dpr) const
{
    const double safeDpr = (std::isfinite(dpr) && dpr > 0.0) ? static_cast<double>(dpr) : 1.0;
    const double w = std::clamp(std::ceil(static_cast<double>(logicalSize.width()) * safeDpr), 1.0,
                                static_cast<double>(kMaxPixelDim));
    const double h = std::clamp(std::ceil(static_cast<double>(logicalSize.height()) * safeDpr), 1.0,
                                static_cast<double>(kMaxPixelDim));
    return QSize(static_cast<int>(w), static_cast<int>(h));
}

QImage ThemeIcon::SchemeText::withColor(const QColor& color) const
{
    // The alpha of the color has no effect, as in KDE: a part of an icon has its own.
    return color.isValid() && color.alpha() > 0 ? addTextColor(rest, share, color) : picture;
}

QImage ThemeIcon::loadFromFilePath(const QString& filePath, const QSize& pixelSize, SchemeText& schemeText) const
{
    schemeText = {};
    if (filePath.isEmpty()) {
        return {};
    }

    if (!filePath.startsWith(QLatin1String(":/"))) {
        const QFileInfo info(filePath);
        if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > kMaxFileBytes) {
            return {};
        }
    }

    if (filePath.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)
        || filePath.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive)) {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        const QByteArray original = file.readAll();
        const QByteArray svg = withClipPathsInDefs(original);
        if (!hasSchemeTextColor(svg)) {
            return svg == original ? renderSvg(filePath, pixelSize) : renderSvg(svg, pixelSize);
        }
        const auto render = [&pixelSize](const QByteArray& text) {
            return renderSvg(text, pixelSize);
        };
        const QImage picture = render(svg);
        if (const QImage share = textShareOf(svg, render); !share.isNull()) {
            schemeText = {picture, render(withSchemeTextColor(svg, QColor(Qt::black))), share};
            return schemeText.withColor(m_color);
        }
        return picture;
    }

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QSize srcSize = reader.size();
    if (srcSize.isValid() && !srcSize.isEmpty()
        && (srcSize.width() > pixelSize.width() || srcSize.height() > pixelSize.height())) {
        QSize scaled = srcSize.scaled(pixelSize, Qt::KeepAspectRatio);
        scaled.setWidth(std::clamp(scaled.width(), 1, kMaxPixelDim));
        scaled.setHeight(std::clamp(scaled.height(), 1, kMaxPixelDim));
        reader.setScaledSize(scaled);
    }
    QImage img = reader.read();
    return normalizeRasterImage(std::move(img), pixelSize);
}

ThemeIcon::ResolveOutcome ThemeIcon::loadFromImageProvider(const QUrl& url, const QSize& pixelSize, bool symbolic,
                                                           bool allowAsync)
{
    ResolveOutcome out;
    out.isSymbolic = symbolic;

    QQmlEngine* engine = qmlEngine(this);
    if (!engine) {
        return out;
    }
    const QString providerId = url.host();
    if (providerId.isEmpty()) {
        return out;
    }
    QQmlImageProviderBase* base = engine->imageProvider(providerId);
    if (!base) {
        return out;
    }

    QString imageId = url.toString(QUrl::RemoveScheme | QUrl::RemoveAuthority);
    if (imageId.startsWith(QLatin1Char('/'))) {
        imageId.remove(0, 1);
    }
    if (imageId.isEmpty()) {
        return out;
    }

    if (base->imageType() == QQmlImageProviderBase::ImageResponse) {
        if (!allowAsync) {
            return out;
        }
        auto* asyncProvider = dynamic_cast<QQuickAsyncImageProvider*>(base);
        if (!asyncProvider) {
            return out;
        }
        QQuickImageResponse* response = asyncProvider->requestImageResponse(imageId, pixelSize);
        if (!response) {
            return out;
        }
        m_asyncResponse = response;
        const uint64_t generation = m_asyncGeneration;
        const QPointer<ThemeIcon> self(this);
        connect(response, &QQuickImageResponse::finished, this, [self, response, generation, symbolic]() {
            if (!self || self->m_asyncGeneration != generation || self->m_asyncResponse != response) {
                return;
            }
            self->m_asyncResponse = nullptr;
            std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
            QImage img = factory ? normalizeRasterImage(factory->image(), self->m_renderedPixelSize) : QImage();
            if (!img.isNull()) {
                self->finishResolvedImage(std::move(img), symbolic, false, {});
                return;
            }
            if (!self->m_fallback.isEmpty()) {
                const QSize logicalSize = self->targetLogicalSize();
                const qreal dpr = self->effectiveDpr();
                ResolveOutcome fb = self->resolveStringOrUrl(self->m_fallback, logicalSize, dpr, false);
                if (!fb.image.isNull()) {
                    self->finishResolvedImage(std::move(fb.image), fb.isSymbolic, fb.usedQIcon,
                                              std::move(fb.schemeText));
                    return;
                }
            }
            self->m_baseImage = QImage();
            self->m_image = QImage();
            self->m_sourceIsSymbolic = false;
            self->m_usedQIcon = false;
            self->m_schemeText = {};
            self->m_tinted = false;
            self->m_textureDirty = true;
            self->setStatus(Status::Error);
            self->update();
        });
        connect(response, &QQuickImageResponse::finished, response, &QObject::deleteLater);
        out.pendingAsync = true;
        return out;
    }

    auto* provider = dynamic_cast<QQuickImageProvider*>(base);
    if (!provider) {
        return out;
    }

    QSize actualSize;
    if (base->imageType() == QQmlImageProviderBase::Image) {
        out.image = normalizeRasterImage(provider->requestImage(imageId, &actualSize, pixelSize), pixelSize);
        return out;
    }
    if (base->imageType() == QQmlImageProviderBase::Pixmap) {
        const QPixmap pm = provider->requestPixmap(imageId, &actualSize, pixelSize);
        out.image = normalizeRasterImage(pm.toImage(), pixelSize);
        return out;
    }
    if (base->imageType() == QQmlImageProviderBase::Texture) {
        std::unique_ptr<QQuickTextureFactory> factory(provider->requestTexture(imageId, &actualSize, pixelSize));
        if (factory) {
            out.image = normalizeRasterImage(factory->image(), pixelSize);
        }
        return out;
    }
    return out;
}

QImage ThemeIcon::loadFromThemeName(const QString& name, const QSize& logicalSize, qreal dpr, bool& usedQIconOut,
                                    SchemeText& schemeText) const
{
    usedQIconOut = false;
    schemeText = {};
    if (!XdgIconLookup::isSafeIconName(name)) {
        return {};
    }

    const QSize pixelSize = targetPixelSize(logicalSize, dpr);
    const int lookupSize = std::min(logicalSize.width(), logicalSize.height());
    const int lookupScale = std::max(1, static_cast<int>(std::ceil(dpr)));

    const QString filePath = XdgIconLookup::instance().resolveIconPath(name, lookupSize, lookupScale);

    // The icon engine of Qt draws clip paths as shapes too.
    if (drawsClipPaths(filePath)) {
        if (QImage picture = loadFromFilePath(filePath, pixelSize, schemeText); !picture.isNull()) {
            return picture;
        }
    }

    // Prefer Qt's active platform theme when configured and the icon resolves.
    if (!QIcon::themeName().isEmpty() && QIcon::hasThemeIcon(name)) {
        const QIcon icon = QIcon::fromTheme(name);
        const auto pictureOf = [&](QIcon::Mode mode) {
            return normalizeRasterImage(icon.pixmap(logicalSize, dpr, mode).toImage(), pixelSize);
        };
        const QImage picture = pictureOf(iconMode());
        if (!picture.isNull()) {
            usedQIconOut = true;
            // The item tints the full picture of a mask.
            if (m_isMask || XdgIconLookup::isSymbolicIconName(name)) {
                return picture;
            }
            const QImage share = textShareOfPicture(
                name, iconMode() == QIcon::Normal ? picture : pictureOf(QIcon::Normal), lookupSize, lookupScale);
            if (const std::optional<QColor> text =
                    share.size() == picture.size() ? textColorIn(picture, share) : std::nullopt) {
                schemeText = {picture, addTextColor(picture, share, *text, -1), share};
                return schemeText.withColor(m_color);
            }
            return picture;
        }
    }

    return loadFromFilePath(filePath, pixelSize, schemeText);
}

ThemeIcon::ResolveOutcome ThemeIcon::resolveStringOrUrl(const QString& raw, const QSize& logicalSize, qreal dpr,
                                                        bool allowAsync)
{
    ResolveOutcome out;
    if (raw.isEmpty()) {
        return out;
    }

    const QSize pixelSize = targetPixelSize(logicalSize, dpr);
    out.isSymbolic = XdgIconLookup::isSymbolicIconName(raw);

    if (raw.startsWith(QLatin1String("image://"), Qt::CaseInsensitive)) {
        return loadFromImageProvider(QUrl(raw), pixelSize, out.isSymbolic, allowAsync);
    }
    if (raw.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) {
        out.image = loadFromFilePath(QUrl(raw).toLocalFile(), pixelSize, out.schemeText);
        return out;
    }
    if (raw.startsWith(QLatin1String("qrc:/"), Qt::CaseInsensitive)
        || raw.startsWith(QLatin1String("qrc:"), Qt::CaseInsensitive)) {
        out.image = loadFromFilePath(qrcUrlToResourcePath(QUrl(raw)), pixelSize, out.schemeText);
        return out;
    }
    if (raw.startsWith(QLatin1String(":/")) || QDir::isAbsolutePath(raw)) {
        out.image = loadFromFilePath(raw, pixelSize, out.schemeText);
        return out;
    }

    out.image = loadFromThemeName(raw, logicalSize, dpr, out.usedQIcon, out.schemeText);
    return out;
}

ThemeIcon::ResolveOutcome ThemeIcon::resolveVariant(const QVariant& value, const QSize& logicalSize, qreal dpr,
                                                    bool allowAsync)
{
    ResolveOutcome out;
    if (isSourceEmpty(value)) {
        return out;
    }

    const QSize pixelSize = targetPixelSize(logicalSize, dpr);

    switch (value.typeId()) {
    case QMetaType::QIcon: {
        const QIcon icon = value.value<QIcon>();
        if (icon.isNull()) {
            return out;
        }
        out.isSymbolic = XdgIconLookup::isSymbolicIconName(icon.name());
        out.usedQIcon = true;
        out.image = normalizeRasterImage(icon.pixmap(logicalSize, dpr, iconMode()).toImage(), pixelSize);
        return out;
    }
    case QMetaType::QPixmap: {
        const QPixmap pm = value.value<QPixmap>();
        out.image = normalizeRasterImage(pm.toImage(), pixelSize);
        return out;
    }
    case QMetaType::QImage: {
        const QImage img = value.value<QImage>();
        out.image = normalizeRasterImage(img, pixelSize);
        return out;
    }
    case QMetaType::QUrl: {
        const QUrl url = value.toUrl();
        if (url.isEmpty()) {
            return out;
        }
        if (url.scheme().compare(QLatin1String("qrc"), Qt::CaseInsensitive) == 0) {
            const QString resPath = qrcUrlToResourcePath(url);
            out.isSymbolic = XdgIconLookup::isSymbolicIconName(resPath);
            out.image = loadFromFilePath(resPath, pixelSize, out.schemeText);
            return out;
        }
        if (url.isLocalFile()) {
            const QString localPath = url.toLocalFile();
            out.isSymbolic = XdgIconLookup::isSymbolicIconName(localPath);
            out.image = loadFromFilePath(localPath, pixelSize, out.schemeText);
            return out;
        }
        if (url.scheme().compare(QLatin1String("image"), Qt::CaseInsensitive) == 0) {
            const bool symbolic = XdgIconLookup::isSymbolicIconName(url.path());
            return loadFromImageProvider(url, pixelSize, symbolic, allowAsync);
        }
        return resolveStringOrUrl(url.toString(), logicalSize, dpr, allowAsync);
    }
    case QMetaType::QString:
        return resolveStringOrUrl(value.toString(), logicalSize, dpr, allowAsync);
    default:
        return resolveStringOrUrl(value.toString(), logicalSize, dpr, allowAsync);
    }
}

QImage ThemeIcon::applyTintIfNeeded(QImage image, bool sourceIsSymbolic) const
{
    if (image.isNull()) {
        return image;
    }
    if (!m_color.isValid() || m_color.alpha() <= 0) {
        return image;
    }
    if (!m_isMask && !sourceIsSymbolic) {
        return image;
    }
    if (image.format() != QImage::Format_ARGB32_Premultiplied) {
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    image.setDevicePixelRatio(1.0);
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(image.rect(), m_color);
    painter.end();
    return image;
}

void ThemeIcon::cancelAsyncResponse()
{
    ++m_asyncGeneration;
    if (m_asyncResponse) {
        QQuickImageResponse* old = m_asyncResponse;
        m_asyncResponse = nullptr;
        old->disconnect(this);
        old->cancel();
    }
}

void ThemeIcon::reapplyTint()
{
    const bool wantTint = m_color.isValid() && m_color.alpha() > 0 && (m_isMask || m_sourceIsSymbolic);
    if (!wantTint && !m_tinted) {
        return;
    }
    m_image = wantTint ? applyTintIfNeeded(m_baseImage, m_sourceIsSymbolic) : m_baseImage;
    m_tinted = wantTint;
    m_textureDirty = true;
    update();
}

void ThemeIcon::finishResolvedImage(QImage baseImage, bool sourceIsSymbolic, bool usedQIcon, SchemeText schemeText)
{
    m_baseImage = std::move(baseImage);
    m_sourceIsSymbolic = sourceIsSymbolic;
    m_usedQIcon = usedQIcon;
    m_schemeText = std::move(schemeText);
    const bool wantTint = m_color.isValid() && m_color.alpha() > 0 && (m_isMask || m_sourceIsSymbolic);
    m_image = wantTint ? applyTintIfNeeded(m_baseImage, m_sourceIsSymbolic) : m_baseImage;
    m_tinted = wantTint;
    m_textureDirty = true;
    setStatus(Status::Ready);
    update();
}

void ThemeIcon::reloadIcon()
{
    cancelAsyncResponse();

    const qreal dpr = effectiveDpr();
    const QSize logicalSize = targetLogicalSize();
    const QSize pixelSize = targetPixelSize(logicalSize, dpr);
    m_lastDpr = dpr;
    m_renderedPixelSize = pixelSize;

    if (isSourceEmpty(m_source)) {
        m_baseImage = QImage();
        m_image = QImage();
        m_sourceIsSymbolic = false;
        m_usedQIcon = false;
        m_schemeText = {};
        m_tinted = false;
        m_textureDirty = true;
        setStatus(Status::Null);
        update();
        return;
    }

    ResolveOutcome outcome = resolveVariant(m_source, logicalSize, dpr, true);
    if (outcome.pendingAsync) {
        m_baseImage = QImage();
        m_image = QImage();
        m_sourceIsSymbolic = outcome.isSymbolic;
        m_usedQIcon = false;
        m_schemeText = {};
        m_tinted = false;
        m_textureDirty = true;
        setStatus(Status::Loading);
        update();
        return;
    }

    if (outcome.image.isNull() && !m_fallback.isEmpty()) {
        outcome = resolveStringOrUrl(m_fallback, logicalSize, dpr, true);
        if (outcome.pendingAsync) {
            m_baseImage = QImage();
            m_image = QImage();
            m_sourceIsSymbolic = outcome.isSymbolic;
            m_usedQIcon = false;
            m_schemeText = {};
            m_tinted = false;
            m_textureDirty = true;
            setStatus(Status::Loading);
            update();
            return;
        }
    }

    if (outcome.image.isNull()) {
        m_baseImage = QImage();
        m_image = QImage();
        m_sourceIsSymbolic = false;
        m_usedQIcon = false;
        m_schemeText = {};
        m_tinted = false;
        m_textureDirty = true;
        setStatus(Status::Error);
        update();
        return;
    }

    finishResolvedImage(std::move(outcome.image), outcome.isSymbolic, outcome.usedQIcon, std::move(outcome.schemeText));
}
