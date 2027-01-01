// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/QmlRegistration.h>

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/DesktopFolderModel.h>
#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileClipboard.h>
#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/FileOpener.h>
#include <PhosphorServiceFiles/FileProperties.h>
#include <PhosphorServiceFiles/FileShare.h>
#include <PhosphorServiceFiles/SameDiskFolders.h>
#include <PhosphorServiceFiles/TemplateList.h>
#include <PhosphorServiceFiles/TrashState.h>

#include <QQmlEngine>

#include <mutex>

namespace PhosphorServiceFiles {

namespace {
constexpr int kModuleVersionMajor = 1;
constexpr int kModuleVersionMinor = 0;
constexpr const char* kModule = "Phosphor.Service.Files";
} // namespace

void registerQmlTypes()
{
    // qmlRegister* is for the whole process, and Qt warns about a second
    // registration.
    static std::once_flag once;
    std::call_once(once, [] {
        qmlRegisterType<DesktopFolderModel>(kModule, kModuleVersionMajor, kModuleVersionMinor, "DesktopFolderModel");
        qmlRegisterType<FileActions>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FileActions");
        qmlRegisterType<FileClipboard>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FileClipboard");
        qmlRegisterType<SameDiskFolders>(kModule, kModuleVersionMajor, kModuleVersionMinor, "SameDiskFolders");
        qmlRegisterType<TemplateList>(kModule, kModuleVersionMajor, kModuleVersionMinor, "TemplateList");
        qmlRegisterType<TrashState>(kModule, kModuleVersionMajor, kModuleVersionMinor, "TrashState");
        qmlRegisterType<AppLinks>(kModule, kModuleVersionMajor, kModuleVersionMinor, "AppLinks");
        qmlRegisterType<FileOpener>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FileOpener");
        qmlRegisterType<FileProperties>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FileProperties");
        qmlRegisterType<FileShare>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FileShare");
        // The enums of the namespace: Files.HomeFolder, Files.Picture.
        qmlRegisterUncreatableMetaObject(staticMetaObject, kModule, kModuleVersionMajor, kModuleVersionMinor, "Files",
                                         QStringLiteral("Files has only enums"));
    });
}

} // namespace PhosphorServiceFiles
