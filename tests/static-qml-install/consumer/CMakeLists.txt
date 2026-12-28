# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# A program outside the tree that uses the STATIC QML modules of an installed
# phosphor-shell-libs. ../RunInstallTest.cmake configures it against a DESTDIR.

cmake_minimum_required(VERSION 3.23)
project(PhosphorShellStaticQmlConsumer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
# Some modules link Qt's private modules (WaylandClientPrivate through
# PhosphorShell), which warns about it.
set(QT_NO_PRIVATE_MODULE_WARNING ON)

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Qml Quick)

# Each package that has a STATIC QML module, and the module's target name.
set(_packages
    PhosphorTheme:PhosphorThemeQml
    PhosphorPopout:PhosphorPopoutQml
    PhosphorShell:PhosphorShellQml
    PhosphorShellWidgets:PhosphorShellWidgetsQml
    PhosphorShellNotifications:PhosphorShellNotificationsQml
    PhosphorShellControlCenter:PhosphorShellControlCenterQml
    PhosphorShellLauncher:PhosphorShellLauncherQml
    PhosphorShellBar:PhosphorShellBarQml
    PhosphorShellPower:PhosphorShellPowerQml
    PhosphorShellDashboard:PhosphorShellDashboardQml
    PhosphorShellPicker:PhosphorShellPickerQml
    PhosphorShellPolkit:PhosphorShellPolkitQml
    PhosphorShellLock:PhosphorShellLockQml
    PhosphorShellDesktop:PhosphorShellDesktopQml
)
set(_modules)
set(_plugins)
set(_import_paths)
foreach(_entry IN LISTS _packages)
    string(REPLACE ":" ";" _entry "${_entry}")
    list(GET _entry 0 _package)
    list(GET _entry 1 _target)
    find_package(${_package} CONFIG REQUIRED)
    # The packages must come from the installed tree under test.
    cmake_path(IS_PREFIX PHOSPHOR_EXPECTED_PREFIX "${${_package}_DIR}" NORMALIZE _from_prefix)
    if(NOT _from_prefix)
        message(FATAL_ERROR "${_package} came from ${${_package}_DIR}, not from ${PHOSPHOR_EXPECTED_PREFIX}")
    endif()
    list(APPEND _modules ${_package}::${_target})
    list(APPEND _plugins ${_target}plugin)
    list(APPEND _import_paths "${${_package}_STATIC_QML_IMPORT_PATH}")
endforeach()
# org.phosphor.animation (phosphor-libs) and Phosphor.Design (phosphor-components)
# live in the static QML import directory of their installed packages.
if(NOT PhosphorDesign_STATIC_QML_IMPORT_PATH)
    message(FATAL_ERROR "PhosphorDesign_STATIC_QML_IMPORT_PATH is empty")
endif()
list(APPEND _import_paths
    "${PhosphorAnimation_STATIC_QML_IMPORT_PATH}"
    "${PhosphorDesign_STATIC_QML_IMPORT_PATH}"
)
list(REMOVE_DUPLICATES _import_paths)

# The Phosphor.Service.* modules that the QML of the surfaces imports. A shell
# registers them at run time (registerQmlTypes() of each library), and so does
# main.cpp. PhosphorServiceIdle is a library of phosphor-libs.
set(_services
    PhosphorServiceBluetooth PhosphorServiceBrightness PhosphorServiceClipboard PhosphorServiceFiles
    PhosphorServiceIconTheme PhosphorServiceIdle PhosphorServiceLock PhosphorServiceMpris PhosphorServiceNetwork
    PhosphorServiceNightLight PhosphorServiceNotifications PhosphorServicePipeWire PhosphorServicePolkit
    PhosphorServiceSession PhosphorServiceSni PhosphorServiceUPower PhosphorShellFilePicker)
set(_service_targets PhosphorShell::PhosphorShell)
foreach(_service IN LISTS _services)
    find_package(${_service} CONFIG REQUIRED)
    list(APPEND _service_targets ${_service}::${_service})
endforeach()

# Links each module and its plugin by name, as an app does.
add_executable(static_qml_direct_link main.cpp)
target_link_libraries(static_qml_direct_link PRIVATE Qt6::Quick ${_modules} ${_plugins} ${_service_targets})

# Links the modules only. qt_import_qml_plugins() finds the imports of
# main.qml, reads the installed qmldir of each module and links its plugin.
add_executable(static_qml_import_scan main.cpp)
target_link_libraries(static_qml_import_scan PRIVATE Qt6::Quick ${_modules} ${_service_targets})
set_target_properties(static_qml_import_scan PROPERTIES QT_QML_IMPORT_PATH "${_import_paths}")
qt_import_qml_plugins(static_qml_import_scan)

# Links no module: it loads the SHARED plugin of Phosphor.Theme at run time.
add_executable(shared_theme_plugin sharedtheme.cpp)
target_link_libraries(shared_theme_plugin PRIVATE Qt6::Quick)
target_compile_definitions(shared_theme_plugin PRIVATE
    "THEME_TYPES_QML=\"${CMAKE_CURRENT_SOURCE_DIR}/ThemeTypes.qml\""
)

foreach(_program static_qml_direct_link static_qml_import_scan)
    target_compile_definitions(${_program} PRIVATE
        "MAIN_QML=\"${CMAKE_CURRENT_SOURCE_DIR}/main.qml\""
    )
endforeach()
