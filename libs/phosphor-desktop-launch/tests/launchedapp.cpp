// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The only app that the tests of the libraries start. It writes what it
// got into the file $APP_LINK_OUTPUT, as pairs of a key and a value that end
// with NUL, and does nothing else. With a "/" at the end, it is a folder, and
// each process writes a file of its own.

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <dirent.h>
#include <unistd.h>

int main(int argc, char** argv)
{
    const char* const output = std::getenv("APP_LINK_OUTPUT");
    if (!output) {
        return 1;
    }
    std::string path = output;
    if (path.ends_with('/')) {
        path += std::to_string(::getpid());
    }
    std::string text;
    const auto add = [&text](const char* key, const std::string& value) {
        text += std::string(key) + '\0' + value + '\0';
    };
    for (int i = 0; i < argc; ++i) {
        add("argument", argv[i]);
    }
    char buffer[PATH_MAX] = {};
    add("folder", ::getcwd(buffer, sizeof buffer) ? buffer : "");
    for (const char* name : {"XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID"}) {
        if (const char* const value = std::getenv(name)) {
            add(name, value);
        }
    }
    for (char** variable = environ; *variable; ++variable) {
        add("variable", *variable);
    }
    if (DIR* const listing = ::opendir("/proc/self/fd")) {
        while (const dirent* const item = ::readdir(listing)) {
            const int file = std::atoi(item->d_name);
            if (item->d_name[0] == '.' || file == ::dirfd(listing) || file == 1 || file == 2) {
                continue;
            }
            const std::string link = std::string("/proc/self/fd/") + item->d_name;
            const ssize_t length = ::readlink(link.c_str(), buffer, sizeof buffer);
            add(file == 0 ? "stdin" : "file", std::string(buffer, length < 0 ? 0 : size_t(length)));
        }
        ::closedir(listing);
    }

    const std::string temporary = path + ".new";
    std::FILE* const file = std::fopen(temporary.c_str(), "we");
    if (!file) {
        return 1;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && ok && std::rename(temporary.c_str(), path.c_str()) == 0 ? 0 : 1;
}
