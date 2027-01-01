// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QCoreApplication>
#include <QTranslator>

/// A catalog for the texts of one context. As in Polish, 2 to 4 have a form of their own: "%n cores" becomes
/// "few: %n cores" or "many: %n cores". A text that gets its number in another way, such as "%1 cores", stays as it is.
class PluralForms : public QTranslator
{
    Q_OBJECT

public:
    using QTranslator::QTranslator;

    /// The context is the name of the QML or JavaScript file. Only a text that is made later has the forms.
    Q_INVOKABLE void use(const QString& context)
    {
        drop();
        m_context = context.toUtf8();
        QCoreApplication::installTranslator(this);
    }

    Q_INVOKABLE void drop()
    {
        QCoreApplication::removeTranslator(this);
    }

    QString translate(const char* context, const char* sourceText, const char*, int n) const override
    {
        const QString source = QString::fromUtf8(sourceText);
        if (m_context != context || !source.contains(QLatin1String("%n"))) {
            return {};
        }
        return (n >= 2 && n <= 4 ? QStringLiteral("few: ") : QStringLiteral("many: ")) + source;
    }

    bool isEmpty() const override
    {
        return false;
    }

private:
    QByteArray m_context;
};
