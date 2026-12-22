// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../src/ThemeIcon.h"
#include "../src/XdgIconLookup.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QMetaObject>
#include <QPixmap>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <memory>

namespace {

bool writeTextFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(bytes) == bytes.size();
}

bool writeSolidPng(const QString& path, const QSize& size, const QColor& color)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QImage img(size, QImage::Format_ARGB32);
    img.fill(color);
    return img.save(path, "PNG");
}

QByteArray solidRectSvg(const char* fillHex)
{
    return QByteArrayLiteral(
               "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
               "<rect x=\"2\" y=\"2\" width=\"20\" height=\"20\" fill=\"")
        + fillHex + QByteArrayLiteral("\"/></svg>");
}

class FakeImageProvider final : public QQuickImageProvider
{
public:
    FakeImageProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override
    {
        if (id.startsWith(QLatin1String("tray-dot"))) {
            QImage img(requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(24, 24),
                       QImage::Format_ARGB32_Premultiplied);
            img.fill(QColor(0x10, 0x80, 0xE0, 0xFF));
            if (size) {
                *size = img.size();
            }
            return img;
        }
        return {};
    }
};

class FakeTextureProvider final : public QQuickImageProvider
{
public:
    FakeTextureProvider()
        : QQuickImageProvider(QQuickImageProvider::Texture)
    {
    }

    QQuickTextureFactory* requestTexture(const QString& id, QSize* size, const QSize& requestedSize) override
    {
        if (id.startsWith(QLatin1String("tex-icon"))) {
            QImage img(requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(24, 24),
                       QImage::Format_ARGB32_Premultiplied);
            img.fill(QColor(0x33, 0xCC, 0x77, 0xFF));
            if (size) {
                *size = img.size();
            }
            return QQuickTextureFactory::textureFactoryForImage(img);
        }
        return nullptr;
    }
};

class FakeAsyncResponse final : public QQuickImageResponse
{
public:
    explicit FakeAsyncResponse(const QColor& color, const QSize& requestedSize)
    {
        QImage img(requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(24, 24),
                   QImage::Format_ARGB32_Premultiplied);
        img.fill(color);
        m_image = img;
        QMetaObject::invokeMethod(
            this,
            [this]() {
                if (!m_cancelled) {
                    Q_EMIT finished();
                }
            },
            Qt::QueuedConnection);
    }

    QQuickTextureFactory* textureFactory() const override
    {
        if (m_cancelled || m_image.isNull()) {
            return nullptr;
        }
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    void cancel() override
    {
        m_cancelled = true;
        Q_EMIT finished();
    }

private:
    QImage m_image;
    bool m_cancelled = false;
};

class FakeAsyncImageProvider final : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override
    {
        if (id.startsWith(QLatin1String("async-dot"))) {
            return new FakeAsyncResponse(QColor(0xDD, 0x44, 0xAA, 0xFF), requestedSize);
        }
        return new FakeAsyncResponse(QColor(), requestedSize);
    }
};

} // namespace

struct SavedEnvVar
{
    QByteArray name;
    bool wasSet = false;
    QByteArray value;

    static SavedEnvVar capture(const char* varName)
    {
        SavedEnvVar saved;
        saved.name = QByteArray(varName);
        saved.wasSet = qEnvironmentVariableIsSet(varName);
        if (saved.wasSet) {
            saved.value = qgetenv(varName);
        }
        return saved;
    }

    void restore() const
    {
        if (wasSet) {
            qputenv(name.constData(), value);
        } else {
            qunsetenv(name.constData());
        }
    }
};

