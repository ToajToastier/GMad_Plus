#include "gmad_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <system_error>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_GIF
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

namespace fs = std::filesystem;

namespace gmad {
std::string toUtf8(const fs::path& p) {
#if defined(__cpp_char8_t)
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

fs::path fromUtf8(const std::string& s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(s.begin(), s.end()));
#else
    return fs::u8path(s);
#endif
}

static std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

static uint32_t crc32(const uint8_t* d, size_t n) {
    static const std::vector<uint32_t> table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

class File {
public:
    File(const fs::path& p, bool write) {
#ifdef _WIN32
        f_ = _wfopen(p.c_str(), write ? L"wb" : L"rb");
#else
        f_ = std::fopen(p.c_str(), write ? "wb" : "rb");
#endif
        if (!f_) throw Error("Cannot " + std::string(write ? "write " : "open ") + toUtf8(p));
    }
    ~File() {
        if (f_) std::fclose(f_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    FILE* get() const { return f_; }

private:
    FILE* f_ = nullptr;
};

static const char* kTruncated = "The file ends unexpectedly (damaged or incomplete addon).";

static void readExact(FILE* f, void* dst, size_t n) {
    if (n && std::fread(dst, 1, n, f) != n) throw Error(kTruncated);
}

static void skipBytes(FILE* f, int64_t n) {
#ifdef _WIN32
    _fseeki64(f, n, SEEK_CUR);
#else
    fseeko(f, (off_t)n, SEEK_CUR);
#endif
}

static uint8_t rdU8(FILE* f) {
    uint8_t v;
    readExact(f, &v, 1);
    return v;
}
static uint32_t rdU32(FILE* f) {
    uint8_t b[4];
    readExact(f, b, 4);
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
static uint64_t rdU64(FILE* f) {
    uint64_t lo = rdU32(f);
    uint64_t hi = rdU32(f);
    return lo | (hi << 32);
}
static std::string rdCStr(FILE* f) {
    std::string s;
    int c;
    while ((c = std::fgetc(f)) != EOF) {
        if (c == 0) return s;
        s.push_back((char)c);
    }
    throw Error(kTruncated);
}

static Info readHeader(FILE* f) {
    char magic[4];
    if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "GMAD", 4) != 0)
        throw Error("This is not an addon (.gma) file.");
    Info info;
    info.version = rdU8(f);
    info.steamid = rdU64(f);
    info.timestamp = rdU64(f);
    if (info.version > 1) {
        while (!rdCStr(f).empty()) {
        }
    }
    info.title = rdCStr(f);
    info.description = rdCStr(f);
    info.author = rdCStr(f);
    info.addonVersion = (int32_t)rdU32(f);
    for (;;) {
        uint32_t num = rdU32(f);
        if (num == 0) break;
        Entry e;
        e.path = rdCStr(f);
        e.size = (int64_t)rdU64(f);
        e.crc = rdU32(f);
        if (e.size < 0) throw Error("Invalid file size in the addon's file table.");
        info.entries.push_back(std::move(e));
    }
    return info;
}

Info readInfo(const fs::path& gma) {
    File in(gma, false);
    return readHeader(in.get());
}

static std::vector<std::string> safeParts(const std::string& path) {
    std::vector<std::string> parts;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty() && cur != ".") parts.push_back(cur);
        cur.clear();
    };
    for (char c : path) {
        if (c == '/' || c == '\\') flush();
        else cur.push_back(c);
    }
    flush();
    if (parts.empty()) return {};
    for (auto& p : parts) {
        if (p == ".." || p.find(':') != std::string::npos) return {};
        for (auto& c : p)
            if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*' || (unsigned char)c < 32) c = '_';
    }
    return parts;
}

static std::string extOf(const std::string& name) {
    auto dot = name.rfind('.');
    return dot == std::string::npos ? std::string() : lower(name.substr(dot));
}

enum class Cat { Sounds, Images, Other };

static Cat categoryOf(const std::string& name) {
    static const std::set<std::string> snd = {".wav", ".mp3", ".ogg"};
    static const std::set<std::string> img = {".vtf", ".png", ".tga", ".bmp", ".jpg",
                                              ".jpeg", ".dds", ".webp", ".gif"};
    std::string e = extOf(name);
    if (snd.count(e)) return Cat::Sounds;
    if (img.count(e)) return Cat::Images;
    return Cat::Other;
}

static bool convertible(const std::string& e) {
    return e == ".vtf" || e == ".tga" || e == ".bmp" || e == ".jpg" || e == ".jpeg" || e == ".gif" ||
           e == ".dds";
}

namespace {
struct Image {
    int w = 0, h = 0, comp = 0;
    std::vector<uint8_t> px;
};

void rgb565(uint16_t v, uint8_t* o) {
    int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    o[0] = uint8_t((r << 3) | (r >> 2));
    o[1] = uint8_t((g << 2) | (g >> 4));
    o[2] = uint8_t((b << 3) | (b >> 2));
}

std::vector<uint8_t> decodeDxt(int kind, int w, int h, const uint8_t* s) {
    std::vector<uint8_t> out((size_t)w * h * 4);
    int bw = (w + 3) / 4, bh = (h + 3) / 4;
    size_t bs = kind == 1 ? 8 : 16;
    for (int by = 0; by < bh; ++by) {
        for (int bx = 0; bx < bw; ++bx) {
            const uint8_t* b = s + ((size_t)by * bw + bx) * bs;
            uint8_t alpha[16];
            std::memset(alpha, 255, sizeof(alpha));
            const uint8_t* cb = b;
            if (kind == 3) {
                for (int i = 0; i < 16; ++i) {
                    uint8_t byte = b[i / 2];
                    alpha[i] = uint8_t((i & 1) ? (byte >> 4) * 17 : (byte & 15) * 17);
                }
                cb = b + 8;
            } else if (kind == 5) {
                int a0 = b[0], a1 = b[1];
                uint64_t bits = 0;
                for (int i = 0; i < 6; ++i) bits |= (uint64_t)b[2 + i] << (8 * i);
                uint8_t pal[8];
                pal[0] = (uint8_t)a0;
                pal[1] = (uint8_t)a1;
                if (a0 > a1) {
                    for (int i = 1; i <= 6; ++i) pal[1 + i] = uint8_t(((7 - i) * a0 + i * a1) / 7);
                } else {
                    for (int i = 1; i <= 4; ++i) pal[1 + i] = uint8_t(((5 - i) * a0 + i * a1) / 5);
                    pal[6] = 0;
                    pal[7] = 255;
                }
                for (int i = 0; i < 16; ++i) alpha[i] = pal[(bits >> (3 * i)) & 7];
                cb = b + 8;
            }
            uint16_t c0 = uint16_t(cb[0] | cb[1] << 8), c1 = uint16_t(cb[2] | cb[3] << 8);
            uint32_t idx = (uint32_t)cb[4] | (uint32_t)cb[5] << 8 | (uint32_t)cb[6] << 16 | (uint32_t)cb[7] << 24;
            uint8_t col[4][4];
            rgb565(c0, col[0]);
            rgb565(c1, col[1]);
            bool four = (kind != 1) || c0 > c1;
            for (int k = 0; k < 3; ++k) {
                if (four) {
                    col[2][k] = uint8_t((2 * col[0][k] + col[1][k]) / 3);
                    col[3][k] = uint8_t((col[0][k] + 2 * col[1][k]) / 3);
                } else {
                    col[2][k] = uint8_t((col[0][k] + col[1][k]) / 2);
                    col[3][k] = 0;
                }
            }
            col[0][3] = col[1][3] = col[2][3] = 255;
            col[3][3] = four ? 255 : 0;
            for (int py = 0; py < 4; ++py) {
                for (int px = 0; px < 4; ++px) {
                    int x = bx * 4 + px, y = by * 4 + py;
                    if (x >= w || y >= h) continue;
                    int i = py * 4 + px;
                    int ci = (idx >> (2 * i)) & 3;
                    uint8_t* o = &out[((size_t)y * w + x) * 4];
                    o[0] = col[ci][0];
                    o[1] = col[ci][1];
                    o[2] = col[ci][2];
                    o[3] = (kind == 1) ? col[ci][3] : alpha[i];
                }
            }
        }
    }
    return out;
}

int vtfBytesPerPixel(int fmt) {
    switch (fmt) {
        case 0: case 1: case 11: case 12: case 16: case 23: case 26: return 4;
        case 2: case 3: case 9: case 10: return 3;
        case 4: case 6: case 17: case 18: case 19: case 21: case 22: return 2;
        case 5: case 7: case 8: return 1;
        case 24: case 25: return 8;
        default: return 0;
    }
}

int64_t vtfImageSize(int fmt, int w, int h) {
    w = std::max(1, w);
    h = std::max(1, h);
    if (fmt == 13 || fmt == 20) return (int64_t)((w + 3) / 4) * ((h + 3) / 4) * 8;
    if (fmt == 14 || fmt == 15) return (int64_t)((w + 3) / 4) * ((h + 3) / 4) * 16;
    int bpp = vtfBytesPerPixel(fmt);
    if (!bpp) throw Error("unknown VTF pixel format " + std::to_string(fmt));
    return (int64_t)w * h * bpp;
}

const char* vtfFormatName(int fmt) {
    switch (fmt) {
        case 4: return "RGB565";
        case 7: return "P8";
        case 9: return "RGB888_BLUESCREEN";
        case 10: return "BGR888_BLUESCREEN";
        case 17: return "BGR565";
        case 18: return "BGRX5551";
        case 19: return "BGRA4444";
        case 21: return "BGRA5551";
        case 22: return "UV88";
        case 23: return "UVWQ8888";
        case 24: return "RGBA16161616F";
        case 25: return "RGBA16161616";
        case 26: return "UVLX8888";
        default: return nullptr;
    }
}

void dropAlpha(Image& img) {
    std::vector<uint8_t> rgb((size_t)img.w * img.h * 3);
    for (size_t i = 0, n = (size_t)img.w * img.h; i < n; ++i) {
        rgb[i * 3] = img.px[i * 4];
        rgb[i * 3 + 1] = img.px[i * 4 + 1];
        rgb[i * 3 + 2] = img.px[i * 4 + 2];
    }
    img.px.swap(rgb);
    img.comp = 3;
}

float halfToFloat(uint16_t h) {
    uint32_t sign = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    float v;
    if (e == 0) v = std::ldexp((float)m, -24);
    else if (e == 31) v = m ? 0.0f : 65504.0f;
    else v = std::ldexp((float)(m | 1024), (int)e - 25);
    return sign ? -v : v;
}
uint8_t s5(int x) { return uint8_t((x << 3) | (x >> 2)); }
uint8_t s6(int x) { return uint8_t((x << 2) | (x >> 4)); }
uint8_t toByte(float v) { return uint8_t(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f); }

Image vtfToImage(const std::vector<uint8_t>& d) {
    if (d.size() < 65 || std::memcmp(d.data(), "VTF\0", 4) != 0) throw Error("not a valid VTF texture");
    auto u16 = [&](size_t o) { return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8; };
    auto u32 = [&](size_t o) {
        return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8 | (uint32_t)d[o + 2] << 16 | (uint32_t)d[o + 3] << 24;
    };
    uint32_t major = u32(4), minor = u32(8), headerSize = u32(12);
    uint64_t version = (uint64_t)major * 100 + minor;
    int width = (int)u16(16), height = (int)u16(18);
    uint32_t flags = u32(20);
    int frames = (int)u16(24);
    uint32_t firstFrame = u16(26);
    int fmt = (int)u32(52);
    int mipCount = d[56];
    int lowFmt = (int)u32(57);
    int lowW = d[61], lowH = d[62];
    if (width == 0 || height == 0) throw Error("texture has no size");

    bool supported = fmt >= 0 && fmt <= 26 && fmt != 7;
    if (!supported) {
        const char* name = vtfFormatName(fmt);
        throw Error("unsupported VTF pixel format " + (name ? std::string(name) : std::to_string(fmt)));
    }

    frames = std::max(frames, 1);
    mipCount = std::max(mipCount, 1);
    int depth = version >= 702 ? std::max<int>((int)u16(63), 1) : 1;
    int faces = 1;
    if (flags & 0x4000) faces = (version < 705 && firstFrame != 0xFFFF) ? 7 : 6;

    uint64_t hiOff = 0;
    if (version >= 703) {
        uint32_t numRes = d.size() >= 72 ? u32(68) : 0;
        bool found = false;
        for (uint32_t r = 0; r < std::min<uint32_t>(numRes, 32); ++r) {
            size_t o = 80 + (size_t)r * 8;
            if (o + 8 > d.size()) break;
            if (d[o] == 0x30 && d[o + 1] == 0 && d[o + 2] == 0) {
                hiOff = u32(o + 4);
                found = true;
            }
        }
        if (!found) throw Error("texture has no image data");
    } else {
        int64_t lowSize = 0;
        if (lowFmt >= 0 && lowW && lowH) lowSize = vtfImageSize(lowFmt, lowW, lowH);
        hiOff = (uint64_t)headerSize + (uint64_t)lowSize;
    }

    uint64_t skip = 0;
    for (int m = mipCount - 1; m >= 1; --m)
        skip += (uint64_t)vtfImageSize(fmt, width >> m, height >> m) * frames * faces * std::max(1, depth >> m);
    uint64_t start = hiOff + skip;
    uint64_t size = (uint64_t)vtfImageSize(fmt, width, height);
    if (start + size > d.size()) throw Error("texture data is truncated");
    const uint8_t* s = d.data() + start;

    Image img;
    img.w = width;
    img.h = height;
    size_t n = (size_t)width * height;
    auto rgba = [&](int ri, int gi, int bi, int ai) {
        img.comp = 4;
        img.px.resize(n * 4);
        for (size_t i = 0; i < n; ++i) {
            img.px[i * 4] = s[i * 4 + ri];
            img.px[i * 4 + 1] = s[i * 4 + gi];
            img.px[i * 4 + 2] = s[i * 4 + bi];
            img.px[i * 4 + 3] = s[i * 4 + ai];
        }
    };
    auto rgb = [&](int ri, int gi, int bi, int stride) {
        img.comp = 3;
        img.px.resize(n * 3);
        for (size_t i = 0; i < n; ++i) {
            img.px[i * 3] = s[i * stride + ri];
            img.px[i * 3 + 1] = s[i * stride + gi];
            img.px[i * 3 + 2] = s[i * stride + bi];
        }
    };
    switch (fmt) {
        case 0: rgba(0, 1, 2, 3); break;
        case 1: rgba(3, 2, 1, 0); break;
        case 11: rgba(1, 2, 3, 0); break;
        case 12: rgba(2, 1, 0, 3); break;
        case 2: rgb(0, 1, 2, 3); break;
        case 3: rgb(2, 1, 0, 3); break;
        case 16: rgb(2, 1, 0, 4); break;
        case 5:
            img.comp = 1;
            img.px.assign(s, s + n);
            break;
        case 6:
            img.comp = 2;
            img.px.assign(s, s + n * 2);
            break;
        case 8:
            img.comp = 4;
            img.px.resize(n * 4);
            for (size_t i = 0; i < n; ++i) {
                img.px[i * 4] = img.px[i * 4 + 1] = img.px[i * 4 + 2] = 255;
                img.px[i * 4 + 3] = s[i];
            }
            break;
        case 9:
        case 10: {
            img.comp = 4;
            img.px.resize(n * 4);
            for (size_t i = 0; i < n; ++i) {
                uint8_t r = s[i * 3 + (fmt == 9 ? 0 : 2)], g = s[i * 3 + 1], b = s[i * 3 + (fmt == 9 ? 2 : 0)];
                img.px[i * 4] = r;
                img.px[i * 4 + 1] = g;
                img.px[i * 4 + 2] = b;
                img.px[i * 4 + 3] = (r == 0 && g == 0 && b == 255) ? 0 : 255;
            }
            break;
        }
        case 4: case 17: case 18: case 19: case 21: {
            img.comp = (fmt == 19 || fmt == 21) ? 4 : 3;
            img.px.resize(n * img.comp);
            for (size_t i = 0; i < n; ++i) {
                int v = s[i * 2] | (s[i * 2 + 1] << 8);
                uint8_t* o = &img.px[i * img.comp];
                if (fmt == 4) {
                    o[0] = s5(v & 31); o[1] = s6((v >> 5) & 63); o[2] = s5((v >> 11) & 31);
                } else if (fmt == 17) {
                    o[0] = s5((v >> 11) & 31); o[1] = s6((v >> 5) & 63); o[2] = s5(v & 31);
                } else if (fmt == 18) {
                    o[0] = s5((v >> 10) & 31); o[1] = s5((v >> 5) & 31); o[2] = s5(v & 31);
                } else if (fmt == 21) {
                    o[0] = s5((v >> 10) & 31); o[1] = s5((v >> 5) & 31); o[2] = s5(v & 31);
                    o[3] = (v & 0x8000) ? 255 : 0;
                } else {
                    o[0] = uint8_t(((v >> 8) & 15) * 17); o[1] = uint8_t(((v >> 4) & 15) * 17);
                    o[2] = uint8_t((v & 15) * 17); o[3] = uint8_t(((v >> 12) & 15) * 17);
                }
            }
            break;
        }
        case 22:
            img.comp = 3;
            img.px.resize(n * 3);
            for (size_t i = 0; i < n; ++i) {
                img.px[i * 3] = s[i * 2] ^ 0x80;
                img.px[i * 3 + 1] = s[i * 2 + 1] ^ 0x80;
                img.px[i * 3 + 2] = 255;
            }
            break;
        case 23: case 26:
            img.comp = 3;
            img.px.resize(n * 3);
            for (size_t i = 0; i < n; ++i) {
                img.px[i * 3] = s[i * 4] ^ 0x80;
                img.px[i * 3 + 1] = s[i * 4 + 1] ^ 0x80;
                img.px[i * 3 + 2] = fmt == 23 ? (s[i * 4 + 2] ^ 0x80) : s[i * 4 + 2];
            }
            break;
        case 25:
            img.comp = 4;
            img.px.resize(n * 4);
            for (size_t i = 0; i < n * 4; ++i) img.px[i] = s[i * 2 + 1];
            break;
        case 24: {
            img.comp = 4;
            img.px.resize(n * 4);
            std::vector<float> f(n * 4);
            float mx = 0;
            for (size_t i = 0; i < n * 4; ++i) {
                f[i] = halfToFloat(uint16_t(s[i * 2] | (s[i * 2 + 1] << 8)));
                if (i % 4 < 3) mx = std::max(mx, f[i]);
            }
            for (size_t i = 0; i < n * 4; ++i) {
                float v = std::max(0.0f, f[i]);
                if (i % 4 == 3) { img.px[i] = toByte(v); continue; }
                v = mx > 1.0f ? v / (1.0f + v) : std::min(v, 1.0f);
                img.px[i] = toByte(std::pow(v, 1.0f / 2.2f));
            }
            break;
        }
        default: {
            int kind = (fmt == 13 || fmt == 20) ? 1 : (fmt == 14 ? 3 : 5);
            img.comp = 4;
            img.px = decodeDxt(kind, width, height, s);
        }
    }

    if (img.comp == 4 && fmt != 8 && fmt != 9 && fmt != 10 && (fmt == 13 || !(flags & 0x3000))) dropAlpha(img);
    return img;
}

Image ddsToImage(const std::vector<uint8_t>& d) {
    if (d.size() < 128 || std::memcmp(d.data(), "DDS ", 4) != 0) throw Error("not a valid DDS file");
    auto u32 = [&](size_t o) {
        return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8 | (uint32_t)d[o + 2] << 16 | (uint32_t)d[o + 3] << 24;
    };
    int h = (int)u32(12), w = (int)u32(16);
    uint32_t pfFlags = u32(80), fourcc = u32(84), bits = u32(88);
    uint32_t masks[4] = {u32(92), u32(96), u32(100), u32(104)};
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768) throw Error("bad DDS size");
    Image img;
    img.w = w;
    img.h = h;
    const uint8_t* s = d.data() + 128;
    size_t avail = d.size() - 128;
    if (pfFlags & 4) {
        int kind = fourcc == 0x31545844u ? 1 : fourcc == 0x33545844u ? 3 : fourcc == 0x35545844u ? 5 : 0;
        if (!kind) throw Error("unsupported DDS compression (only DXT1, DXT3 and DXT5)");
        size_t need = (size_t)((w + 3) / 4) * ((h + 3) / 4) * (kind == 1 ? 8 : 16);
        if (avail < need) throw Error("DDS data is truncated");
        img.comp = 4;
        img.px = decodeDxt(kind, w, h, s);
    } else if ((pfFlags & 0x40) && (bits == 16 || bits == 24 || bits == 32)) {
        size_t bpp = bits / 8;
        if (avail < (size_t)w * h * bpp) throw Error("DDS data is truncated");
        bool hasAlpha = (pfFlags & 1) && masks[3];
        img.comp = hasAlpha ? 4 : 3;
        img.px.resize((size_t)w * h * img.comp);
        int shift[4], maxv[4];
        for (int c = 0; c < 4; ++c) {
            shift[c] = 0;
            maxv[c] = 0;
            if (!masks[c]) continue;
            while (!((masks[c] >> shift[c]) & 1)) ++shift[c];
            maxv[c] = (int)(masks[c] >> shift[c]);
        }
        for (size_t i = 0; i < (size_t)w * h; ++i) {
            uint32_t v = 0;
            for (size_t b = 0; b < bpp; ++b) v |= (uint32_t)s[i * bpp + b] << (8 * b);
            for (int c = 0; c < img.comp; ++c)
                img.px[i * img.comp + c] =
                    maxv[c] ? uint8_t(((v & masks[c]) >> shift[c]) * 255 / maxv[c]) : 0;
        }
    } else {
        throw Error("unsupported DDS pixel format");
    }

