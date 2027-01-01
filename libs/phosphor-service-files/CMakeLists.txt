# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# PhosphorServiceFiles: the desktop folder of the user as a list model that
# follows the changes of other programs, the file actions and the copies of the
# user, the start of the app links that the user allowed, and the apps that open
# the files.

cmake_minimum_required(VERSION 3.20)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PhosphorShellLibsDefinitions.cmake")

set(PHOSPHORSERVICEFILES_VERSION "0.1.0")

# The Qt floor this library requires AND advertises in its generated
# PhosphorServiceFilesConfig.cmake. Taken from the top-level QT_MIN_VERSION when built in-tree so
# the two cannot drift, with its own value for a STANDALONE build, where that
# variable does not exist. The fallback is not optional: the Config template
# substitutes this, and an undefined variable expands to nothing and ships a config
# whose find_dependency(Qt6 ...) carries no version floor at all.
if(DEFINED QT_MIN_VERSION)
    set(PHOSPHORSERVICEFILES_QT_MIN ${QT_MIN_VERSION})
else()
    set(PHOSPHORSERVICEFILES_QT_MIN "6.11.0")
endif()

if(NOT PROJECT_VERSION)
    project(PhosphorServiceFiles VERSION ${PHOSPHORSERVICEFILES_VERSION} LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_AUTOMOC ON)
endif()

include(GenerateExportHeader)

# ═══════════════════════════════════════════════════════════════════════════════
# Dependencies
# ═══════════════════════════════════════════════════════════════════════════════
#
# Core / Qml: the model and its registration. PhosphorFsLoader is PRIVATE:
# WatchedFileSet follows the path of the folder.
find_package(Qt6 ${PHOSPHORSERVICEFILES_QT_MIN} REQUIRED COMPONENTS Core DBus Qml)
find_package(LibArchive 3.6 REQUIRED)

if(NOT TARGET PhosphorFsLoader::PhosphorFsLoader)
    find_package(PhosphorFsLoader CONFIG REQUIRED)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Library
# ═══════════════════════════════════════════════════════════════════════════════

set(phosphorservicefiles_public_HDRS
    include/PhosphorServiceFiles/PhosphorServiceFiles.h
    include/PhosphorServiceFiles/QmlRegistration.h
    include/PhosphorServiceFiles/AppLinks.h
    include/PhosphorServiceFiles/ClipboardFiles.h
    include/PhosphorServiceFiles/DesktopFolderModel.h
    include/PhosphorServiceFiles/FileActions.h
    include/PhosphorServiceFiles/FileClipboard.h
    include/PhosphorServiceFiles/FileEntry.h
    include/PhosphorServiceFiles/FileName.h
    include/PhosphorServiceFiles/FileOpener.h
    include/PhosphorServiceFiles/FileProperties.h
    include/PhosphorServiceFiles/FileShare.h
    include/PhosphorServiceFiles/FileTransfer.h
    include/PhosphorServiceFiles/FileType.h
    include/PhosphorServiceFiles/NodeId.h
    include/PhosphorServiceFiles/SameDiskFolders.h
    include/PhosphorServiceFiles/TemplateList.h
    include/PhosphorServiceFiles/TrashState.h
)

