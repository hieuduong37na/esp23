#pragma once
// Ham tien ich cho trang cai dat (kiem thu duoc tren may tinh)
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace waze_hud::web {

// Lay gia tri cua khoa trong chuoi dang "a=1&b=xin%20chao" (giai ma %XX va '+')
inline bool getParam(const char *body, const char *key, char *out, size_t size) {
    const size_t klen = std::strlen(key);
    const char *p = body;
    while (*p) {
        if (!std::strncmp(p, key, klen) && p[klen] == '=') {
            p += klen + 1;
            size_t i = 0;
            while (*p && *p != '&' && i + 1 < size) {
                if (*p == '+') { out[i++] = ' '; ++p; }
                else if (*p == '%' && std::isxdigit(static_cast<unsigned char>(p[1])) &&
                         std::isxdigit(static_cast<unsigned char>(p[2]))) {
                    const char hex[3] = {p[1], p[2], 0};
                    out[i++] = static_cast<char>(std::strtol(hex, nullptr, 16));
                    p += 3;
                } else out[i++] = *p++;
            }
            out[i] = 0;
            return true;
        }
        while (*p && *p != '&') ++p;
        if (*p == '&') ++p;
    }
    return false;
}

// Them chuoi vao JSON, thoat dau " \ va ky tu dieu khien. Tra ve so ky tu da ghi.
inline size_t jsonAppend(char *dst, size_t cap, size_t pos, const char *src) {
    for (; *src && pos + 7 < cap; ++src) {
        const unsigned char c = static_cast<unsigned char>(*src);
        if (c == '"' || c == '\\') { dst[pos++] = '\\'; dst[pos++] = static_cast<char>(c); }
        else if (c < 0x20) pos += std::snprintf(dst + pos, cap - pos, "\\u%04x", c);
        else dst[pos++] = static_cast<char>(c);
    }
    dst[pos] = 0;
    return pos;
}

// Ma hoa base64 cho dang nhap HTTP Basic. Tra ve false neu bo dem qua nho.
inline bool base64(const char *src, char *out, size_t cap) {
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const size_t len = std::strlen(src);
    if ((len + 2) / 3 * 4 + 1 > cap) return false;
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        unsigned v = static_cast<unsigned char>(src[i]) << 16;
        if (i + 1 < len) v |= static_cast<unsigned char>(src[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<unsigned char>(src[i + 2]);
        out[o++] = kTable[(v >> 18) & 63];
        out[o++] = kTable[(v >> 12) & 63];
        out[o++] = i + 1 < len ? kTable[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < len ? kTable[v & 63] : '=';
    }
    out[o] = 0;
    return true;
}

}  // namespace waze_hud::web