    if (img.comp == 4) {
        bool opaque = true;
        for (size_t i = 3; i < img.px.size(); i += 4)
            if (img.px[i] != 255) { opaque = false; break; }
        if (opaque) dropAlpha(img);
    }
    return img;
}

void pngSink(void* ctx, void* data, int size) {
    auto* v = static_cast<std::vector<uint8_t>*>(ctx);
    const uint8_t* p = static_cast<const uint8_t*>(data);
    v->insert(v->end(), p, p + size);
}
}

bool convertToPng(const std::vector<uint8_t>& data, const std::string& ext,
                  std::vector<uint8_t>& png, std::string& err) {
    try {
        Image img;
        if (ext == ".vtf") {
            img = vtfToImage(data);
        } else if (ext == ".dds") {
            img = ddsToImage(data);
        } else {
            int w = 0, h = 0, c = 0;
            unsigned char* p = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &c, 0);
            if (!p) {
                const char* why = stbi_failure_reason();
                err = why ? why : "unreadable image";
                return false;
            }
            img.w = w;
            img.h = h;
            img.comp = c;
            img.px.assign(p, p + (size_t)w * h * c);
            stbi_image_free(p);
        }
        png.clear();
        if (!stbi_write_png_to_func(pngSink, &png, img.w, img.h, img.comp, img.px.data(), img.w * img.comp)) {
            err = "could not encode PNG";
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        err = ex.what();
        return false;
    }
}