set(phosphorservicefiles_SRCS
    src/qmlregistration.cpp
    src/actionfolder.cpp
    src/actionfolder.h
    src/actionids.h
    src/actionproblem.cpp
    src/actionproblem.h
    src/actionrunner.cpp
    src/actionrunner.h
    src/actionworker.cpp
    src/actionworker.h
    src/appcatalog.cpp
    src/appcatalog.h
    src/appchoice.cpp
    src/appchoice.h
    src/appkey.h
    src/applinks.cpp
    src/applinkworker.cpp
    src/applinkworker.h
    src/approvalkey.cpp
    src/approvalkey.h
    src/approvalstore.cpp
    src/approvalstore.h
    src/clipboardfiles.cpp
    src/clockwait.cpp
    src/clockwait.h
    src/copyfault.cpp
    src/copyfault.h
    src/descriptor.cpp
    src/descriptor.h
    src/desktopfile.cpp
    src/desktopfile.h
    src/desktopfoldermodel.cpp
    src/disklooker.cpp
    src/disklooker.h
    src/entrycopy.cpp
    src/entrycopy.h
    src/entryorder.cpp
    src/entryorder.h
    src/entrymove.cpp
    src/entrymove.h
    src/entrytransfer.cpp
    src/entrytransfer.h
    src/fileactions.cpp
    src/fileclipboard.cpp
    src/filecontent.cpp
    src/filecontent.h
    src/filecopy.cpp
    src/filecopy.h
    src/filefacts.cpp
    src/filefacts.h
    src/filename.cpp
    src/fileopener.cpp
    src/fileopenworker.cpp
    src/fileopenworker.h
    src/fileproperties.cpp
    src/fileshare.cpp
    src/fileshareworker.cpp
    src/fileshareworker.h
    src/filetype.cpp
    src/filetype.h
    src/folderplace.cpp
    src/folderplace.h
    src/folderscan.cpp
    src/folderscan.h
    src/folderscanner.cpp
    src/folderscanner.h
    src/folderworker.cpp
    src/folderworker.h
    src/hiddenentry.cpp
    src/hiddenentry.h
    src/hidings.cpp
    src/hidings.h
    src/keygate.h
    src/knownids.cpp
    src/knownids.h
    src/launchplan.cpp
    src/launchplan.h
    src/mimeapps.cpp
    src/mimeapps.h
    src/mimeappsfile.cpp
    src/mimeappsfile.h
    src/mountwatch.cpp
    src/mountwatch.h
    src/moveplaces.cpp
    src/moveplaces.h
    src/nametext.cpp
    src/nametext.h
    src/newfiletask.cpp
    src/newfiletask.h
    src/newfolder.cpp
    src/newfolder.h
    src/nodeid.cpp
    src/opentarget.cpp
    src/opentarget.h
    src/packtask.cpp
    src/packtask.h
    src/propertyreader.cpp
    src/propertyreader.h
    src/removalend.cpp
    src/removalend.h
    src/removals.cpp
    src/removals.h
    src/renaming.cpp
    src/renaming.h
    src/replacement.cpp
    src/replacement.h
    src/runningcopies.cpp
    src/runningcopies.h
    src/samediskfolders.cpp
    src/sourceflush.cpp
    src/sourceflush.h
    src/sourceremoval.cpp
    src/sourceremoval.h
    src/sourcewalk.cpp
    src/sourcewalk.h
    src/stalefolders.cpp
    src/stalefolders.h
    src/systemapps.cpp
    src/systemapps.h
    src/templatelist.cpp
    src/templatetask.cpp
    src/templatetask.h
    src/transferjobs.cpp
    src/transferjobs.h
    src/transferstep.h
    src/transfertask.cpp
    src/transfertask.h
    src/transferundo.cpp
    src/transferundo.h
    src/transferworker.cpp
    src/transferworker.h
    src/trashcleaner.cpp
    src/trashcleaner.h
    src/trashfolder.cpp
    src/trashfolder.h
    src/trashgate.cpp
    src/trashgate.h
    src/trashinfo.cpp
    src/trashinfo.h
    src/trashmove.cpp
    src/trashmove.h
    src/trashstate.cpp
    src/trashwatcher.cpp
    src/trashwatcher.h
    src/treerecord.cpp
    src/treerecord.h
    src/treeremoval.cpp
    src/treeremoval.h
    src/treesize.cpp
    src/treesize.h
    src/undotask.cpp
    src/undotask.h
    src/workerthreads.cpp
    src/workerthreads.h
    src/zipwriter.cpp
    src/zipwriter.h
)

