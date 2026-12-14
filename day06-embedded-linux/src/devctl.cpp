#include "unique_fd.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

using namespace embedded_demo;

namespace {

void print_usage(const char* prog) {
    std::printf(
        "Usage: %s [--sock /tmp/day06_devmgr.sock] [--cmd STATUS|PING]\n",
        prog);
}

}  // namespace

int main(int argc, char** argv) {
    std::string sock_path = "/tmp/day06_devmgr.sock";
    std::string cmd = "STATUS";

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--sock" && i + 1 < argc) {
            sock_path = argv[++i];
        } else if (arg == "--cmd" && i + 1 < argc) {
            cmd = argv[++i];
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    struct sockaddr_un addr {};
    if (sock_path.size() >= sizeof(addr.sun_path)) {
        std::fprintf(stderr, "[DEVCTL] sock path too long: %s\n", sock_path.c_str());
        return 1;
    }

    UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!fd) {
        std::perror("[DEVCTL] socket(AF_UNIX) failed");
        return 1;
    }

    struct timeval tv {};
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    ::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, sock_path.c_str(), sock_path.size() + 1);
    if (::connect(fd.get(), reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "[DEVCTL] connect(%s) failed: %s\n",
                     sock_path.c_str(), std::strerror(errno));
        return 1;
    }

    const std::string req = cmd + "\n";
    if (::write(fd.get(), req.data(), req.size()) < 0) {
        std::perror("[DEVCTL] write failed");
        return 1;
    }

    std::string resp;
    char buf[512];
    for (;;) {
        const ssize_t n = ::read(fd.get(), buf, sizeof(buf));
        if (n > 0) {
            resp.append(buf, static_cast<size_t>(n));
            if (resp.find('\n') != std::string::npos) break;
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) continue;
            std::perror("[DEVCTL] read failed");
            return 1;
        }
    }

    std::printf("%s", resp.c_str());
    if (!resp.empty() && resp.back() != '\n') {
        std::printf("\n");
    }
    return (resp.rfind("OK ", 0) == 0 || resp.rfind("PONG", 0) == 0) ? 0 : 2;
}