static fs::path uniquePath(const fs::path& base, std::vector<std::string> rel, std::set<std::string>& used) {
    auto key = [&] {
        std::string k;
        for (auto& r : rel) k += lower(r) + "/";
        return k;
    };
    std::string name = rel.back();
    auto dot = name.rfind('.');
    std::string stem = dot == std::string::npos ? name : name.substr(0, dot);
    std::string ext = dot == std::string::npos ? "" : name.substr(dot);
    int n = 1;
    while (used.count(key())) rel.back() = stem + "_" + std::to_string(++n) + ext;
    used.insert(key());
    fs::path p = base;
    for (auto& r : rel) p /= fromUtf8(r);
    return p;
}

static void writeFile(const fs::path& p, const void* data, size_t n) {
    fs::create_directories(p.parent_path());
    File f(p, true);
    if (n && std::fwrite(data, 1, n, f.get()) != n) throw Error("Cannot write " + toUtf8(p));
}

Stats extractGma(const fs::path& gmaPath, const fs::path& outDir, const Options& opts, const LogFn& log,
                 const ProgressFn& progress, const std::atomic<bool>* cancel) {
    Stats st;
    File in(gmaPath, false);
    FILE* f = in.get();
    Info info = readHeader(f);
    size_t total = info.entries.size();
    if (total == 0) throw Error("The addon doesn't have any files.");
    log((info.title.empty() ? toUtf8(gmaPath.filename()) : info.title) + "  (" + std::to_string(total) + " files)");

    fs::create_directories(outDir);
    std::set<std::string> used;
    int convFail = 0;
    const int kMaxFailLines = 25;

    for (size_t i = 0; i < total; ++i) {
        if (cancel && cancel->load()) throw Cancelled{};
        if (progress) progress(i, total);
        const Entry& e = info.entries[i];

        Cat cat = categoryOf(e.path);
        bool want = (cat == Cat::Sounds && opts.sounds) || (cat == Cat::Images && opts.images) ||
                    (cat == Cat::Other && opts.other);
        std::vector<std::string> parts = safeParts(e.path);
        if (!want) {
            skipBytes(f, e.size);
            ++st.skipped;
            continue;
        }
        if (parts.empty()) {
            skipBytes(f, e.size);
            log("  Skipped unsafe path: " + e.path);
            ++st.warnings;
            continue;
        }
        if ((uint64_t)e.size > 0x7FFFFFFFull) throw Error("A file inside the addon is too large: " + e.path);

        std::vector<uint8_t> data((size_t)e.size);
        readExact(f, data.data(), data.size());
        if (crc32(data.data(), data.size()) != e.crc) {
            log("  Warning: checksum mismatch for " + e.path);
            ++st.warnings;
        }

        std::vector<std::string> rel = parts;
        if (opts.flatten) {
            const char* folder = cat == Cat::Sounds ? "sounds" : (cat == Cat::Images ? "images" : "other");
            rel = {folder, parts.back()};
        }
        std::string ext = extOf(rel.back());

        if (opts.convertPng && convertible(ext)) {
            std::vector<uint8_t> png;
            std::string err;
            if (convertToPng(data, ext, png, err)) {
                auto pngRel = rel;
                std::string& nm = pngRel.back();
                nm = nm.substr(0, nm.rfind('.')) + ".png";
                fs::path dst = uniquePath(outDir, pngRel, used);
                writeFile(dst, png.data(), png.size());
                ++st.converted;
                if (opts.keepOriginals) {
                    writeFile(uniquePath(outDir, rel, used), data.data(), data.size());
                    ++st.extracted;
                }
                continue;
            }
            ++convFail;
            if (convFail <= kMaxFailLines)
                log("  Could not convert " + e.path + ": " + err + " (keeping the original)");
            ++st.warnings;
        }
        writeFile(uniquePath(outDir, rel, used), data.data(), data.size());
        ++st.extracted;
    }

    if (convFail > kMaxFailLines)
        log("  ... and " + std::to_string(convFail - kMaxFailLines) + " more images could not be converted");

    if (!opts.flatten && opts.other) {
        std::string txt = "Title: " + info.title + "\nAuthor: " + info.author +
                          "\nAddon version: " + std::to_string(info.addonVersion) +
                          "\nGMA version: " + std::to_string(info.version) +
                          "\nSteam ID: " + std::to_string(info.steamid) +
                          "\nTimestamp: " + std::to_string(info.timestamp) +
                          "\n\nDescription:\n" + info.description + "\n";
        writeFile(outDir / "_addon_info.txt", txt.data(), txt.size());
    }

    if (progress) progress(total, total);
    log("Done: " + std::to_string(st.extracted) + " extracted, " + std::to_string(st.converted) +
        " converted to PNG, " + std::to_string(st.skipped) + " skipped, " + std::to_string(st.warnings) +
        " warnings");
    return st;
}

