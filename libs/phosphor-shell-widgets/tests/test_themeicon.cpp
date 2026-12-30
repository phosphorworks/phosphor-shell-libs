// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../src/ThemeIcon.h"
#include "../src/XdgIconLookup.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QElapsedTimer>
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

// An icon of a theme that expects the desktop to set the text color, as the small icons of Breeze.
// The left half has the text color, and the right half has a color of its own.
QByteArray schemeTextSvg()
{
    return QByteArrayLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
        "<defs><style type=\"text/css\" id=\"current-color-scheme\">"
        ".ColorScheme-Text { stop-color: #ff0000; color: #101010; } .ColorScheme-Text { color:#fcfcfc }"
        ".ColorScheme-Accent { color: #3daee9; }</style></defs>"
        "<rect width=\"12\" height=\"24\" style=\"fill:currentColor\" class=\"ColorScheme-Text\"/>"
        "<rect x=\"12\" width=\"12\" height=\"24\" style=\"fill:currentColor\" class=\"ColorScheme-Accent\"/>"
        "</svg>");
}

// An icon in one color that the desktop sets.
QByteArray oneColorSvg()
{
    return QByteArrayLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
        "<style type=\"text/css\">.ColorScheme-Text { color:#fcfcfc; }</style>"
        "<rect width=\"12\" height=\"24\" style=\"fill:currentColor\" class=\"ColorScheme-Text\"/></svg>");
}