if(NOT COMMAND phosphor_install_targets)
    # Configured on its own: the install functions come with phosphor-libs.
    find_package(PhosphorPaths REQUIRED)
endif()
# The reader of the Exec line and the start of an app. The parent adds it, or
# this library does when it is configured on its own.
if(NOT TARGET PhosphorDesktopLaunch)
    add_subdirectory(../phosphor-desktop-launch phosphor-desktop-launch)
endif()
# The order of the names. The parent adds it, or this library does when it is
# configured on its own.
if(NOT TARGET PhosphorNameOrder)
    add_subdirectory(../phosphor-name-order phosphor-name-order)
endif()
add_library(PhosphorServiceFiles SHARED
    ${phosphorservicefiles_public_HDRS}
    ${phosphorservicefiles_SRCS}
)

add_library(PhosphorServiceFiles::PhosphorServiceFiles ALIAS PhosphorServiceFiles)

generate_export_header(PhosphorServiceFiles
    EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFiles/phosphorservicefiles_export.h
    EXPORT_MACRO_NAME PHOSPHORSERVICEFILES_EXPORT
)

if(NOT DEFINED KDE_INSTALL_INCLUDEDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_INCLUDEDIR ${CMAKE_INSTALL_INCLUDEDIR})
endif()

if(NOT DEFINED KDE_INSTALL_LIBDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_LIBDIR ${CMAKE_INSTALL_LIBDIR})
endif()

if(NOT DEFINED KDE_INSTALL_BINDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_BINDIR ${CMAKE_INSTALL_BINDIR})
endif()

target_include_directories(PhosphorServiceFiles
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
        $<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>
)

target_compile_features(PhosphorServiceFiles PUBLIC cxx_std_23)

target_link_libraries(PhosphorServiceFiles
    PUBLIC
        Qt6::Core
        Qt6::Qml
    PRIVATE
        # Also an app that has only a D-Bus name opens documents.
        Qt6::DBus
        PhosphorDesktopLaunch
        PhosphorNameOrder
        PhosphorFsLoader::PhosphorFsLoader
        # Writes the archives of FileActions::pack().
        LibArchive::LibArchive
)

set_target_properties(PhosphorServiceFiles PROPERTIES
    VERSION ${PHOSPHORSERVICEFILES_VERSION}
    SOVERSION 0
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    UNITY_BUILD OFF
)

# ═══════════════════════════════════════════════════════════════════════════════
# Install
# ═══════════════════════════════════════════════════════════════════════════════

phosphor_install_targets(TARGETS PhosphorServiceFiles EXPORT PhosphorServiceFilesTargets)

phosphor_install_devel(FILES ${phosphorservicefiles_public_HDRS}
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceFiles
)
phosphor_install_devel(FILES ${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFiles/phosphorservicefiles_export.h
    DESTINATION ${KDE_INSTALL_INCLUDEDIR}/PhosphorServiceFiles
)

phosphor_install_devel(EXPORT PhosphorServiceFilesTargets
    FILE PhosphorServiceFilesTargets.cmake
    NAMESPACE PhosphorServiceFiles::
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceFiles
)

include(CMakePackageConfigHelpers)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PhosphorServiceFilesConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFilesConfig.cmake"
    INSTALL_DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceFiles
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFilesConfigVersion.cmake"
    VERSION ${PHOSPHORSERVICEFILES_VERSION}
    COMPATIBILITY SameMajorVersion
)
phosphor_install_devel(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFilesConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PhosphorServiceFilesConfigVersion.cmake"
    DESTINATION ${KDE_INSTALL_LIBDIR}/cmake/PhosphorServiceFiles
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tests
# ═══════════════════════════════════════════════════════════════════════════════

if(CMAKE_PROJECT_NAME STREQUAL "PhosphorServiceFiles" OR PHOSPHOR_SHELL_LIBS_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