static std::vector<uint8_t> readWhole(const fs::path& p) {
    File f(p, false);
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f.get())) > 0) data.insert(data.end(), buf, buf + n);
    return data;
}

static fs::path uniqueFsPath(fs::path p, std::set<std::string>& used) {
    fs::path stem = p.stem(), ext = p.extension(), dir = p.parent_path();
    int n = 1;
    while (used.count(lower(toUtf8(p)))) p = dir / (stem.native() + fromUtf8("_" + std::to_string(++n)).native() + ext.native());
    used.insert(lower(toUtf8(p)));
    return p;
}

Stats processInput(const fs::path& in, const fs::path& outParent, const Options& opts, const LogFn& log,
                   const ProgressFn& progress, const std::atomic<bool>* cancel) {
    std::error_code ec;

    if (fs::is_directory(in, ec)) {
        Stats st;
        fs::path name = in.filename();
        if (name.empty()) name = in.parent_path().filename();
        if (name.empty()) name = "images";
        fs::path outDir = outParent / name;
        std::vector<fs::path> list;
        fs::recursive_directory_iterator it(in, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (it->is_regular_file(e2) && convertible(extOf(toUtf8(it->path().filename())))) list.push_back(it->path());
        }
        if (list.empty()) {
            log("No convertible images (.vtf .tga .bmp .jpg .gif .dds) found in " + toUtf8(in));
            return st;
        }
        log(toUtf8(name) + "  (" + std::to_string(list.size()) + " images)");
        std::set<std::string> used;
        int fail = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            if (cancel && cancel->load()) throw Cancelled{};
            if (progress) progress(i, list.size());
            const fs::path& f = list[i];
            fs::path rel = fs::relative(f, in, ec);
            if (ec || rel.empty()) rel = f.filename();
            fs::path dst = outDir / rel;
            dst.replace_extension(".png");
            std::string err;
            try {
                std::vector<uint8_t> data = readWhole(f), png;
                if (convertToPng(data, extOf(toUtf8(f.filename())), png, err)) {
                    dst = uniqueFsPath(dst, used);
                    fs::create_directories(dst.parent_path());
                    writeFile(dst, png.data(), png.size());
                    ++st.converted;
                    continue;
                }
            } catch (const std::exception& ex) {
                err = ex.what();
            }
            if (++fail <= 25) log("  Could not convert " + toUtf8(rel) + ": " + err);
            ++st.warnings;
        }
        if (fail > 25) log("  ... and " + std::to_string(fail - 25) + " more images could not be converted");
        if (progress) progress(list.size(), list.size());
        log("Done: " + std::to_string(st.converted) + " converted to PNG, " + std::to_string(st.warnings) +
            " could not be converted");
        return st;
    }

    std::string ext = extOf(toUtf8(in.filename()));
    if (convertible(ext)) {
        Stats st;
        std::vector<uint8_t> data = readWhole(in), png;
        std::string err;
        if (!convertToPng(data, ext, png, err))
            throw Error("Could not convert " + toUtf8(in.filename()) + ": " + err);
        fs::path dst = outParent / in.stem();
        dst += ".png";
        fs::create_directories(outParent);
        writeFile(dst, png.data(), png.size());
        log("Converted " + toUtf8(in.filename()) + " -> " + toUtf8(dst));
        st.converted = 1;
        if (progress) progress(1, 1);
        return st;
    }

    std::string stem = toUtf8(in.stem());
    if (stem.empty()) stem = "addon";
    return extractGma(in, outParent / fromUtf8(stem), opts, log, progress, cancel);
}