// An icon in one color of its own. It has the rule for the text color and does not use it.
QByteArray stateSvg()
{
    return QByteArrayLiteral(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><style type=\"text/css\">"
        ".ColorScheme-Text { color:#fcfcfc; } .ColorScheme-NegativeText { color:#da4453; }</style>"
        "<rect width=\"12\" height=\"24\" style=\"fill:currentColor\" class=\"ColorScheme-NegativeText\"/></svg>");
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
            "Directories=16x16/apps,24x24/places,32x32/places,22x22/devices,48x48/apps,48x48@2/apps,scalable/"
            "apps,symbolic/status\n"
            "\n"
            "[16x16/apps]\n"
            "Size=16\n"
            "Type=Fixed\n"
            "\n"
            "[24x24/places]\n"
            "Size=24\n"
            "Type=Fixed\n"
            "\n"
            "[22x22/devices]\n"
            "Size=22\n"
            "MinSize=22\n"
            "MaxSize=24\n"
            "Type=Scalable\n"
            "\n"
            "[32x32/places]\n"
            "Size=32\n"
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

        QVERIFY(writeTextFile(hicolor + QStringLiteral("/scalable/apps/test-scheme.svg"), schemeTextSvg()));

        // As the folder of Breeze: one color of the desktop at the small size, colors of its own at the large one.
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/24x24/places/test-folder.svg"), schemeTextSvg()));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/32x32/places/test-folder.svg"), solidRectSvg("#3daee9")));
        // For 26 px, QIcon takes the small file of this icon, and the lookup takes the large one.
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/22x22/devices/test-device.svg"), oneColorSvg()));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/32x32/places/test-device.svg"), solidRectSvg("#3daee9")));
        // The same with the colored file as the small one.
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/22x22/devices/test-disk.svg"), solidRectSvg("#3daee9")));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/32x32/places/test-disk.svg"), oneColorSvg()));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/22x22/devices/test-badge.svg"), solidRectSvg("#3daee9")));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/32x32/places/test-badge.svg"), schemeTextSvg()));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/24x24/places/test-state.svg"), stateSvg()));
        QVERIFY(writeTextFile(
            hicolor + QStringLiteral("/scalable/apps/test-flat.svg"),
            QByteArrayLiteral(
                "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 10\"><style type=\"text/css\">"
                ".ColorScheme-Text { color:#fcfcfc; }</style><rect width=\"64\" height=\"10\" "
                "style=\"fill:currentColor\" class=\"ColorScheme-Text\"/></svg>")));
        // One color in the small file, and a part in the text color in the large one.
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/22x22/devices/test-documents.svg"), oneColorSvg()));
        QVERIFY(writeTextFile(hicolor + QStringLiteral("/32x32/places/test-documents.svg"), schemeTextSvg()));

        // A compressed SVG with one rectangle in #1188cc.
        QVERIFY(writeTextFile(
            hicolor + QStringLiteral("/scalable/apps/test-compressed.svgz"),
            QByteArray::fromBase64("H4sIAAAAAAAC/"
                                   "yWMSwrDMAwFryLUfaR8FqHYXuQqrmMb3Lo4Isrx6xJ4i2EYnjnOCNe7fA6LSeT7JFLVQeehtkgTM1MvEM4c"
                                   "dKuXRQaGaelDZ1rwAppfkix2ASnkmOTmPZdi8TGO6+o9kjP/H/cDywOfQW8AAAA=")));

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

    // A theme gives its small icons one color for the text of a dark or a light desktop. The text
    // color of the item takes its place, or the icon is white on a light surface.
    void testSchemeTextFollowsTheColor_data()
    {
        QTest::addColumn<bool>("platformTheme");
        QTest::newRow("no platform theme") << false;
        QTest::newRow("platform theme") << true;
    }

    void testSchemeTextFollowsTheColor()
    {
        QFETCH(bool, platformTheme);
        const auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setThemeSearchPaths({});
            XdgIconLookup::instance().clearCache();
        });
        if (platformTheme) {
            QIcon::setThemeSearchPaths({m_tempDir.path() + QStringLiteral("/icons")});
            QIcon::setThemeName(QStringLiteral("hicolor"));
            XdgIconLookup::instance().clearCache();
            QVERIFY(QIcon::hasThemeIcon(QStringLiteral("test-scheme")));
        }

        const QColor accent(0x3D, 0xAE, 0xE9);
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setSource(QStringLiteral("test-scheme"));
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(6, 12), QColor(0xFC, 0xFC, 0xFC));

        icon.setColor(QColor(0x10, 0x20, 0x30));
        QCOMPARE(icon.renderedImage().pixelColor(6, 12), QColor(0x10, 0x20, 0x30));
        QCOMPARE(icon.renderedImage().pixelColor(18, 12), accent);

        // The text color changes with the scheme of the shell, also while the icon is a mask.
        QSignalSpy statusSpy(&icon, &ThemeIcon::statusChanged);
        icon.setIsMask(true);
        icon.setColor(QColor(0xE0, 0xE8, 0xF0));
        QCOMPARE(icon.renderedImage().pixelColor(18, 12), QColor(0xE0, 0xE8, 0xF0));
        icon.setIsMask(false);
        QCOMPARE(icon.renderedImage().pixelColor(6, 12), QColor(0xE0, 0xE8, 0xF0));
        QCOMPARE(icon.renderedImage().pixelColor(18, 12), accent);
        QCOMPARE(statusSpy.count(), 0);

        // No color gives the color of the file back.
        icon.setColor(Qt::transparent);
        QCOMPARE(icon.renderedImage().pixelColor(6, 12), QColor(0xFC, 0xFC, 0xFC));

        // An icon without the rule does not keep the text of this one.
        icon.setColor(QColor(0x10, 0x20, 0x30));
        icon.setSource(QStringLiteral("test-vector"));
        icon.setColor(QColor(0xE0, 0xE8, 0xF0));
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0x22, 0xAA, 0x44));
    }

    // Between two sizes, the larger icon with its own colors must not become the small one.
    void testALargeIconKeepsItsColors_data()
    {
        QTest::addColumn<bool>("platformTheme");
        QTest::addColumn<int>("size");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QColor>("expected");
        const QColor text(0x10, 0x20, 0x30);
        const QColor own(0x3D, 0xAE, 0xE9);
        for (const bool platformTheme : {false, true}) {
            const char* theme = platformTheme ? "platform" : "no platform";
            QTest::addRow("%s theme, 20 px", theme) << platformTheme << 20 << QStringLiteral("test-folder") << text;
            QTest::addRow("%s theme, 24 px", theme) << platformTheme << 24 << QStringLiteral("test-folder") << text;
            QTest::addRow("%s theme, 26 px", theme) << platformTheme << 26 << QStringLiteral("test-folder") << own;
            QTest::addRow("%s theme, 28 px", theme) << platformTheme << 28 << QStringLiteral("test-folder") << own;
            QTest::addRow("%s theme, 32 px", theme) << platformTheme << 32 << QStringLiteral("test-folder") << own;
            QTest::addRow("%s theme, 40 px", theme) << platformTheme << 40 << QStringLiteral("test-folder") << own;
            QTest::addRow("%s theme, device 24 px", theme)
                << platformTheme << 24 << QStringLiteral("test-device") << text;
            QTest::addRow("%s theme, device 26 px", theme)
                << platformTheme << 26 << QStringLiteral("test-device") << (platformTheme ? text : own);
            QTest::addRow("%s theme, disk 26 px", theme)
                << platformTheme << 26 << QStringLiteral("test-disk") << (platformTheme ? own : text);
            QTest::addRow("%s theme, badge 26 px", theme)
                << platformTheme << 26 << QStringLiteral("test-badge") << (platformTheme ? own : text);
            QTest::addRow("%s theme, documents 26 px", theme)
                << platformTheme << 26 << QStringLiteral("test-documents") << text;
            QTest::addRow("%s theme, state 24 px", theme)
                << platformTheme << 24 << QStringLiteral("test-state") << QColor(0xDA, 0x44, 0x53);
        }
    }

    void testALargeIconKeepsItsColors()
    {
        QFETCH(bool, platformTheme);
        QFETCH(int, size);
        QFETCH(QString, name);
        QFETCH(QColor, expected);
        const auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setThemeSearchPaths({});
            XdgIconLookup::instance().clearCache();
        });
        if (platformTheme) {
            QIcon::setThemeSearchPaths({m_tempDir.path() + QStringLiteral("/icons")});
            QIcon::setThemeName(QStringLiteral("hicolor"));
            XdgIconLookup::instance().clearCache();
        }
        ThemeIcon icon;
        icon.setSize(QSizeF(size, size));
        icon.setColor(QColor(0x10, 0x20, 0x30));
        icon.setSource(name);
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        const QImage image = icon.renderedImage();
        QCOMPARE(image.pixelColor(image.width() / 4, image.height() / 2), expected);

        // A mask tints the full icon, and the end of the mask gives the same colors back.
        icon.setIsMask(true);
        QCOMPARE(icon.renderedImage().pixelColor(image.width() / 4, image.height() / 2), QColor(0x10, 0x20, 0x30));
        icon.setIsMask(false);
        QCOMPARE(icon.renderedImage(), image);
        ThemeIcon masked;
        masked.setIsMask(true);
        masked.setSize(QSizeF(size, size));
        masked.setColor(QColor(0x10, 0x20, 0x30));
        masked.setSource(name);
        masked.setIsMask(false);
        QCOMPARE(masked.renderedImage(), image);
        // The mode at the load does not change the color.
        if (expected == QColor(0x10, 0x20, 0x30)) {
            ThemeIcon selected;
            selected.setSelected(true);
            selected.setSize(QSizeF(size, size));
            selected.setColor(expected);
            selected.setSource(name);
            QCOMPARE(selected.renderedImage(), image);
        }
    }

    // The size of a flat icon in the item has a rounded side. Each column must have the color.
    void testAFlatIconHasTheColorToItsEnds_data()
    {
        QTest::addColumn<bool>("platformTheme");
        QTest::newRow("no platform theme") << false;
        QTest::newRow("platform theme") << true;
    }

    void testAFlatIconHasTheColorToItsEnds()
    {
        QFETCH(bool, platformTheme);
        const auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setThemeSearchPaths({});
            XdgIconLookup::instance().clearCache();
        });
        if (platformTheme) {
            QIcon::setThemeSearchPaths({m_tempDir.path() + QStringLiteral("/icons")});
            QIcon::setThemeName(QStringLiteral("hicolor"));
            XdgIconLookup::instance().clearCache();
        }
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setColor(QColor(0x10, 0x20, 0x30));
        icon.setSource(QStringLiteral("test-flat"));
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        const QImage image = icon.renderedImage();
        for (int x = 0; x < image.width(); ++x) {
            QCOMPARE(image.pixelColor(x, image.height() / 2), QColor(0x10, 0x20, 0x30));
        }
    }

    // An icon engine can draw the file with the colors of its desktop, as the one of KDE does.
    void testAnEngineWithOtherColors_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("top");
        QTest::newRow("square") << QSize(24, 24) << 0;
        QTest::newRow("wide") << QSize(48, 24) << 0;
        // Another file can have a shape that differs by a row.
        QTest::newRow("one row less") << QSize(48, 48) << 1;
    }

    void testAnEngineWithOtherColors()
    {
        QFETCH(QSize, size);
        QFETCH(int, top);
        const auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setThemeSearchPaths({});
            XdgIconLookup::instance().clearCache();
        });
        // The same icon as `test-scheme`, in the center of the picture.
        const int side = size.height();
        const int left = (size.width() - side) / 2;
        const QString root = m_tempDir.filePath(QStringLiteral("engine-%1-%2").arg(size.width()).arg(side));
        QVERIFY(writeTextFile(root + QStringLiteral("/hicolor/index.theme"),
                              QByteArrayLiteral("[Icon Theme]\nName=Hicolor\nDirectories=scalable/apps\n\n[scalable/"
                                                "apps]\nSize=24\nMinSize=1\nMaxSize=512\nType=Scalable\n")));
        const auto rect = [&](int x, const QString& color) {
            return QStringLiteral("<rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"%5\"/>")
                .arg(x)
                .arg(top)
                .arg(side / 2)
                .arg(side - top)
                .arg(color);
        };
        const QString svg = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %1 %2\">")
                                .arg(size.width())
                                .arg(side)
            + rect(left, QStringLiteral("#f0f0f0")) + rect(left + side / 2, QStringLiteral("#20c040"))
            + QStringLiteral("</svg>");
        QVERIFY(writeTextFile(root + QStringLiteral("/hicolor/scalable/apps/test-scheme.svg"), svg.toUtf8()));
        QIcon::setThemeSearchPaths({root});
        QIcon::setThemeName(QStringLiteral("hicolor"));
        XdgIconLookup::instance().clearCache();

        const QColor accent(0x20, 0xC0, 0x40);
        ThemeIcon icon;
        icon.setSize(size);
        icon.setSource(QStringLiteral("test-scheme"));
        QCOMPARE(icon.renderedImage().size(), size);
        // Without a color, the picture of the engine stays.
        QCOMPARE(icon.renderedImage().pixelColor(left + side / 4, side / 2), QColor(0xF0, 0xF0, 0xF0));
        icon.setColor(QColor(0x10, 0x20, 0x30));
        QCOMPARE(icon.renderedImage().pixelColor(left + side / 4, side / 2), QColor(0x10, 0x20, 0x30));
        QCOMPARE(icon.renderedImage().pixelColor(left + side * 3 / 4, side / 2), accent);
        icon.setColor(Qt::transparent);
        QCOMPARE(icon.renderedImage().pixelColor(left + side / 4, side / 2), QColor(0xF0, 0xF0, 0xF0));
    }

    void testSchemeTextOfAFallbackFollowsTheColor()
    {
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setFallback(QStringLiteral("test-scheme"));
        icon.setSource(QStringLiteral("org.example.nonexistent-app"));
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        icon.setColor(QColor(0x10, 0x20, 0x30));
        QCOMPARE(icon.renderedImage().pixelColor(6, 12), QColor(0x10, 0x20, 0x30));
    }

    /// Qt draws the shapes of a clip path that is not in <defs>. The large icons of Adwaita have such paths, and
    /// their ground was black.
    void testAClipPathIsNoShape_data()
    {
        QTest::addColumn<QByteArray>("clips");
        QTest::addColumn<QByteArray>("start");
        const QByteArray big = "<clipPath id=\"a\"><rect width=\"48\" height=\"48\"/></clipPath>";
        QTest::newRow("in the picture") << big << QByteArray();
        QTest::newRow("in defs") << QByteArray("<defs>" + big + "</defs>") << QByteArray();
        QTest::newRow("several") << QByteArray(big + "<clipPath id=\"b\">\n<path d=\"M0 0h20v20H0z\"/>\n</clipPath>")
                                 << QByteArray();
        QTest::newRow("with a prefix") << QByteArray(
            "<s:clipPath id=\"a\"><s:rect width=\"48\" "
            "height=\"48\"/></s:clipPath>")
                                       << QByteArray();
        QTest::newRow("comments") << QByteArray(
            "<!-- the <clipPath> of the icon --><clipPath id=\"a\"><!-- </clipPath> -->"
            "<rect width=\"48\" height=\"48\"/></clipPath><style><![CDATA[ /* <clipPath> */ ]]></style>")
                                  << QByteArray();
        QTest::newRow("in a group") << QByteArray("<g>\xC3\xA9 " + big + "</g>") << QByteArray();
        // The shape after an empty clip path is a part of the picture.
        QTest::newRow("empty") << QByteArray("<clipPath id=\"b\"/>" + big) << QByteArray();
        QTest::newRow("in a group of defs")
            << QByteArray("<defs><g id=\"q\">" + big + "</g></defs><use xlink:href=\"#q\"/>") << QByteArray();
        QTest::newRow("a prefix that is not declared")
            << QByteArray(big + "<g inkscape:label=\"x\"/><sodipodi:namedview/>") << QByteArray();
        QTest::newRow("a mark at the start") << big << QByteArray("\xEF\xBB\xBF");
    }

    void testAClipPathIsNoShape()
    {
        QFETCH(const QByteArray, clips);
        QFETCH(const QByteArray, start);
        const auto restore = qScopeGuard([] {
            QIcon::setThemeName(QString());
            QIcon::setThemeSearchPaths({});
            XdgIconLookup::instance().clearCache();
        });
        const QString path = m_tempDir.path() + QStringLiteral("/icons/hicolor/scalable/apps/test-clip.svg");
        const QByteArray scheme = "<style type=\"text/css\">.ColorScheme-Text { color:#fcfcfc; }</style>";
        for (const QByteArray& style : {QByteArray(), scheme}) {
            QVERIFY(writeTextFile(
                path,
                start
                    + "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:s=\"http://www.w3.org/2000/svg\" "
                      "viewBox=\"0 0 24 24\">"
                    + style
                    + "<clipPath id=\"none\"/><rect x=\"16\" y=\"8\" width=\"4\" height=\"8\" fill=\"#22aa44\"/>"
                    + clips
                    + "<g clip-path=\"url(#a)\"><rect x=\"8\" y=\"8\" width=\"4\" height=\"8\" fill=\"#1188cc\"/>"
                      "</g></svg>"));
            // By its path, by its name, and by its name with a platform theme, which has an icon engine of its own.
            for (const int way : {0, 1, 2}) {
                if (way == 2) {
                    QIcon::setThemeSearchPaths({m_tempDir.path() + QStringLiteral("/icons")});
                    QIcon::setThemeName(QStringLiteral("hicolor"));
                    QVERIFY(QIcon::hasThemeIcon(QStringLiteral("test-clip")));
                } else {
                    QIcon::setThemeName(QString());
                }
                XdgIconLookup::instance().clearCache();
                ThemeIcon icon;
                icon.setSize(QSizeF(24, 24));
                icon.setSource(way == 0 ? path : QStringLiteral("test-clip"));
                QCOMPARE(icon.status(), ThemeIcon::Ready);
                const QImage picture = icon.renderedImage();
                QCOMPARE(picture.pixelColor(2, 2).alpha(), 0);
                QCOMPARE(picture.pixelColor(22, 22).alpha(), 0);
                QCOMPARE(picture.pixelColor(10, 12), QColor(0x11, 0x88, 0xCC));
                QCOMPARE(picture.pixelColor(18, 12), QColor(0x22, 0xAA, 0x44));
            }
        }
    }

    /// An icon with a picture beside it keeps that picture.
    void testAClipPathWithAPictureBeside()
    {
        QVERIFY(
            writeSolidPng(m_tempDir.filePath(QStringLiteral("beside/i.png")), QSize(8, 8), QColor(0xE0, 0x30, 0x20)));
        const QString path = m_tempDir.filePath(QStringLiteral("beside/icon.svg"));
        QVERIFY(writeTextFile(path,
                              "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                              "viewBox=\"0 0 24 24\"><clipPath id=\"a\"><rect width=\"4\" height=\"4\"/></clipPath>"
                              "<image x=\"8\" y=\"8\" width=\"8\" height=\"8\" xlink:href=\"i.png\"/></svg>"));
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setSource(path);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0xE0, 0x30, 0x20));
    }

    /// An entity can hide the place of a clip path. The icon then stays as Qt draws it.
    void testAClipPathAfterAnEmptyEntity()
    {
        const QString path = m_tempDir.filePath(QStringLiteral("entity.svg"));
        QVERIFY(writeTextFile(path,
                              "<!DOCTYPE svg [<!ENTITY t \"\">]><svg xmlns=\"http://www.w3.org/2000/svg\" "
                              "viewBox=\"0 0 24 24\">&t;<clipPath id=\"a\"><rect width=\"4\" height=\"4\"/></clipPath>"
                              "<rect x=\"8\" y=\"8\" width=\"8\" height=\"8\" fill=\"#1188cc\"/></svg>"));
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setSource(path);
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0x11, 0x88, 0xCC));
    }

    /// The clip path of an entity at the end of a broken file has no place in the text.
    void testAClipPathOfAnEntityAtTheEnd()
    {
        const QString path = m_tempDir.filePath(QStringLiteral("end.svg"));
        QVERIFY(writeTextFile(path, "<!DOCTYPE svg [<!ENTITY t \"abc<clipPath/>\">]><svg>&t;"));
        ThemeIcon icon;
        icon.setSource(path);
        QCOMPARE(icon.status(), ThemeIcon::Error);
    }

    /// A file with a clip path as its root, or with a part of one, is no icon. It does not stop the program.
    void testAFileThatIsOnlyAClipPath_data()
    {
        QTest::addColumn<QByteArray>("text");
        const QByteArray declaration = "<?xml version=\"1.0\"?>";
        QTest::newRow("alone") << QByteArray("<clipPath/>");
        QTest::newRow("after a space") << QByteArray(" <clipPath/>");
        QTest::newRow("after a line") << QByteArray("\n<clipPath></clipPath>");
        QTest::newRow("after a comment") << QByteArray("<!-- a --><clipPath/>");
        QTest::newRow("after a comment and a line") << QByteArray("<!-- a -->\n<clipPath/>");
        QTest::newRow("after a space and a comment") << QByteArray(" <!-- a --> <clipPath/>");
        QTest::newRow("after a declaration") << QByteArray(declaration + "<clipPath/>");
        QTest::newRow("after a declaration and a line") << QByteArray(declaration + "\n<clipPath/>");
        QTest::newRow("after a mark") << QByteArray("\xEF\xBB\xBF<clipPath/>");
        QTest::newRow("after a mark and a space") << QByteArray("\xEF\xBB\xBF <clipPath/>");
        QTest::newRow("after a document type") << QByteArray("<!DOCTYPE svg [<!ENTITY t \"\">]> <clipPath/>");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("only a mark") << QByteArray("\xEF\xBB\xBF");
        QTest::newRow("only the word") << QByteArray("clipPath");
        QTest::newRow("cut in the name") << QByteArray("<clipPath");
        QTest::newRow("cut in the name after a space") << QByteArray(" <clipPath");
        QTest::newRow("cut after the tag") << QByteArray(" <clipPath>");
        QTest::newRow("cut in the end tag") << QByteArray("<svg><clipPath></clipPath");
        QTest::newRow("only an end tag") << QByteArray(" </clipPath>");
    }

    void testAFileThatIsOnlyAClipPath()
    {
        QFETCH(const QByteArray, text);
        const QString path = m_tempDir.filePath(QStringLiteral("root.svg"));
        QVERIFY(writeTextFile(path, text));
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setSource(path);
        QCOMPARE(icon.status(), ThemeIcon::Error);
    }

    /// A broken file with many open tags does not stop the interface.
    void testManyOpenClipPaths()
    {
        const QString path = m_tempDir.filePath(QStringLiteral("open.svg"));
        QVERIFY(writeTextFile(
            path, "<svg xmlns=\"http://www.w3.org/2000/svg\">" + QByteArray("<clipPath>").repeated(100000)));
        ThemeIcon icon;
        QElapsedTimer timer;
        timer.start();
        icon.setSource(path);
        QCOMPARE(icon.status(), ThemeIcon::Error);
        QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
    }

    void testCompressedSvg()
    {
        ThemeIcon icon;
        icon.setSize(QSizeF(24, 24));
        icon.setSource(m_tempDir.filePath(QStringLiteral("icons/hicolor/scalable/apps/test-compressed.svgz")));
        QCOMPARE(icon.status(), ThemeIcon::Ready);
        QCOMPARE(icon.renderedImage().pixelColor(12, 12), QColor(0x11, 0x88, 0xCC));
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