class TestThemeIcon : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_tempDir.isValid());

        const QString root = m_tempDir.path();
        const QString hicolor = root + QStringLiteral("/icons/hicolor");

        const QByteArray hicolorIndex = QByteArrayLiteral(
            "[Icon Theme]\n"
            "Name=Hicolor\n"
            "Directories=16x16/apps,48x48/apps,48x48@2/apps,scalable/apps,symbolic/status\n"
            "\n"
            "[16x16/apps]\n"
            "Size=16\n"
            "Type=Fixed\n"
            "\n"
            "[48x48/apps]\n"
            "Size=48\n"
            "Type=Fixed\n"
            "\n"
            "[48x48@2/apps]\n"
            "Size=48\n"
            "Scale=2\n"
            "Type=Fixed\n"
            "\n"
            "[scalable/apps]\n"
            "Size=48\n"
            "MinSize=8\n"
            "MaxSize=512\n"
            "Type=Scalable\n"
            "\n"
            "[symbolic/status]\n"
            "Size=16\n"
            "MinSize=8\n"
            "MaxSize=512\n"
            "Type=Scalable\n");
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/index.theme"), hicolorIndex));

        // Full-color raster icons at 1x and 2x scale.
        QVERIFY(writeSolidPng(hicolor + QStringLiteral("/48x48/apps/test-fullcolor.png"), QSize(48, 48),
                              QColor(0xE0, 0x30, 0x20, 0xFF)));
        QVERIFY(writeSolidPng(hicolor + QStringLiteral("/48x48@2/apps/test-fullcolor.png"), QSize(96, 96),
                              QColor(0x20, 0x60, 0xF0, 0xFF)));
        QVERIFY(writeSolidPng(hicolor + QStringLiteral("/16x16/apps/test-small.png"), QSize(16, 16),
                              QColor(0x30, 0xA0, 0x40, 0xFF)));

        // Full-color scalable SVG icon.
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/scalable/apps/test-vector.svg"), solidRectSvg("#22aa44")));

        // Symbolic SVG icon (must tint to color even when isMask is false).
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/symbolic/status/test-signal-symbolic.svg"),
                              solidRectSvg("#000000")));

        // Pixmaps fallback icon.
        QVERIFY(writeSolidPng(root + QStringLiteral("/pixmaps/test-pixmap-only.png"), QSize(32, 32),
                              QColor(0xD0, 0x90, 0x10, 0xFF)));

        // Standalone files for absolute path and file:// URL tests.
        m_absPngPath = root + QStringLiteral("/direct/direct-app.png");
        m_absSvgPath = root + QStringLiteral("/direct/direct-vector.svg");
        QVERIFY(writeSolidPng(m_absPngPath, QSize(32, 32), QColor(0x90, 0x20, 0xB0, 0xFF)));
        QVERIFY(writeTextFile(m_absSvgPath, solidRectSvg("#1188cc")));

        m_origHome = SavedEnvVar::capture("HOME");
        m_origDataDirs = SavedEnvVar::capture("XDG_DATA_DIRS");
        m_origDataHome = SavedEnvVar::capture("XDG_DATA_HOME");
        m_origThemeName = QIcon::themeName();
        m_origFallbackThemeName = QIcon::fallbackThemeName();

        // Simulate an isolated environment with no platform icon theme active.
        QIcon::setThemeName(QString());
        QIcon::setFallbackThemeName(QString());
        const QByteArray emptyHome = (root + QStringLiteral("/empty-home")).toUtf8();
        qputenv("HOME", emptyHome);
        qputenv("XDG_DATA_DIRS", root.toUtf8());
        qputenv("XDG_DATA_HOME", emptyHome);
        XdgIconLookup::instance().clearCache();
    }

    void cleanupTestCase()
    {
        m_origHome.restore();
        m_origDataDirs.restore();
        m_origDataHome.restore();
        QIcon::setThemeName(m_origThemeName);
        QIcon::setFallbackThemeName(m_origFallbackThemeName);
        XdgIconLookup::instance().clearCache();
    }

    void testEmptyAndUnresolvedStatus()
    {
        ThemeIcon icon;
        QSignalSpy statusSpy(&icon, &ThemeIcon::statusChanged);
        QSignalSpy validSpy(&icon, &ThemeIcon::validChanged);
        QSignalSpy sourceSpy(&icon, &ThemeIcon::sourceChanged);

        QCOMPARE(icon.status(), ThemeIcon::Null);
        QCOMPARE(icon.isValid(), false);
        QVERIFY(icon.renderedImage().isNull());

        // Empty source must stay Null even with a valid fallback configured.
        icon.setFallback(QStringLiteral("test-fullcolor"));
        icon.setSource(QString());
        QCOMPARE(icon.status(), ThemeIcon::Null);
        QCOMPARE(icon.isValid(), false);
        QCOMPARE(statusSpy.count(), 0);
        QCOMPARE(validSpy.count(), 0);

        // Non-empty unknown source with no fallback enters Error.
        icon.setFallback(QString());
        icon.setSource(QStringLiteral("org.example.nonexistent-app"));
        QCOMPARE(icon.status(), ThemeIcon::Error);
        QCOMPARE(icon.isValid(), false);
        QCOMPARE(statusSpy.count(), 1);
        QCOMPARE(validSpy.count(), 0);
        QCOMPARE(sourceSpy.count(), 2);
        QVERIFY(icon.renderedImage().isNull());

        // Unsafe path traversal names (including ".") are rejected.
        QCOMPARE(XdgIconLookup::isSafeIconName(u"."), false);
        QCOMPARE(XdgIconLookup::isSafeIconName(u".."), false);
        QCOMPARE(XdgIconLookup::isSafeIconName(u"a/b"), false);

        icon.setSource(QStringLiteral("."));
        QCOMPARE(icon.status(), ThemeIcon::Error);
        QCOMPARE(icon.isValid(), false);

        icon.setSource(QStringLiteral("../icons/hicolor/48x48/apps/test-fullcolor"));
        QCOMPARE(icon.status(), ThemeIcon::Error);
        QCOMPARE(icon.isValid(), false);
    }

    void testXdgThemeResolutionWithoutPlatformTheme()
    {
        QVERIFY(QIcon::themeName().isEmpty());

        // Full-color PNG stays full color even when `color` is set and isMask is false.
        ThemeIcon pngIcon;
        pngIcon.setSize(QSizeF(48, 48));
        pngIcon.setColor(QColor(0x00, 0xFF, 0x00));
        pngIcon.setIsMask(false);
        pngIcon.setSource(QStringLiteral("test-fullcolor"));

        QCOMPARE(pngIcon.status(), ThemeIcon::Ready);
        QCOMPARE(pngIcon.isValid(), true);
        const QImage pngImg = pngIcon.renderedImage();
        QVERIFY(!pngImg.isNull());
        QCOMPARE(pngImg.size(), QSize(48, 48));
        const QColor centerPx = pngImg.pixelColor(24, 24);
        QCOMPARE(centerPx.red(), 0xE0);
        QCOMPARE(centerPx.green(), 0x30);
        QCOMPARE(centerPx.blue(), 0x20);

        // Full-color SVG stays full color when isMask is false, and tints when isMask is true.
        ThemeIcon svgIcon;
        svgIcon.setSize(QSizeF(32, 32));
        svgIcon.setColor(QColor(0xFF, 0x22, 0x88));
        svgIcon.setIsMask(false);
        svgIcon.setSource(QStringLiteral("test-vector"));

        QCOMPARE(svgIcon.status(), ThemeIcon::Ready);
        QCOMPARE(svgIcon.isValid(), true);
        const QColor unmaskedPx = svgIcon.renderedImage().pixelColor(16, 16);
        QCOMPARE(unmaskedPx.red(), 0x22);
        QCOMPARE(unmaskedPx.green(), 0xAA);
        QCOMPARE(unmaskedPx.blue(), 0x44);

        QSignalSpy statusSpy(&svgIcon, &ThemeIcon::statusChanged);
        svgIcon.setIsMask(true);
        const QColor maskedPx = svgIcon.renderedImage().pixelColor(16, 16);
        QCOMPARE(maskedPx.red(), 0xFF);
        QCOMPARE(maskedPx.green(), 0x22);
        QCOMPARE(maskedPx.blue(), 0x88);
        QCOMPARE(svgIcon.status(), ThemeIcon::Ready);
        QCOMPARE(statusSpy.count(), 0);

        // Updating color re-tints from the cached base image without losing Status::Ready.
        svgIcon.setColor(QColor(0x11, 0xCC, 0x55));
        const QColor retintedPx = svgIcon.renderedImage().pixelColor(16, 16);
        QCOMPARE(retintedPx.red(), 0x11);
        QCOMPARE(retintedPx.green(), 0xCC);
        QCOMPARE(retintedPx.blue(), 0x55);
        QCOMPARE(svgIcon.status(), ThemeIcon::Ready);
        QCOMPARE(statusSpy.count(), 0);

        // Disabling isMask restores the original untinted pixels from the cached base image.
        svgIcon.setIsMask(false);
        const QColor restoredPx = svgIcon.renderedImage().pixelColor(16, 16);
        QCOMPARE(restoredPx.red(), 0x22);
        QCOMPARE(restoredPx.green(), 0xAA);
        QCOMPARE(restoredPx.blue(), 0x44);

        // Symbolic SVG (-symbolic suffix) tints to `color` even when isMask is false.
        ThemeIcon symbolicIcon;
        symbolicIcon.setSize(QSizeF(24, 24));
        symbolicIcon.setIsMask(false);
        symbolicIcon.setColor(QColor(0x44, 0x99, 0xEE));
        symbolicIcon.setSource(QStringLiteral("test-signal-symbolic"));

        QCOMPARE(symbolicIcon.status(), ThemeIcon::Ready);
        QCOMPARE(symbolicIcon.isValid(), true);
        const QColor symPx = symbolicIcon.renderedImage().pixelColor(12, 12);
        QCOMPARE(symPx.red(), 0x44);
        QCOMPARE(symPx.green(), 0x99);
        QCOMPARE(symPx.blue(), 0xEE);

        // Pixmaps fallback directory resolves when icon is absent from themes.
        ThemeIcon pixmapFallback;
        pixmapFallback.setSize(QSizeF(32, 32));
        pixmapFallback.setSource(QStringLiteral("test-pixmap-only"));
        QCOMPARE(pixmapFallback.status(), ThemeIcon::Ready);
        QCOMPARE(pixmapFallback.renderedImage().pixelColor(16, 16), QColor(0xD0, 0x90, 0x10, 0xFF));
    }

    void testFallbackIconName()
    {
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setFallback(QStringLiteral("test-vector"));
        icon.setSource(QStringLiteral("org.example.does-not-exist"));

        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.isValid(), true);
        const QColor px = icon.renderedImage().pixelColor(12, 12);
        QCOMPARE(px.green(), 0xAA);
    }

    void testAbsolutePathsAndUrls()
    {
        // Absolute filesystem path (PNG).
        ThemeIcon absPng;
        absPng.setSize(QSizeF(32, 32));
        absPng.setSource(m_absPngPath);
        QCOMPARE(absPng.status(), ThemeIcon::Ready);
        QCOMPARE(absPng.renderedImage().pixelColor(16, 16), QColor(0x90, 0x20, 0xB0, 0xFF));

        // file:// URL as QUrl and as QString.
        ThemeIcon fileUrl;
        fileUrl.setSize(QSizeF(32, 32));
        fileUrl.setSource(QUrl::fromLocalFile(m_absSvgPath));
        QCOMPARE(fileUrl.status(), ThemeIcon::Ready);
        QCOMPARE(fileUrl.renderedImage().pixelColor(16, 16), QColor(0x11, 0x88, 0xCC, 0xFF));

        ThemeIcon fileUrlStr;
        fileUrlStr.setSize(QSizeF(32, 32));
        fileUrlStr.setSource(QUrl::fromLocalFile(m_absPngPath).toString());
        QCOMPARE(fileUrlStr.status(), ThemeIcon::Ready);
        QCOMPARE(fileUrlStr.renderedImage().pixelColor(16, 16), QColor(0x90, 0x20, 0xB0, 0xFF));

        // qrc:/ URL (bundled PhosphorMark SVG).
        ThemeIcon qrcIcon;
        qrcIcon.setSize(QSizeF(32, 32));
        qrcIcon.setIsMask(true);
        qrcIcon.setColor(QColor(0xEE, 0x55, 0x33));
        qrcIcon.setSource(QUrl(QStringLiteral("qrc:/qt/qml/Phosphor/Widgets/assets/phosphor-mark-symbolic.svg")));
        QCOMPARE(qrcIcon.status(), ThemeIcon::Ready);
        QCOMPARE(qrcIcon.isValid(), true);
        QCOMPARE(qrcIcon.renderedImage().size(), QSize(32, 32));
    }

    void testQtImageTypesAsSource()
    {
        QImage rawImg(20, 20, QImage::Format_ARGB32);
        rawImg.fill(QColor(0x12, 0x34, 0x56, 0xFF));

        ThemeIcon imgIcon;
        imgIcon.setSize(QSizeF(20, 20));
        imgIcon.setSource(QVariant::fromValue(rawImg));
        QCOMPARE(imgIcon.status(), ThemeIcon::Ready);
        QCOMPARE(imgIcon.renderedImage().pixelColor(10, 10), QColor(0x12, 0x34, 0x56, 0xFF));

        QPixmap rawPm = QPixmap::fromImage(rawImg);
        ThemeIcon pmIcon;
        pmIcon.setSize(QSizeF(20, 20));
        pmIcon.setSource(QVariant::fromValue(rawPm));
        QCOMPARE(pmIcon.status(), ThemeIcon::Ready);
        QCOMPARE(pmIcon.renderedImage().pixelColor(10, 10), QColor(0x12, 0x34, 0x56, 0xFF));

        QIcon rawQIcon(rawPm);
        ThemeIcon qiconItem;
        qiconItem.setSize(QSizeF(20, 20));
        qiconItem.setSource(QVariant::fromValue(rawQIcon));
        QCOMPARE(qiconItem.status(), ThemeIcon::Ready);
        QCOMPARE(qiconItem.renderedImage().pixelColor(10, 10), QColor(0x12, 0x34, 0x56, 0xFF));
    }

    void testImageProviderUrl()
    {
        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("test-tray"), new FakeImageProvider());
        engine.addImageProvider(QStringLiteral("test-tex"), new FakeTextureProvider());
        engine.addImageProvider(QStringLiteral("test-async"), new FakeAsyncImageProvider());

        // Image provider (QQmlImageProviderBase::Image).
        {
            QQmlComponent comp(&engine);
            comp.setData(QByteArrayLiteral("import QtQuick\n"
                                           "import Phosphor.Widgets\n"
                                           "ThemeIcon {\n"
                                           "    width: 24\n"
                                           "    height: 24\n"
                                           "    source: \"image://test-tray/tray-dot?v=1\"\n"
                                           "    isMask: false\n"
                                           "}\n"),
                         QUrl(QStringLiteral("qrc:/test_image_provider.qml")));
            QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

            std::unique_ptr<QObject> obj(comp.create());
            auto* icon = qobject_cast<ThemeIcon*>(obj.get());
            QVERIFY(icon != nullptr);
            QCOMPARE(icon->status(), ThemeIcon::Ready);
            QCOMPARE(icon->isValid(), true);
            QCOMPARE(icon->renderedImage().pixelColor(12, 12), QColor(0x10, 0x80, 0xE0, 0xFF));
        }

        // Texture provider (QQmlImageProviderBase::Texture).
        {
            QQmlComponent comp(&engine);
            comp.setData(QByteArrayLiteral("import QtQuick\n"
                                           "import Phosphor.Widgets\n"
                                           "ThemeIcon {\n"
                                           "    width: 24\n"
                                           "    height: 24\n"
                                           "    source: \"image://test-tex/tex-icon?v=1\"\n"
                                           "    isMask: false\n"
                                           "}\n"),
                         QUrl(QStringLiteral("qrc:/test_texture_provider.qml")));
            QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

            std::unique_ptr<QObject> obj(comp.create());
            auto* icon = qobject_cast<ThemeIcon*>(obj.get());
            QVERIFY(icon != nullptr);
            QCOMPARE(icon->status(), ThemeIcon::Ready);
            QCOMPARE(icon->isValid(), true);
            QCOMPARE(icon->renderedImage().pixelColor(12, 12), QColor(0x33, 0xCC, 0x77, 0xFF));
        }

        // Async image provider (QQuickAsyncImageProvider: Loading -> Ready).
        {
            QQmlComponent comp(&engine);
            comp.setData(QByteArrayLiteral("import QtQuick\n"
                                           "import Phosphor.Widgets\n"
                                           "ThemeIcon {\n"
                                           "    width: 24\n"
                                           "    height: 24\n"
                                           "    source: \"image://test-async/async-dot?v=1\"\n"
                                           "    isMask: false\n"
                                           "}\n"),
                         QUrl(QStringLiteral("qrc:/test_async_provider.qml")));
            QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

            std::unique_ptr<QObject> obj(comp.create());
            auto* icon = qobject_cast<ThemeIcon*>(obj.get());
            QVERIFY(icon != nullptr);
            QCOMPARE(icon->status(), ThemeIcon::Loading);
            QCOMPARE(icon->isValid(), false);

            QTRY_COMPARE(icon->status(), ThemeIcon::Ready);
            QCOMPARE(icon->isValid(), true);
            QCOMPARE(icon->renderedImage().pixelColor(12, 12), QColor(0xDD, 0x44, 0xAA, 0xFF));
        }
    }

    void testHidpiScaleSelectionAndResize()
    {
        // Verify scale=2 selects the @2 directory bucket.
        const QString path1x = XdgIconLookup::instance().resolveIconPath(QStringLiteral("test-fullcolor"), 48, 1);
        const QString path2x = XdgIconLookup::instance().resolveIconPath(QStringLiteral("test-fullcolor"), 48, 2);
        QVERIFY(path1x.endsWith(QLatin1String("/48x48/apps/test-fullcolor.png")));
        QVERIFY(path2x.endsWith(QLatin1String("/48x48@2/apps/test-fullcolor.png")));

        // Verify SVG renders crisply at dynamic resized dimensions.
        ThemeIcon svgIcon;
        svgIcon.setSize(QSizeF(24, 24));
        svgIcon.setSource(QStringLiteral("test-vector"));
        QCOMPARE(svgIcon.renderedImage().size(), QSize(24, 24));

        svgIcon.setSize(QSizeF(64, 64));
        QCOMPARE(svgIcon.renderedImage().size(), QSize(64, 64));
    }

    void testThemeChangeInvalidatesCacheAndReloads()
    {
        const QString iconPath = m_tempDir.path() + QStringLiteral("/icons/hicolor/scalable/apps/test-reloadable.svg");
        QVERIFY(writeTextFile(iconPath, solidRectSvg("#cc2222")));

        QQuickWindow window;
        ThemeIcon icon(window.contentItem());
        icon.setSize(QSizeF(24, 24));
        icon.setSource(QStringLiteral("test-reloadable"));
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0xCC, 0x22, 0x22, 0xFF));

        // Qt delivers QEvent::ThemeChange to QWindow; verify window-level event reloads the icon.
        QVERIFY(writeTextFile(iconPath, solidRectSvg("#2255dd")));
        QEvent windowThemeEv(QEvent::ThemeChange);
        QCoreApplication::sendEvent(&window, &windowThemeEv);

        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0x22, 0x55, 0xDD, 0xFF));

        // ApplicationPaletteChange on qApp also invalidates and reloads.
        QVERIFY(writeTextFile(iconPath, solidRectSvg("#33aa66")));
        QEvent paletteEv(QEvent::ApplicationPaletteChange);
        QCoreApplication::sendEvent(QCoreApplication::instance(), &paletteEv);

        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0x33, 0xAA, 0x66, 0xFF));
    }

    void testFallbackDoesNotHardcodeBreeze()
    {
        const QString root = m_tempDir.path();
        const auto writeTheme = [&root](const QString& themeName, const QString& iconName, const QColor& color) {
            const QString themeDir = root + QStringLiteral("/icons/") + themeName;
            const QByteArray index = QByteArrayLiteral("[Icon Theme]\nName=") + themeName.toUtf8()
                + QByteArrayLiteral("\nDirectories=48x48/apps\n\n[48x48/apps]\nSize=48\nType=Fixed\n");
            return writeTextFile(themeDir + QStringLiteral("/index.theme"), index)
                && writeSolidPng(themeDir + QStringLiteral("/48x48/apps/") + iconName + QStringLiteral(".png"),
                                 QSize(48, 48), color);
        };

        QVERIFY(
            writeTheme(QStringLiteral("breeze"), QStringLiteral("test-breeze-only"), QColor(0x11, 0x22, 0x33, 0xFF)));
        QVERIFY(writeTheme(QStringLiteral("breeze-dark"), QStringLiteral("test-breeze-dark-only"),
                           QColor(0x22, 0x33, 0x44, 0xFF)));
        QVERIFY(
            writeTheme(QStringLiteral("Adwaita"), QStringLiteral("test-adwaita-only"), QColor(0x33, 0x44, 0x55, 0xFF)));

        auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setFallbackThemeName(QString());
            XdgIconLookup::instance().clearCache();
        });

        QIcon::setThemeName(QString());
        QIcon::setFallbackThemeName(QString());
        XdgIconLookup::instance().clearCache();

        QVERIFY(XdgIconLookup::instance().resolveIconPath(QStringLiteral("test-breeze-only"), 48, 1).isEmpty());
        QVERIFY(XdgIconLookup::instance().resolveIconPath(QStringLiteral("test-breeze-dark-only"), 48, 1).isEmpty());
        QVERIFY(XdgIconLookup::instance()
                    .resolveIconPath(QStringLiteral("test-adwaita-only"), 48, 1)
                    .endsWith(QLatin1String("/Adwaita/48x48/apps/test-adwaita-only.png")));

        // An explicitly configured fallback theme still resolves.
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));
        XdgIconLookup::instance().clearCache();
        QVERIFY(XdgIconLookup::instance()
                    .resolveIconPath(QStringLiteral("test-breeze-only"), 48, 1)
                    .endsWith(QLatin1String("/breeze/48x48/apps/test-breeze-only.png")));
    }

private:
    QTemporaryDir m_tempDir;
    QString m_absPngPath;
    QString m_absSvgPath;
    SavedEnvVar m_origHome;
    SavedEnvVar m_origDataDirs;
    SavedEnvVar m_origDataHome;
    QString m_origThemeName;
    QString m_origFallbackThemeName;
};

QTEST_MAIN(TestThemeIcon)
#include "test_themeicon.moc"