static const char* kHelp =
    "GMad+ - Garry's Mod addon (.gma) extractor\n"
    "\n"
    "Usage: gmadplus_cli <input> [more inputs ...] [options]\n"
    "\n"
    "  <input> can be an addon (.gma), a single image (.vtf .tga .bmp .jpg .gif .dds)\n"
    "  or a folder of images. Images are converted to PNG.\n"
    "\n"
    "  -o, --out <folder>   output folder; each addon goes into <folder>/<addon name>\n"
    "                       (default: next to the input)\n"
    "  --only <list>        what to extract: sounds,images,other  (default: all three)\n"
    "  --no-png             do not convert images to PNG\n"
    "  --keep-originals     keep the original image files next to the PNGs\n"
    "  --flatten            flat sounds/images/other folders instead of the addon's folder tree\n"
    "  --list               list the files inside the addon and exit\n"
    "  -h, --help           show this help\n";

int runCli(const std::vector<std::string>& args, const LogFn& out) {
    Options opts;
    std::vector<std::string> files;
    std::string outArg;
    bool list = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto need = [&](std::string& dst) {
            if (i + 1 >= args.size()) {
                out("Missing value after " + a);
                return false;
            }
            dst = args[++i];
            return true;
        };
        if (a == "-h" || a == "--help") {
            out(kHelp);
            return 0;
        } else if (a == "-o" || a == "--out") {
            if (!need(outArg)) return 2;
        } else if (a == "--only") {
            std::string v;
            if (!need(v)) return 2;
            opts.sounds = opts.images = opts.other = false;
            size_t pos = 0;
            while (pos <= v.size()) {
                size_t comma = v.find(',', pos);
                std::string tok = lower(v.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
                if (tok == "sounds") opts.sounds = true;
                else if (tok == "images") opts.images = true;
                else if (tok == "other") opts.other = true;
                else if (!tok.empty()) {
                    out("--only must be a comma list of: sounds, images, other");
                    return 2;
                }
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
            if (!opts.sounds && !opts.images && !opts.other) {
                out("--only must be a comma list of: sounds, images, other");
                return 2;
            }
        } else if (a == "--no-png") {
            opts.convertPng = false;
        } else if (a == "--keep-originals") {
            opts.keepOriginals = true;
        } else if (a == "--flatten") {
            opts.flatten = true;
        } else if (a == "--list") {
            list = true;
        } else if (!a.empty() && a[0] == '-') {
            out("Unknown option: " + a);
            return 2;
        } else {
            files.push_back(a);
        }
    }
    if (files.empty()) {
        out(kHelp);
        return 2;
    }

    int code = 0;
    for (const auto& file : files) {
        fs::path p = fromUtf8(file);
        try {
            if (list) {
                Info info = readInfo(p);
                out(toUtf8(p.filename()) + " - " + info.title + " by " + info.author);
                for (const auto& e : info.entries) out("  " + e.path + "   (" + std::to_string(e.size) + " bytes)");
                continue;
            }
            fs::path parent = outArg.empty() ? fs::absolute(p).parent_path() : fromUtf8(outArg);
            processInput(p, parent, opts, out);
        } catch (const std::exception& ex) {
            out("Error in " + file + ": " + ex.what());
            code = 1;
        }
    }
    return code;
}
}
