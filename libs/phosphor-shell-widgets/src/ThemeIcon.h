// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSize>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>

class QQuickImageResponse;
class QQuickWindow;
class QUrl;

// Native Qt Quick XDG icon item for Phosphor.Widgets.
// Resolves XDG theme names, file/qrc/image URLs, absolute paths, QIcon, QPixmap,
// and QImage values. Works without Kirigami or a KDE platform theme.
// An SVG icon can leave its text color to the desktop, with the style class
// ColorScheme-Text. Such an icon gets `color` there and keeps its other colors.
// `active` and `selected` do not change that color: the caller chooses it.
class ThemeIcon : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariant source READ source WRITE setSource NOTIFY sourceChanged FINAL)
    Q_PROPERTY(QString fallback READ fallback WRITE setFallback NOTIFY fallbackChanged FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged FINAL)
    Q_PROPERTY(bool isMask READ isMask WRITE setIsMask NOTIFY isMaskChanged FINAL)
    Q_PROPERTY(bool valid READ isValid NOTIFY validChanged FINAL)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool selected READ isSelected WRITE setSelected NOTIFY selectedChanged FINAL)

public:
    // Matches QQuickImageBase::Status integer values so `status === Image.Ready`
    // and `status === ThemeIcon.Ready` are interchangeable in QML bindings.
    enum Status {
        Null = 0,
        Ready = 1,
        Loading = 2,
        Error = 3,
    };
    Q_ENUM(Status)

    explicit ThemeIcon(QQuickItem* parent = nullptr);
    ~ThemeIcon() override;

    [[nodiscard]] QVariant source() const;
    void setSource(const QVariant& source);

    [[nodiscard]] QString fallback() const;
    void setFallback(const QString& fallback);

    [[nodiscard]] QColor color() const;
    void setColor(const QColor& color);

    [[nodiscard]] bool isMask() const;
    void setIsMask(bool isMask);

    [[nodiscard]] bool isValid() const;
    [[nodiscard]] Status status() const;

    [[nodiscard]] bool isActive() const;
    void setActive(bool active);

    [[nodiscard]] bool isSelected() const;
    void setSelected(bool selected);

    // Returns the rendered pixel buffer for unit-test inspection.
    [[nodiscard]] QImage renderedImage() const;

    // Reloads the icon after an application theme or palette change.
    void handleThemeChanged();

Q_SIGNALS:
    void sourceChanged();
    void fallbackChanged();
    void colorChanged();
    void isMaskChanged();
    void validChanged();
    void statusChanged();
    void activeChanged();
    void selectedChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    // An icon with parts that a theme leaves to the text color of the desktop.
    struct SchemeText
    {
        // With the color of the theme.
        QImage picture;
        // The picture without the text color.
        QImage rest;
        // How much of each pixel has the text color, as gray.
        QImage share;

        [[nodiscard]] QImage withColor(const QColor& color) const;
    };

    struct ResolveOutcome
    {
        QImage image;
        bool isSymbolic = false;
        bool usedQIcon = false;
        SchemeText schemeText;
        bool pendingAsync = false;
    };

    void reloadIcon();
    void reapplyTint();
    void cancelAsyncResponse();
    void finishResolvedImage(QImage baseImage, bool sourceIsSymbolic, bool usedQIcon, SchemeText schemeText);
    void setStatus(Status status);
    [[nodiscard]] QIcon::Mode iconMode() const noexcept;
    [[nodiscard]] qreal effectiveDpr() const;
    [[nodiscard]] QSize targetLogicalSize() const;
    [[nodiscard]] QSize targetPixelSize(const QSize& logicalSize, qreal dpr) const;
    [[nodiscard]] ResolveOutcome resolveVariant(const QVariant& value, const QSize& logicalSize, qreal dpr,
                                                bool allowAsync);
    [[nodiscard]] ResolveOutcome resolveStringOrUrl(const QString& raw, const QSize& logicalSize, qreal dpr,
                                                    bool allowAsync);
    // `schemeText` gets the parts of an icon that has the text color of the desktop in it, so a new
    // color can fill them again.
    [[nodiscard]] QImage loadFromFilePath(const QString& filePath, const QSize& pixelSize,
                                          SchemeText& schemeText) const;
    [[nodiscard]] ResolveOutcome loadFromImageProvider(const QUrl& url, const QSize& pixelSize, bool symbolic,
                                                       bool allowAsync);
    [[nodiscard]] QImage loadFromThemeName(const QString& name, const QSize& logicalSize, qreal dpr, bool& usedQIconOut,
                                           SchemeText& schemeText) const;
    [[nodiscard]] QImage applyTintIfNeeded(QImage image, bool sourceIsSymbolic) const;

    QVariant m_source;
    QString m_fallback;
    QColor m_color;
    bool m_isMask = false;
    bool m_active = false;
    bool m_selected = false;
    Status m_status = Status::Null;

    QImage m_baseImage;
    QImage m_image;
    bool m_sourceIsSymbolic = false;
    bool m_usedQIcon = false;
    // The parts of a shown icon that takes `color` as its text color.
    SchemeText m_schemeText;
    bool m_tinted = false;
    QSize m_renderedPixelSize;
    qreal m_lastDpr = 1.0;
    bool m_textureDirty = false;

    QPointer<QQuickWindow> m_watchedWindow;
    QPointer<QQuickImageResponse> m_asyncResponse;
    uint64_t m_asyncGeneration = 0;
};
