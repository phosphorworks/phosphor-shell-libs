# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# The compile definitions that the sources of this repository need. The
# CMakeLists.txt of each library includes this file before its first target.
# Thus a library compiles the same in each program that adds it, also when the
# program adds only the folder of that library or has no KDECompilerSettings.
#
# The definitions reach the folder of the library and the folders below it.
# The targets of the program that links the library do not get them.
#
# QT_USE_QSTRINGBUILDER: some plus operators exist only with it, such as the
# one for a QStringView and a char16_t. KDECompilerSettings sets it too. The
# other Qt definitions of KDECompilerSettings only forbid code, so the sources
# compile without them.

add_compile_definitions(QT_USE_QSTRINGBUILDER)
