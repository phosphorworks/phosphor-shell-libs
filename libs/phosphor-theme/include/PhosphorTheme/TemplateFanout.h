// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorTheme/phosphortheme_export.h>

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace PhosphorTheme {

// Outcome of rendering a template fan-out manifest against a token palette.
struct PHOSPHORTHEME_EXPORT FanoutResult
{
    int rendered = 0;
    int skipped = 0;
    int failed = 0;
    // One reason for each failure, without the name of the manifest and without a period, so that a host can show it to
    // the user: `in template 2, output must be an absolute path, or start with "~/"`. The first template is 1.
    QStringList errors;

    [[nodiscard]] bool ok() const noexcept
    {
        return failed == 0 && errors.isEmpty();
    }
};

// File-based template fan-out for external applications (GTK, Qt, terminals,
// scripts). Reads a JSON manifest listing template input/output pairs, renders
// each enabled template through TemplateEngine::render(), and writes outputs
// atomically via temp-file + rename.
//
// Manifest format (`$XDG_CONFIG_HOME/phosphor-works/templates.json`):
//
//   {
//     "templates": [
//       { "input": "gtk.css.template", "output": "~/.config/gtk-4.0/phosphor.css", "enabled": true }
//     ]
//   }
//
// Security properties:
//   - Manifest must be a regular non-symlink file <= 64 KiB, when run() reads it.
//   - Input templates must be regular non-symlink files <= 1 MiB without `..` traversal.
//   - Output paths must be absolute (or `~/`-prefixed), free of `..` traversal,
//     and never target a symlink.
//   - Fan-out writes files only and never executes shell commands or hooks.
class PHOSPHORTHEME_EXPORT TemplateFanout
{
    Q_DECLARE_TR_FUNCTIONS(PhosphorTheme::TemplateFanout)

public:
    static constexpr qint64 MaxManifestBytes = 64 * 1024;
    static constexpr qint64 MaxTemplateBytes = 1024 * 1024;
    static constexpr int MaxEntries = 64;

    // Default user manifest location:
    // `$XDG_CONFIG_HOME/phosphor-works/templates.json` (or `~/.config/...`).
    [[nodiscard]] static QString defaultManifestPath();

    // Render all enabled entries from `manifestPath` using `tokens`.
    // A missing or empty manifest path is a graceful no-op (`ok() == true`,
    // `rendered == 0`).
    [[nodiscard]] static FanoutResult run(const QVariantMap& tokens,
                                          const QString& manifestPath = defaultManifestPath());

    // Render all enabled entries of a manifest that the host read itself, for
    // example with a file watcher. A relative input path starts at `folder`.
    [[nodiscard]] static FanoutResult run(const QVariantMap& tokens, const QJsonObject& manifest, const QDir& folder);

    // The mistake that lets run() render no entry of `manifest`, without a
    // period. Empty when there is none: a wrong entry stops only itself.
    [[nodiscard]] static QString manifestMistake(const QJsonObject& manifest);
};

} // namespace PhosphorTheme
