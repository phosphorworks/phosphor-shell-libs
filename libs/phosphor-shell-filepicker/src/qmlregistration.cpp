// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellFilePicker/QmlRegistration.h>

#include <PhosphorShellFilePicker/FilePickerModel.h>

#include <QQmlEngine>

#include <mutex>

namespace PhosphorShellFilePicker {

namespace {
constexpr int kModuleVersionMajor = 1;
constexpr int kModuleVersionMinor = 0;
constexpr const char* kModule = "Phosphor.FilePicker";
} // namespace

void registerQmlTypes()
{
    static std::once_flag once;
    std::call_once(once, [] {
        qmlRegisterType<FilePickerModel>(kModule, kModuleVersionMajor, kModuleVersionMinor, "FilePickerModel");
    });
}

} // namespace PhosphorShellFilePicker
