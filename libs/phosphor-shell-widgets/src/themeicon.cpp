// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "ThemeIcon.h"
#include "XdgIconLookup.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImageReader>
#include <QPainter>
#include <QPixmap>
#include <QQmlEngine>
#include <QQmlImageProviderBase>
#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSvgRenderer>
#include <QUrl>
#include <QtSvg/qtsvgglobal.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {

constexpr int kMaxPixelDim = 2048;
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
    if (isComponentComplete() && !m_baseImage.isNull()) {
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

QImage ThemeIcon::loadFromFilePath(const QString& filePath, const QSize& pixelSize) const
{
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
        QSvgRenderer renderer;
        renderer.setOptions(QtSvg::DisableAnimations);
        if (!renderer.load(filePath) || !renderer.isValid()) {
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
                self->finishResolvedImage(std::move(img), symbolic, false);
                return;
            }
            if (!self->m_fallback.isEmpty()) {
                const QSize logicalSize = self->targetLogicalSize();
                const qreal dpr = self->effectiveDpr();
                ResolveOutcome fb = self->resolveStringOrUrl(self->m_fallback, logicalSize, dpr, false);
                if (!fb.image.isNull()) {
                    self->finishResolvedImage(std::move(fb.image), fb.isSymbolic, fb.usedQIcon);
                    return;
                }
            }
            self->m_baseImage = QImage();
            self->m_image = QImage();
            self->m_sourceIsSymbolic = false;
            self->m_usedQIcon = false;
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

QImage ThemeIcon::loadFromThemeName(const QString& name, const QSize& logicalSize, qreal dpr, bool& usedQIconOut) const
{
    usedQIconOut = false;
    if (!XdgIconLookup::isSafeIconName(name)) {
        return {};
    }

    const QSize pixelSize = targetPixelSize(logicalSize, dpr);

    // Prefer Qt's active platform theme when configured and the icon resolves.
    if (!QIcon::themeName().isEmpty() && QIcon::hasThemeIcon(name)) {
        const QIcon icon = QIcon::fromTheme(name);
        if (!icon.isNull()) {
            const QPixmap pm = icon.pixmap(logicalSize, dpr, iconMode());
            if (!pm.isNull()) {
                usedQIconOut = true;
                return normalizeRasterImage(pm.toImage(), pixelSize);
            }
        }
    }

    const int lookupSize = std::max(logicalSize.width(), logicalSize.height());
    const int lookupScale = std::max(1, static_cast<int>(std::lround(dpr)));
    const QString resolvedPath = XdgIconLookup::instance().resolveIconPath(name, lookupSize, lookupScale);
    if (resolvedPath.isEmpty()) {
        return {};
    }
    return loadFromFilePath(resolvedPath, pixelSize);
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
        out.image = loadFromFilePath(QUrl(raw).toLocalFile(), pixelSize);
        return out;
    }
    if (raw.startsWith(QLatin1String("qrc:/"), Qt::CaseInsensitive)
        || raw.startsWith(QLatin1String("qrc:"), Qt::CaseInsensitive)) {
        out.image = loadFromFilePath(qrcUrlToResourcePath(QUrl(raw)), pixelSize);
        return out;
    }
    if (raw.startsWith(QLatin1String(":/")) || QDir::isAbsolutePath(raw)) {
        out.image = loadFromFilePath(raw, pixelSize);
        return out;
    }

    out.image = loadFromThemeName(raw, logicalSize, dpr, out.usedQIcon);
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
            out.image = loadFromFilePath(resPath, pixelSize);
            return out;
        }
        if (url.isLocalFile()) {
            const QString localPath = url.toLocalFile();
            out.isSymbolic = XdgIconLookup::isSymbolicIconName(localPath);
            out.image = loadFromFilePath(localPath, pixelSize);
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

void ThemeIcon::finishResolvedImage(QImage baseImage, bool sourceIsSymbolic, bool usedQIcon)
{
    m_baseImage = std::move(baseImage);
    m_sourceIsSymbolic = sourceIsSymbolic;
    m_usedQIcon = usedQIcon;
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
        m_tinted = false;
        m_textureDirty = true;
        setStatus(Status::Error);
        update();
        return;
    }

    finishResolvedImage(std::move(outcome.image), outcome.isSymbolic, outcome.usedQIcon);
}
