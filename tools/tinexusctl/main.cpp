// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <string>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstdlib>

int main(int argc, char** argv) {
    std::string cmd = "status";
    if (argc > 1) {
        cmd = argv[1];
        for (int i = 2; i < argc; ++i) {
            cmd += " ";
            cmd += argv[i];
        }
    }

    uid_t uid = getuid();
    std::string socket_path = "/run/user/" + std::to_string(uid) + "/tinexus/runtime.sock";

    int client_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (client_fd < 0) {
        std::cerr << "[-] Error creating socket\n";
        return 1;
    }

    struct sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (connect(client_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "[-] Failed to connect to tinexus-serviced at " << socket_path << "\n";
        std::cerr << "[-] Is tinexus-serviced running?\n";
        close(client_fd);
        return 1;
    }

    cmd += "\n";
    size_t sent = 0;
    while (sent < cmd.size()) {
        ssize_t n = write(client_fd, cmd.data() + sent, cmd.size() - sent);
        if (n <= 0) {
            std::cerr << "[-] Failed writing command to tinexus-serviced\n";
            close(client_fd);
            return 1;
        }
        sent += static_cast<size_t>(n);
    }

    char buffer[4096];
    ssize_t bytes = read(client_fd, buffer, sizeof(buffer) - 1);
    if (bytes > 0) {
        buffer[bytes] = '\0';
        std::cout << buffer;
    }

    close(client_fd);
    return 0;
}
