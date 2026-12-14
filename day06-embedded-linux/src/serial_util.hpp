#pragma once

#include <cstdio>
#include <termios.h>

namespace embedded_demo {

inline bool baud_to_speed(int baud, speed_t& out) noexcept {
    switch (baud) {
        case 9600:   out = B9600;   return true;
        case 19200:  out = B19200;  return true;
        case 38400:  out = B38400;  return true;
        case 57600:  out = B57600;  return true;
        case 115200: out = B115200; return true;
        case 230400: out = B230400; return true;
        case 460800: out = B460800; return true;
        case 921600: out = B921600; return true;
        default:     return false;
    }
}

// 统一配置 Raw 8N1 串口参数（适用于 PTY 与真实 USB-TTL 物理串口如 /dev/ttyUSB0）
inline bool configure_raw_tty(int fd, int baud, const char* tag) noexcept {
    speed_t speed = B115200;
    if (!baud_to_speed(baud, speed)) {
        std::fprintf(stderr, "[%s] Unsupported baud rate: %d (use 9600/19200/38400/57600/115200/230400/460800/921600)\n",
                     tag, baud);
        return false;
    }
    struct termios tio {};
    if (::tcgetattr(fd, &tio) != 0) {
        std::perror(tag);
        return false;
    }
    ::cfmakeraw(&tio);
    ::cfsetspeed(&tio, speed);
    tio.c_cflag &= ~static_cast<tcflag_t>(PARENB | CSTOPB | CSIZE | CRTSCTS);
    tio.c_cflag |= static_cast<tcflag_t>(CS8 | CLOCAL | CREAD);
    // 关键：在 O_NONBLOCK 下必须保持 VMIN=1, VTIME=0，避免 Linux n_tty 读空时返回 0 误判 EOF
    tio.c_cc[VMIN] = 1;
    tio.c_cc[VTIME] = 0;
    if (::tcsetattr(fd, TCSANOW, &tio) != 0) {
        std::perror(tag);
        return false;
    }
    ::tcflush(fd, TCIOFLUSH);
    return true;
}

}  // namespace embedded_demo
