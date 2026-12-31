// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceClipboard/phosphorserviceclipboard_export.h>

#include <QObject>
#include <QStringList>
#include <QVariantMap>

#include <memory>

namespace PhosphorServiceClipboard {

class IClipboardSource;

/// Reads some formats of the clipboard, and writes contents to it.
///
/// The contents are maps from the name of a format to its bytes. They are data of
/// another program, and nothing here checks them.
///
/// It has a clipboard device of its own, so a content of `ClipboardService` counts as one
/// of another program. The clipboard loses a written content when the object ends.
class PHOSPHORSERVICECLIPBOARD_EXPORT ClipboardFormats : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ClipboardFormats)
    /// The compositor lets this program use the clipboard. Else nothing happens here.
    Q_PROPERTY(bool supported READ isSupported CONSTANT)
    /// The formats to read. A change reads the present content again, with a new number.
    Q_PROPERTY(QStringList formats READ formats WRITE setFormats NOTIFY formatsChanged)

public:
    /// The most bytes that it reads of one format.
    static constexpr qint64 MaxFormatBytes = 4 * 1024 * 1024;

    explicit ClipboardFormats(QObject* parent = nullptr);
    ~ClipboardFormats() override;

    [[nodiscard]] bool isSupported() const;
    [[nodiscard]] QStringList formats() const;
    void setFormats(const QStringList& formats);

    /// Puts @p contents on the clipboard in place of any other content. They come back
    /// with `contentsChanged()`, with the same rules as a content of another program.
    /// Empty contents take the last ones of this object away, leave a content of another
    /// program, and always give true. Else it is false when the clipboard does not have
    /// the contents of this object after the call, such as with no compositor.
    Q_INVOKABLE bool write(const QVariantMap& contents);
    /// The same, but only while the clipboard still has the last contents of this object.
    /// Else it returns false and changes nothing. Another program can have written a
    /// moment ago, and this program does not know it yet. Its content is then replaced.
    Q_INVOKABLE bool replaceOwn(const QVariantMap& contents);

Q_SIGNALS:
    void formatsChanged();
    /// The clipboard has another content. This comes at once with no contents, and then
    /// again with the same @p number when all bytes are there. The numbers start with 1
    /// and grow.
    ///
    /// There is no second signal when the content has none of `formats`, when it is
    /// marked as secret, when a format is larger than `MaxFormatBytes`, is empty or
    /// cannot be read, or when the other program never finishes. A next content stops the
    /// reads of this one.
    void contentsChanged(quint64 number, const QVariantMap& contents);

private:
    friend class ClipboardFormatsTest;
    ClipboardFormats(std::unique_ptr<IClipboardSource> source, QObject* parent);

    void begin();
    void finishRead(quint64 id, bool ok, const QByteArray& data);
    void stopReads();

    struct State;
    std::unique_ptr<State> d;
};

} // namespace PhosphorServiceClipboard
