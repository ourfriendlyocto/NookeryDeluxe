/* pc_cf_convert.cpp - the museum's City Folk floors, from the player's own disc. See pc_cf_convert.hpp.
 *
 * How the files on the disc are laid out, and what is made of them, was worked out by BwahFox for ac-plus
 * (https://github.com/BwahFox/ac-plus, pc/tools). This is those Python programs in C++, so that the game can do it by
 * itself on every system. The files that come out are the same. */
#include "pc_cf_convert.hpp"

#include <SDL3/SDL_iostream.h>
#include <nod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace acgc::cityfolk {
namespace {

using Bytes = std::vector<std::uint8_t>;

struct ConvertError : std::runtime_error {
    ConvertError(Result r, const std::string& what) : std::runtime_error(what), result(r) {}
    Result result;
};

[[noreturn]] void damaged(const std::string& what) {
    throw ConvertError(Result::Damaged, what);
}

constexpr double Pi = 3.14159265358979323846;

/* ---- reading: everything on both discs is big-endian, and nothing on them is trusted to be in range ---- */

class View {
public:
    View() = default;
    explicit View(const Bytes& b) : mData(b.data()), mSize(b.size()) {}
    View(const std::uint8_t* data, std::size_t size) : mData(data), mSize(size) {}

    std::size_t size() const { return mSize; }

    std::uint8_t u8(std::int64_t o) const { return *at(o, 1); }
    std::int8_t s8(std::int64_t o) const { return static_cast<std::int8_t>(u8(o)); }
    std::uint16_t u16(std::int64_t o) const {
        const auto* p = at(o, 2);
        return static_cast<std::uint16_t>(p[0] << 8 | p[1]);
    }
    std::int16_t s16(std::int64_t o) const { return static_cast<std::int16_t>(u16(o)); }
    std::uint32_t u32(std::int64_t o) const {
        const auto* p = at(o, 4);
        return static_cast<std::uint32_t>(p[0]) << 24 | static_cast<std::uint32_t>(p[1]) << 16 |
               static_cast<std::uint32_t>(p[2]) << 8 | p[3];
    }
    std::int32_t s32(std::int64_t o) const { return static_cast<std::int32_t>(u32(o)); }
    float f32(std::int64_t o) const {
        const std::uint32_t v = u32(o);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string str(std::int64_t o) const {
        std::string s;
        while (const char c = static_cast<char>(u8(o++))) {
            s.push_back(c);
        }
        return s;
    }
    std::string str(std::int64_t o, std::size_t n) const {
        const auto* p = at(o, n);
        return { reinterpret_cast<const char*>(p), n };
    }
    bool is(std::int64_t o, const char* magic) const {
        const std::size_t n = std::strlen(magic);
        return o >= 0 && static_cast<std::size_t>(o) + n <= mSize && std::memcmp(mData + o, magic, n) == 0;
    }
    View sub(std::int64_t o, std::size_t n) const { return { at(o, n), n }; }
    View from(std::int64_t o) const { return { at(o, 0), mSize - static_cast<std::size_t>(o) }; }

private:
    const std::uint8_t* at(std::int64_t o, std::size_t n) const {
        if (o < 0 || static_cast<std::uint64_t>(o) + n > mSize) {
            damaged("a file on the disc ends too early");
        }
        return mData + o;
    }

    const std::uint8_t* mData = nullptr;
    std::size_t mSize = 0;
};

/* ---- discs ---- */

std::int64_t stream_read(void* user, std::uint64_t offset, void* out, std::size_t len) {
    auto* io = static_cast<SDL_IOStream*>(user);
    if (SDL_SeekIO(io, static_cast<Sint64>(offset), SDL_IO_SEEK_SET) < 0) {
        return -1;
    }
    std::size_t done = 0;
    while (done < len) {
        const std::size_t n = SDL_ReadIO(io, static_cast<std::uint8_t*>(out) + done, len - done);
        if (n == 0) {
            break;
        }
        done += n;
    }
    return static_cast<std::int64_t>(done);
}

std::int64_t stream_size(void* user) {
    return SDL_GetIOSize(static_cast<SDL_IOStream*>(user));
}

void stream_close(void* user) {
    SDL_CloseIO(static_cast<SDL_IOStream*>(user));
}

class Disc {
public:
    Disc(const std::string& path, Result failure) : mFailure(failure) {
        SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
        if (io == nullptr) {
            throw ConvertError(failure, SDL_GetError());
        }
        const NodDiscStream stream{ io, &stream_read, &stream_size, &stream_close };
        const NodDiscOptions options{};
        if (nod_disc_open_stream(&stream, &options, &mDisc) != NOD_RESULT_OK || mDisc == nullptr) {
            throw ConvertError(failure, "not a disc image");
        }
        NodDiscHeader header{};
        if (nod_disc_header(mDisc, &header) == NOD_RESULT_OK) {
            mId.assign(header.game_id, sizeof(header.game_id));
        }
    }
    ~Disc() {
        if (mPartition != nullptr) {
            nod_free(mPartition);
        }
        if (mDisc != nullptr) {
            nod_free(mDisc);
        }
    }
    Disc(const Disc&) = delete;
    Disc& operator=(const Disc&) = delete;

    const std::string& id() const { return mId; }

    Bytes read(const char* path) {
        if (mPartition == nullptr &&
            (nod_disc_open_partition_kind(mDisc, NOD_PARTITION_KIND_DATA, nullptr, &mPartition) != NOD_RESULT_OK ||
             mPartition == nullptr)) {
            throw ConvertError(mFailure, "no game data on the disc");
        }
        NodNodeKind kind{};
        std::uint32_t length = 0;
        const std::uint32_t index = nod_partition_find_file(mPartition, path, &kind, &length);
        if (index == NOD_FST_STOP || kind != NOD_NODE_KIND_FILE) {
            damaged(std::string("not on the disc: ") + path);
        }
        NodHandle* file = nullptr;
        if (nod_partition_open_file(mPartition, index, &file) != NOD_RESULT_OK || file == nullptr) {
            damaged(std::string("cannot open ") + path);
        }
        Bytes out(length);
        std::size_t done = 0;
        while (done < out.size()) {
            const std::int64_t n = nod_read(file, out.data() + done, out.size() - done);
            if (n <= 0) {
                break;
            }
            done += static_cast<std::size_t>(n);
        }
        nod_free(file);
        if (done != out.size()) {
            damaged(std::string("cannot read ") + path);
        }
        return out;
    }

private:
    Result mFailure;
    NodHandle* mDisc = nullptr;
    NodHandle* mPartition = nullptr;
    std::string mId;
};

Bytes yaz0(Bytes src) {
    const View v(src);
    if (!v.is(0, "Yaz0")) {
        return src;
    }
    const std::uint32_t size = v.u32(4);
    if (size > 64u * 1024 * 1024) {
        damaged("a packed file is too large");
    }
    Bytes dst;
    dst.reserve(size);
    std::int64_t s = 16;
    while (dst.size() < size) {
        const int code = v.u8(s++);
        for (int bit = 0; bit < 8 && dst.size() < size; bit++) {
            if (code & (0x80 >> bit)) {
                dst.push_back(v.u8(s++));
                continue;
            }
            const int b1 = v.u8(s), b2 = v.u8(s + 1);
            s += 2;
            const std::size_t back = static_cast<std::size_t>((b1 & 15) << 8 | b2) + 1;
            int n = b1 >> 4;
            n = n == 0 ? v.u8(s++) + 0x12 : n + 2;
            if (back > dst.size()) {
                damaged("a packed file is broken");
            }
            for (; n > 0; n--) {
                dst.push_back(dst[dst.size() - back]);
            }
        }
    }
    dst.resize(size);
    return dst;
}

/* ---- writing: little-endian ---- */

class Writer {
public:
    void raw(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        mData.insert(mData.end(), b, b + n);
    }
    void u8(int v) { mData.push_back(static_cast<std::uint8_t>(v)); }
    void u16(int v) {
        u8(v & 0xFF);
        u8(v >> 8 & 0xFF);
    }
    void u32(std::uint32_t v) {
        u16(static_cast<int>(v & 0xFFFF));
        u16(static_cast<int>(v >> 16));
    }
    void f32(double d) {
        const float f = static_cast<float>(d);
        std::uint32_t v;
        std::memcpy(&v, &f, 4);
        u32(v);
    }
    void name(const std::string& s, std::size_t n) {
        std::string t = s.substr(0, n - 1);
        t.resize(n, '\0');
        raw(t.data(), n);
    }
    void magic(const char* s) { raw(s, 4); }

    void save(const std::filesystem::path& path) const {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(mData.data()), static_cast<std::streamsize>(mData.size()));
        f.close();
        if (!f) {
            throw ConvertError(Result::CannotWrite, path.filename().string());
        }
    }

private:
    Bytes mData;
};

/* ---- .brres: a folder of models, pictures, palettes and animations ---- */

/* Names with where they are, in the order they are in the file */
class Group {
public:
    void add(std::string name, std::int64_t offset) { mList.emplace_back(std::move(name), offset); }
    std::int64_t find(const std::string& name) const {
        for (const auto& e : mList) {
            if (e.first == name) {
                return e.second;
            }
        }
        return -1;
    }
    std::int64_t get(const std::string& name) const {
        const std::int64_t o = find(name);
        if (o < 0) {
            damaged("missing in a file on the disc: " + name);
        }
        return o;
    }
    std::size_t size() const { return mList.size(); }
    bool empty() const { return mList.empty(); }
    const std::pair<std::string, std::int64_t>& operator[](std::size_t i) const {
        if (i >= mList.size()) {
            damaged("a file on the disc is broken");
        }
        return mList[i];
    }
    auto begin() const { return mList.begin(); }
    auto end() const { return mList.end(); }

private:
    std::vector<std::pair<std::string, std::int64_t>> mList;
};

Group read_group(const View& b, std::int64_t go) {
    Group out;
    const std::uint32_t n = b.u32(go + 4);
    for (std::uint32_t i = 1; i <= n; i++) {
        const std::int64_t e = go + 8 + 16 * static_cast<std::int64_t>(i);
        const std::int64_t name = go + b.s32(e + 8);
        out.add(b.str(name, b.u32(name - 4)), go + b.s32(e + 12));
    }
    return out;
}

struct Brres {
    explicit Brres(Bytes data) : bytes(std::move(data)), b(bytes) {
        if (!b.is(0, "bres")) {
            damaged("not a BRRES file");
        }
        mRoot = read_group(b, b.u16(0xC) + 8);
    }
    /* b looks into bytes, which stays where it is when this is moved */
    Brres(Brres&&) = default;
    Brres(const Brres&) = delete;
    Group folder(const char* name) const {
        const std::int64_t o = mRoot.find(name);
        return o < 0 ? Group{} : read_group(b, o);
    }
    Group models() const { return folder("3DModels(NW4R)"); }
    Group textures() const { return folder("Textures(NW4R)"); }
    Group palettes() const { return folder("Palettes(NW4R)"); }
    Group animations() const { return folder("AnmChr(NW4R)"); }

    Bytes bytes;
    View b;

private:
    Group mRoot;
};

Group model_section(const View& b, std::int64_t mo, int i) {
    const std::int32_t off = b.s32(mo + 0x10 + 4 * i);
    return off != 0 ? read_group(b, mo + off) : Group{};
}

/* ---- pictures ---- */

struct Color {
    int r = 0, g = 0, b = 0, a = 0;
    bool operator==(const Color&) const = default;
};

Color rgb565(int v) {
    return { (v >> 11 & 31) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31, 255 };
}

Color rgb5a3(int v) {
    if (v & 0x8000) {
        return { (v >> 10 & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v & 31) * 255 / 31, 255 };
    }
    return { (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12 & 7) * 255 / 7 };
}

using Palette = std::vector<Color>;

Palette read_palette(const View& b, std::int64_t off) {
    const std::uint32_t fmt = b.u32(off + 0x18);
    const int n = b.u16(off + 0x1C);
    const std::int64_t data = off + b.u32(off + 0x10);
    Palette out;
    for (int i = 0; i < n; i++) {
        const int v = b.u16(data + 2 * i);
        if (fmt == 0) {
            out.push_back({ v & 255, v & 255, v & 255, v >> 8 });
        } else {
            out.push_back(fmt == 1 ? rgb565(v) : rgb5a3(v));
        }
    }
    return out;
}

struct Image {
    int w = 0, h = 0;
    Bytes px; /* RGBA */

    void set(int x, int y, const Color& c) {
        if (x < w && y < h) {
            auto* p = &px[(static_cast<std::size_t>(y) * w + x) * 4];
            p[0] = static_cast<std::uint8_t>(c.r);
            p[1] = static_cast<std::uint8_t>(c.g);
            p[2] = static_cast<std::uint8_t>(c.b);
            p[3] = static_cast<std::uint8_t>(c.a);
        }
    }
    Color get(int x, int y) const {
        const auto* p = &px[(static_cast<std::size_t>(y) * w + x) * 4];
        return { p[0], p[1], p[2], p[3] };
    }
    bool see_through() const {
        for (std::size_t i = 3; i < px.size(); i += 4) {
            if (px[i] < 255) {
                return true;
            }
        }
        return false;
    }
};

/* FALSE for a kind of picture that none of these files need */
bool read_texture(const View& b, std::int64_t off, const Palette* pal, Image& out) {
    const std::uint32_t fmt = b.u32(off + 0x20);
    const std::int64_t data = off + b.u32(off + 0x10);
    out.w = b.u16(off + 0x1C);
    out.h = b.u16(off + 0x1E);
    if (out.w > 1024 || out.h > 1024) {
        damaged("a picture is too large");
    }
    out.px.assign(static_cast<std::size_t>(out.w) * out.h * 4, 0);

    if (fmt == 14) { /* CMPR */
        std::int64_t p = data;
        for (int by = 0; by < out.h; by += 8) {
            for (int bx = 0; bx < out.w; bx += 8) {
                for (int s = 0; s < 4; s++, p += 8) {
                    const int c0 = b.u16(p), c1 = b.u16(p + 2);
                    const std::uint32_t bits = b.u32(p + 4);
                    const Color a = rgb565(c0), c = rgb565(c1);
                    std::array<Color, 4> cols{ a, c };
                    if (c0 > c1) {
                        cols[2] = { (2 * a.r + c.r) / 3, (2 * a.g + c.g) / 3, (2 * a.b + c.b) / 3, 255 };
                        cols[3] = { (a.r + 2 * c.r) / 3, (a.g + 2 * c.g) / 3, (a.b + 2 * c.b) / 3, 255 };
                    } else {
                        cols[2] = { (a.r + c.r) / 2, (a.g + c.g) / 2, (a.b + c.b) / 2, 255 };
                        cols[3] = {};
                    }
                    for (int i = 0; i < 16; i++) {
                        out.set(bx + (s & 1) * 4 + i % 4, by + (s >> 1) * 4 + i / 4, cols[bits >> (30 - 2 * i) & 3]);
                    }
                }
            }
        }
        return true;
    }

    int bw, bh, bpp;
    switch (fmt) {
        case 0: case 8: bw = 8, bh = 8, bpp = 4; break;
        case 1: case 2: case 9: bw = 8, bh = 4, bpp = 8; break;
        case 3: case 4: case 5: case 10: bw = 4, bh = 4, bpp = 16; break;
        default: return false;
    }
    if (fmt >= 8 && pal == nullptr) {
        return false;
    }
    std::int64_t p = data * 8;
    for (int by = 0; by < out.h; by += bh) {
        for (int bx = 0; bx < out.w; bx += bw) {
            for (int y = by; y < by + bh; y++) {
                for (int x = bx; x < bx + bw; x++) {
                    const std::int64_t i = p / 8;
                    int v = bpp == 16 ? b.u16(i) : b.u8(i);
                    if (bpp == 4) {
                        v = p % 8 == 0 ? v >> 4 : v & 15;
                    }
                    p += bpp;
                    Color c;
                    switch (fmt) {
                        case 0: c = { v * 17, v * 17, v * 17, 255 }; break;
                        case 1: c = { v, v, v, 255 }; break;
                        case 2: c = { (v & 15) * 17, (v & 15) * 17, (v & 15) * 17, (v >> 4) * 17 }; break;
                        case 3: c = { v & 255, v & 255, v & 255, v >> 8 }; break;
                        case 4: c = rgb565(v); break;
                        case 5: c = rgb5a3(v); break;
                        default:
                            v &= 0x3FFF;
                            c = static_cast<std::size_t>(v) < pal->size() ? (*pal)[v] : Color{};
                            break;
                    }
                    out.set(x, y, c);
                }
            }
        }
    }
    return true;
}

void write_tga(const std::filesystem::path& path, const Image& im) {
    Writer w;
    w.u8(0), w.u8(0), w.u8(2);
    w.u16(0), w.u16(0), w.u8(0);
    w.u16(0), w.u16(0);
    w.u16(im.w), w.u16(im.h);
    w.u8(32), w.u8(0x28);
    for (std::size_t i = 0; i < im.px.size(); i += 4) {
        w.u8(im.px[i + 2]), w.u8(im.px[i + 1]), w.u8(im.px[i]), w.u8(im.px[i + 3]);
    }
    w.save(path);
}

/* ---- models ---- */

using Vec3 = std::array<double, 3>;
using Vec2 = std::array<double, 2>;

template <std::size_t N>
std::vector<std::array<double, N>> read_array(const View& b, std::int64_t ho) {
    const std::int64_t data = ho + b.s32(ho + 8);
    const std::uint32_t fmt = b.u32(ho + 0x18);
    const int div = b.u8(ho + 0x1C), stride = b.u8(ho + 0x1D), n = b.u16(ho + 0x1E);
    const double scale = fmt != 4 ? std::ldexp(1.0, -div) : 1.0;
    std::vector<std::array<double, N>> out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; i++) {
        for (std::size_t k = 0; k < N; k++) {
            const std::int64_t o = data + static_cast<std::int64_t>(i) * stride;
            const auto j = static_cast<std::int64_t>(k);
            double v = 0.0;
            switch (fmt) {
                case 0: v = b.u8(o + j); break;
                case 1: v = b.s8(o + j); break;
                case 2: v = b.u16(o + 2 * j); break;
                case 3: v = b.s16(o + 2 * j); break;
                case 4: v = b.f32(o + 4 * j); break;
                default: damaged("a model's numbers are of an unknown kind");
            }
            out[i][k] = v * scale;
        }
    }
    return out;
}

std::vector<Color> read_colors(const View& b, std::int64_t ho) {
    const std::int64_t data = ho + b.s32(ho + 8);
    const std::uint32_t fmt = b.u32(ho + 0x18);
    const int stride = b.u8(ho + 0x1C), n = b.u16(ho + 0x1E);
    std::vector<Color> out;
    for (int i = 0; i < n; i++) {
        const std::int64_t o = data + static_cast<std::int64_t>(i) * stride;
        switch (fmt) {
            case 0: out.push_back(rgb565(b.u16(o))); break;
            case 1: case 2: out.push_back({ b.u8(o), b.u8(o + 1), b.u8(o + 2), 255 }); break;
            case 3: {
                const int v = b.u16(o);
                out.push_back({ (v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17 });
                break;
            }
            case 4: {
                const int v = b.u8(o) << 16 | b.u8(o + 1) << 8 | b.u8(o + 2);
                out.push_back({ (v >> 18) * 255 / 63, (v >> 12 & 63) * 255 / 63, (v >> 6 & 63) * 255 / 63,
                                (v & 63) * 255 / 63 });
                break;
            }
            default: out.push_back({ b.u8(o), b.u8(o + 1), b.u8(o + 2), b.u8(o + 3) }); break;
        }
    }
    return out;
}

struct DrawItem {
    int material, object, translucent;
};

std::vector<DrawItem> draw_order(const View& b, std::int64_t mo, bool opaqueOnly = false) {
    const Group defs = model_section(b, mo, 0);
    std::vector<DrawItem> out;
    for (int xlu = 0; xlu < (opaqueOnly ? 1 : 2); xlu++) {
        std::int64_t p = defs.find(xlu ? "DrawXlu" : "DrawOpa");
        while (p >= 0) {
            const int op = b.u8(p);
            if (op == 1) {
                break;
            }
            if (op == 4) {
                out.push_back({ b.u16(p + 1), b.u16(p + 3), xlu });
                p += 8;
            } else if (op == 2 || op == 5 || op == 6) {
                p += 5;
            } else if (op == 3) {
                p += 4 + 6 * b.u8(p + 3);
            } else {
                damaged("a model's drawing order is broken");
            }
        }
    }
    return out;
}

struct Vertex {
    int matrix = -1; /* the bone's node, when the corner has its own */
    bool hasMatrix = false;
    int pos = -1, nrm = -1, clr = -1, uv = -1;
};

struct Object {
    int pos, nrm, clr, uv; /* which of the model's lists */
    int node;
    std::vector<std::array<Vertex, 3>> tris;
};

Object read_object(const View& b, std::int64_t oo) {
    const std::uint32_t lo = b.u32(oo + 0x0C), hi = b.u32(oo + 0x10);
    const std::int64_t prim = oo + 0x24 + b.s32(oo + 0x2C);
    const std::int64_t end = prim + b.u32(oo + 0x28);
    Object out{ b.s16(oo + 0x48), b.s16(oo + 0x4A), b.s16(oo + 0x4C), b.s16(oo + 0x50), b.s32(oo + 8), {} };
    std::map<int, int> slots;
    std::int64_t p = prim;

    auto index = [&](int type) {
        if (type == 2) {
            return static_cast<int>(b.u8(p++));
        }
        if (type != 3) {
            damaged("a model keeps its corners in an unknown way");
        }
        p += 2;
        return static_cast<int>(b.u16(p - 2));
    };

    while (p < end) {
        const int op = b.u8(p);
        if (op == 0) {
            p++;
            continue;
        }
        if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) { /* a bone into a slot */
            if (op == 0x20) {
                slots[(b.u16(p + 3) & 0xFFF) / 12] = b.u16(p + 1);
            }
            p += 5;
            continue;
        }
        const int kind = op & 0xF8;
        if (kind != 0x80 && kind != 0x90 && kind != 0x98 && kind != 0xA0 && kind != 0xA8 && kind != 0xB0 &&
            kind != 0xB8) {
            break;
        }
        const int n = b.u16(p + 1);
        p += 3;
        std::vector<Vertex> v(static_cast<std::size_t>(n));
        for (auto& c : v) {
            if (lo & 1) {
                const auto it = slots.find(b.u8(p++) / 3);
                c.matrix = it != slots.end() ? it->second : -1;
                c.hasMatrix = true;
            }
            for (int t = 0; t < 8; t++) {
                p += lo >> (1 + t) & 1;
            }
            const int types[4] = { static_cast<int>(lo >> 9 & 3), static_cast<int>(lo >> 11 & 3),
                                   static_cast<int>(lo >> 13 & 3), static_cast<int>(lo >> 15 & 3) };
            if (types[0]) c.pos = index(types[0]);
            if (types[1]) c.nrm = index(types[1]);
            if (types[2]) c.clr = index(types[2]);
            if (types[3]) index(types[3]);
            for (int t = 0; t < 8; t++) {
                if (const int type = hi >> (2 * t) & 3) {
                    const int i = index(type);
                    if (t == 0) {
                        c.uv = i;
                    }
                }
            }
        }
        if (kind == 0x90) {
            for (int i = 0; i + 2 < n; i += 3) out.tris.push_back({ v[i], v[i + 1], v[i + 2] });
        } else if (kind == 0x98) {
            for (int i = 0; i + 2 < n; i++) {
                if (i % 2 == 0) {
                    out.tris.push_back({ v[i], v[i + 1], v[i + 2] });
                } else {
                    out.tris.push_back({ v[i + 1], v[i], v[i + 2] });
                }
            }
        } else if (kind == 0xA0) {
            for (int i = 1; i + 1 < n; i++) out.tris.push_back({ v[0], v[i], v[i + 1] });
        } else if (kind == 0x80) {
            for (int i = 0; i + 3 < n; i += 4) {
                out.tris.push_back({ v[i], v[i + 1], v[i + 2] });
                out.tris.push_back({ v[i], v[i + 2], v[i + 3] });
            }
        }
    }
    return out;
}

template <typename T>
const T* element(const std::vector<std::vector<T>>& lists, int list, int i) {
    if (list < 0 || static_cast<std::size_t>(list) >= lists.size() || i < 0 ||
        static_cast<std::size_t>(i) >= lists[list].size()) {
        return nullptr;
    }
    return &lists[list][i];
}

struct ModelLists {
    ModelLists(const View& b, std::int64_t mo) : materials(model_section(b, mo, 8)), objects(model_section(b, mo, 10)) {
        for (const auto& e : model_section(b, mo, 2)) pos.push_back(read_array<3>(b, e.second));
        for (const auto& e : model_section(b, mo, 3)) nrm.push_back(read_array<3>(b, e.second));
        for (const auto& e : model_section(b, mo, 4)) clr.push_back(read_colors(b, e.second));
        for (const auto& e : model_section(b, mo, 5)) uv.push_back(read_array<2>(b, e.second));
    }
    Vec3 position(const Object& o, const Vertex& v) const {
        const auto* p = element(pos, o.pos, v.pos);
        if (p == nullptr) {
            damaged("a model has a corner that is nowhere");
        }
        return *p;
    }
    Vec3 normal(const Object& o, const Vertex& v) const {
        const auto* p = element(nrm, o.nrm, v.nrm);
        return p != nullptr ? *p : Vec3{ 0.0, 1.0, 0.0 };
    }
    Vec2 texture(const Object& o, const Vertex& v) const {
        const auto* p = element(uv, o.uv, v.uv);
        return p != nullptr ? *p : Vec2{};
    }

    Group materials, objects;
    std::vector<std::vector<Vec3>> pos, nrm;
    std::vector<std::vector<Color>> clr;
    std::vector<std::vector<Vec2>> uv;
};

int wrap_mode(std::uint32_t v) {
    return static_cast<int>(std::min<std::uint32_t>(v, 2));
}

struct NamedImage {
    std::string name;
    Image image;
};

void write_images(Writer& w, const std::vector<NamedImage>& images) {
    w.u32(static_cast<std::uint32_t>(images.size()));
    for (const auto& t : images) {
        w.name(t.name, 32);
        w.u16(t.image.w), w.u16(t.image.h);
        w.raw(t.image.px.data(), t.image.px.size());
    }
}

int image_index(const std::vector<NamedImage>& images, const std::string& name) {
    for (std::size_t i = 0; i < images.size(); i++) {
        if (images[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/* ---- rooms ---- */

struct RoomVertex {
    Vec3 pos, nrm;
    Vec2 uv;
    Color color;
};

struct RoomMesh {
    std::string name;
    int tex, translucent, cull, alphaTest, wrap;
    std::vector<RoomVertex> verts;
};

/* Is (x, z) under this triangle, and how high is it there */
bool covers(const std::array<Vec3, 3>& t, double x, double z, double& y) {
    const double d = (t[1][2] - t[2][2]) * (t[0][0] - t[2][0]) + (t[2][0] - t[1][0]) * (t[0][2] - t[2][2]);
    if (std::fabs(d) < 1e-6) {
        return false;
    }
    const double a = ((t[1][2] - t[2][2]) * (x - t[2][0]) + (t[2][0] - t[1][0]) * (z - t[2][2])) / d;
    const double b = ((t[2][2] - t[0][2]) * (x - t[2][0]) + (t[0][0] - t[2][0]) * (z - t[2][2])) / d;
    const double c = 1 - a - b;
    if (a < -1e-4 || b < -1e-4 || c < -1e-4) {
        return false;
    }
    y = a * t[0][1] + b * t[1][1] + c * t[2][1];
    return true;
}

/* Which of the 16 by 16 tiles can be walked on: at least half of it is floor, and furniture leaves enough of it free.
 * Something that starts far above the floor, such as a lamp, is not in the way. */
std::array<std::uint8_t, 256> walk_grid(const std::vector<RoomMesh>& meshes) {
    std::vector<std::array<Vec3, 3>> floor, solid;
    for (const auto& m : meshes) {
        if (m.translucent || m.name.find("shadow") != std::string::npos) {
            continue;
        }
        const bool wall = m.name.find("wall") != std::string::npos;
        for (std::size_t i = 0; i + 2 < m.verts.size(); i += 3) {
            const std::array<Vec3, 3> t{ m.verts[i].pos, m.verts[i + 1].pos, m.verts[i + 2].pos };
            const double hi = std::max({ t[0][1], t[1][1], t[2][1] }), lo = std::min({ t[0][1], t[1][1], t[2][1] });
            if (hi <= 3.0 && lo >= -3.0) {
                floor.push_back(t);
            } else if (hi > 10.0 && lo < 40.0 && !wall) {
                solid.push_back(t);
            }
        }
    }
    std::array<std::uint8_t, 256> grid{};
    for (int uz = 0; uz < 16; uz++) {
        for (int ux = 0; ux < 16; ux++) {
            int onFloor = 0, hit = 0;
            for (int s = 0; s < 16; s++) {
                const double x = ux * 40 + (s / 4 + 0.5) * 10, z = uz * 40 + (s % 4 + 0.5) * 10;
                double y;
                onFloor += std::any_of(floor.begin(), floor.end(), [&](const auto& t) { return covers(t, x, z, y); });
                hit += std::any_of(solid.begin(), solid.end(),
                                   [&](const auto& t) { return covers(t, x, z, y) && y > 10.0; });
            }
            grid[uz * 16 + ux] = onFloor >= 8 && hit < 0.35 * 16;
        }
    }
    return grid;
}

void write_room(const Brres& file, const char* model, const std::filesystem::path& path) {
    const View& b = file.b;
    const std::int64_t mo = file.models().get(model);
    if (b.u32(mo + 8) != 11) {
        damaged("a room is of an unknown version");
    }
    const ModelLists lists(b, mo);
    const Group palettes = file.palettes();

    std::vector<std::string> materialTexture(lists.materials.size());
    for (const auto& link : model_section(b, mo, 11)) {
        const std::uint32_t n = b.u32(link.second);
        for (std::uint32_t k = 0; k < n; k++) {
            const std::int64_t off = link.second + b.s32(link.second + 4 + 8 * static_cast<std::int64_t>(k));
            for (std::size_t i = 0; i < lists.materials.size(); i++) {
                if (lists.materials[i].second == off && materialTexture[i].empty()) {
                    materialTexture[i] = link.first;
                }
            }
        }
    }

    std::vector<NamedImage> images;
    for (const auto& t : file.textures()) {
        std::string shortName = t.first;
        for (std::size_t at; (at = shortName.find("tex_")) != std::string::npos;) {
            shortName.erase(at, 4);
        }
        std::int64_t po = palettes.find("pl_" + t.first);
        if (po < 0) {
            po = palettes.find("pl_" + shortName);
        }
        Palette pal;
        if (po >= 0) {
            pal = read_palette(b, po);
        }
        Image im;
        if (read_texture(b, t.second, po >= 0 ? &pal : nullptr, im)) {
            images.push_back({ t.first, std::move(im) });
        }
    }

    std::vector<RoomMesh> meshes;
    for (const auto& d : draw_order(b, mo)) {
        const auto& object = lists.objects[d.object];
        const auto& material = lists.materials[d.material];
        const Object o = read_object(b, object.second);
        RoomMesh m;
        m.name = material.first + "/" + object.first;
        m.translucent = d.translucent;
        m.cull = static_cast<int>(b.u32(material.second + 0x18));
        m.wrap = 1 | 1 << 2;
        if (b.u32(material.second + 0x2C) > 0) {
            const std::int64_t layer = material.second + b.s32(material.second + 0x30);
            m.wrap = wrap_mode(b.u32(layer + 0x18)) | wrap_mode(b.u32(layer + 0x1C)) << 2;
        }
        m.tex = image_index(images, materialTexture[d.material]);
        m.alphaTest = m.tex >= 0 && images[m.tex].image.see_through();
        for (const auto& t : o.tris) {
            for (const auto& v : t) {
                const auto* c = element(lists.clr, o.clr, v.clr);
                RoomVertex r{ lists.position(o, v), lists.normal(o, v), lists.texture(o, v),
                              c != nullptr ? *c : Color{ 255, 255, 255, 255 } };
                /* rooms are laid out on tiles of 32 there, and of 40 here */
                for (double& x : r.pos) {
                    x *= 40.0 / 32.0;
                }
                m.verts.push_back(r);
            }
        }
        meshes.push_back(std::move(m));
    }

    /* the floor into the middle of the block, on the edge of a tile */
    double x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
    for (const auto& m : meshes) {
        if (m.translucent || m.name.find("shadow") != std::string::npos) {
            continue;
        }
        for (const auto& v : m.verts) {
            if (std::fabs(v.pos[1]) <= 3.0) {
                x0 = std::min(x0, v.pos[0]), x1 = std::max(x1, v.pos[0]);
                z0 = std::min(z0, v.pos[2]), z1 = std::max(z1, v.pos[2]);
            }
        }
    }
    if (x0 <= x1) {
        const double dx = std::nearbyint((320 - (x0 + x1) / 2) / 40) * 40;
        const double dz = std::nearbyint((320 - (z0 + z1) / 2) / 40) * 40;
        for (auto& m : meshes) {
            for (auto& v : m.verts) {
                v.pos[0] += dx, v.pos[2] += dz;
            }
        }
    }

    Writer w;
    w.magic("CFRM"), w.u32(3);
    write_images(w, images);
    w.u32(static_cast<std::uint32_t>(meshes.size()));
    for (const auto& m : meshes) {
        w.name(m.name, 32);
        w.u32(static_cast<std::uint32_t>(m.tex));
        w.u8(m.translucent), w.u8(m.cull), w.u8(m.alphaTest), w.u8(m.wrap);
        w.u32(static_cast<std::uint32_t>(m.verts.size()));
        for (const auto& v : m.verts) {
            for (double x : v.pos) w.f32(x);
            for (double x : v.nrm) w.f32(x);
            for (double x : v.uv) w.f32(x);
            w.u8(v.color.r), w.u8(v.color.g), w.u8(v.color.b), w.u8(v.color.a);
        }
    }
    const auto grid = walk_grid(meshes);
    w.raw(grid.data(), grid.size());
    w.save(path);
}

/* ---- characters and what they hold ---- */

using Mat3 = std::array<std::array<double, 3>, 3>;
using Mat34 = std::array<std::array<double, 4>, 3>;

constexpr Mat34 Identity{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };

Mat34 read_mat34(const View& b, std::int64_t o) {
    Mat34 m;
    for (int i = 0; i < 12; i++) {
        m[i / 4][i % 4] = b.f32(o + 4 * i);
    }
    return m;
}

Vec3 moved_by(const Mat34& m, const Vec3& p) {
    Vec3 out;
    for (int r = 0; r < 3; r++) {
        out[r] = m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3];
    }
    return out;
}

Mat3 multiply(const Mat3& a, const Mat3& b) {
    Mat3 m{};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            for (int k = 0; k < 3; k++) {
                m[r][c] += a[r][k] * b[k][c];
            }
        }
    }
    return m;
}

Mat3 transpose(const Mat3& a) {
    Mat3 m;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            m[r][c] = a[c][r];
        }
    }
    return m;
}

Mat3 turn_of(const Mat34& a) {
    Mat3 m;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            m[r][c] = a[r][c];
        }
    }
    return m;
}

struct Bone {
    std::string name;
    int parent;
    Vec3 offset;
    Mat34 world;
    int node;
};

std::vector<Bone> read_bones(const View& b, std::int64_t mo) {
    const Group section = model_section(b, mo, 1);
    std::vector<Bone> bones;
    for (const auto& e : section) {
        Bone bone{ e.first, -1, {}, read_mat34(b, e.second + 0x70), static_cast<int>(b.u32(e.second + 0x10)) };
        if (const std::int32_t p = b.s32(e.second + 0x5C)) {
            for (std::size_t i = 0; i < bones.size(); i++) { /* parents come first */
                if (section[i].second == e.second + p) {
                    bone.parent = static_cast<int>(i);
                }
            }
        }
        for (int i = 0; i < 3; i++) {
            bone.offset[i] = b.f32(e.second + 0x38 + 4 * i);
        }
        bones.push_back(std::move(bone));
    }
    return bones;
}

/* A material's first picture, its palette and how it repeats */
struct Layer {
    std::string texture, palette;
    int wrapS = 1, wrapT = 1;
};

std::string before_dot(const std::string& s) {
    return s.substr(0, s.find('.'));
}

std::vector<Layer> read_layers(const View& b, const Group& materials) {
    std::vector<Layer> out;
    for (const auto& m : materials) {
        Layer l;
        if (b.u32(m.second + 0x2C) != 0) {
            const std::int64_t lo = m.second + b.s32(m.second + 0x30);
            l.texture = b.str(lo + b.s32(lo));
            if (const std::int32_t p = b.s32(lo + 4)) {
                l.palette = b.str(lo + p);
            }
            l.wrapS = wrap_mode(b.u32(lo + 0x18)), l.wrapT = wrap_mode(b.u32(lo + 0x1C));
        }
        out.push_back(std::move(l));
    }
    return out;
}

/* Each picture with its material's palette. The frames of the eyes, e.0 to e.7, share the one of the first. */
std::vector<NamedImage> read_character_images(const Brres& file, const std::vector<Layer>& layers) {
    const Group palettes = file.palettes();
    std::vector<NamedImage> out;
    for (const auto& t : file.textures()) {
        std::string name;
        for (const auto& l : layers) {
            if (!l.texture.empty() && before_dot(l.texture) == before_dot(t.first)) {
                name = l.palette;
            }
        }
        std::int64_t po = name.empty() ? -1 : palettes.find(name);
        if (po < 0 && !palettes.empty()) {
            po = palettes[0].second;
        }
        Palette pal;
        if (po >= 0) {
            pal = read_palette(file.b, po);
        }
        Image im;
        if (!read_texture(file.b, t.second, po >= 0 ? &pal : nullptr, im)) {
            damaged("a character's picture is of an unknown kind");
        }
        out.push_back({ t.first, std::move(im) });
    }
    return out;
}

void write_character(const Brres& file, const char* model, const char* leaveOut, const std::filesystem::path& path) {
    const View& b = file.b;
    const std::int64_t mo = file.models().get(model);
    const auto bones = read_bones(b, mo);
    const ModelLists lists(b, mo);
    const auto layers = read_layers(b, lists.materials);
    const auto images = read_character_images(file, layers);

    Writer w;
    w.magic("CFCH"), w.u32(1);
    w.u32(static_cast<std::uint32_t>(bones.size()));
    for (const auto& bone : bones) {
        Mat3 rest = turn_of(bone.world);
        if (bone.parent >= 0) {
            rest = multiply(transpose(turn_of(bones[bone.parent].world)), rest);
        }
        w.name(bone.name, 16);
        w.u32(static_cast<std::uint32_t>(bone.parent));
        for (double x : bone.offset) w.f32(x);
        for (const auto& row : rest) {
            for (double x : row) w.f32(x);
        }
    }
    write_images(w, images);

    std::vector<DrawItem> order;
    for (const auto& d : draw_order(b, mo)) {
        if (leaveOut == nullptr || lists.materials[d.material].first != leaveOut) {
            order.push_back(d);
        }
    }
    w.u32(static_cast<std::uint32_t>(order.size()));
    for (const auto& d : order) {
        const auto& object = lists.objects[d.object];
        const auto& material = lists.materials[d.material];
        const Layer& layer = layers[d.material];
        const Object o = read_object(b, object.second);
        const int tex = layer.texture.empty() ? -1 : image_index(images, layer.texture);
        w.name(material.first + "/" + object.first, 32);
        w.u32(static_cast<std::uint32_t>(tex));
        w.u8(d.translucent), w.u8(static_cast<int>(std::min<std::uint32_t>(b.u32(material.second + 0x18), 3)));
        w.u8(tex >= 0 && images[tex].image.see_through()), w.u8(layer.wrapS | layer.wrapT << 2);
        w.u32(static_cast<std::uint32_t>(o.tris.size() * 3));
        for (const auto& t : o.tris) {
            for (const auto& v : t) {
                const int node = v.hasMatrix ? v.matrix : o.node;
                int bone = 0;
                for (std::size_t i = 0; i < bones.size(); i++) {
                    if (bones[i].node == node) {
                        bone = static_cast<int>(i);
                    }
                }
                w.u32(static_cast<std::uint32_t>(bone));
                for (double x : lists.position(o, v)) w.f32(x);
                for (double x : lists.normal(o, v)) w.f32(x);
                for (double x : lists.texture(o, v)) w.f32(x);
            }
        }
    }
    w.save(path);
}

/* ---- animations ---- */

/* How one number moves over the frames */
struct Track {
    enum Kind { Constant, Keys, Frames } kind = Constant;
    double value = 0.0;
    std::vector<Vec3> keys; /* frame, value, how steep */
    std::vector<double> frames;

    double at(double f) const {
        if (kind == Constant) {
            return value;
        }
        if (kind == Frames) {
            const int i = static_cast<int>(std::floor(f));
            if (i < 0) {
                return frames.front();
            }
            if (static_cast<std::size_t>(i) + 1 >= frames.size()) {
                return frames.back();
            }
            const double a = f - i;
            return frames[i] * (1 - a) + frames[i + 1] * a;
        }
        if (f <= keys.front()[0]) {
            return keys.front()[1];
        }
        if (f >= keys.back()[0]) {
            return keys.back()[1];
        }
        for (std::size_t i = 0; i + 1 < keys.size(); i++) {
            const Vec3 &a = keys[i], &c = keys[i + 1];
            if (a[0] <= f && f <= c[0]) {
                const double span = c[0] - a[0];
                if (span <= 0) {
                    return a[1];
                }
                const double t = (f - a[0]) / span, t2 = t * t, t3 = t * t * t;
                return (2 * t3 - 3 * t2 + 1) * a[1] + (t3 - 2 * t2 + t) * span * a[2] + (-2 * t3 + 3 * t2) * c[1] +
                       (t3 - t2) * span * c[2];
            }
        }
        return keys.back()[1];
    }
};

Track read_track(const View& b, std::int64_t o, int fmt, int frames) {
    Track t;
    if (fmt >= 1 && fmt <= 3) {
        t.kind = Track::Keys;
        const int n = b.u16(o);
        for (int i = 0; i < n; i++) {
            if (fmt == 3) {
                const std::int64_t e = o + 8 + 12 * i;
                t.keys.push_back({ b.f32(e), b.f32(e + 4), b.f32(e + 8) });
                continue;
            }
            const double step = b.f32(o + 8), base = b.f32(o + 12);
            if (fmt == 1) {
                const std::uint32_t d = b.u32(o + 16 + 4 * i);
                const int steep = static_cast<int>((d & 0xFFF) ^ 0x800) - 0x800;
                t.keys.push_back({ static_cast<double>(d >> 24), base + step * (d >> 12 & 0xFFF), steep / 32.0 });
            } else {
                const std::int64_t e = o + 16 + 6 * i;
                t.keys.push_back({ b.u16(e) / 32.0, base + step * b.u16(e + 2), b.s16(e + 4) / 256.0 });
            }
        }
        if (t.keys.empty()) {
            damaged("an animation has no keys");
        }
        return t;
    }
    t.kind = Track::Frames;
    if (fmt == 4 || fmt == 5) {
        const double step = b.f32(o), base = b.f32(o + 4);
        for (int i = 0; i < frames; i++) {
            t.frames.push_back(base + step * (fmt == 4 ? b.u8(o + 8 + i) : b.u16(o + 8 + 2 * i)));
        }
    } else if (fmt == 6) {
        for (int i = 0; i < frames; i++) {
            t.frames.push_back(b.f32(o + 4 * i));
        }
    } else {
        damaged("an animation is of an unknown kind");
    }
    return t;
}

struct Pose {
    Vec3 scale{ 1, 1, 1 }, turn{}, offset{};
};

struct Animation {
    int frames = 0;
    std::map<std::string, std::array<Track, 9>> bones;

    bool sample(const std::string& bone, double f, Pose& out) const {
        const auto it = bones.find(bone);
        if (it == bones.end()) {
            return false;
        }
        for (int i = 0; i < 3; i++) {
            out.scale[i] = it->second[i].at(f);
            out.turn[i] = it->second[3 + i].at(f);
            out.offset[i] = it->second[6 + i].at(f);
        }
        return true;
    }
};

Animation read_animation(const View& b, std::int64_t off) {
    if (!b.is(off, "CHR0") || b.u32(off + 8) != 5) {
        damaged("an animation is of an unknown version");
    }
    const std::int64_t group = off + b.s32(off + 0x10);
    Animation out;
    out.frames = b.u16(off + 0x20);
    const std::uint32_t n = b.u32(group + 4);
    for (std::uint32_t i = 1; i <= n; i++) {
        const std::int64_t bo = group + b.s32(group + 8 + 16 * static_cast<std::int64_t>(i) + 12);
        const std::uint32_t code = b.u32(bo + 4);
        std::int64_t p = bo + 8;
        std::array<Track, 9> tracks;
        struct Part { int has, same, constant, shift, mask; double none; };
        constexpr Part parts[3] = { { 22, 4, 13, 25, 3, 1.0 }, { 23, 5, 16, 27, 7, 0.0 }, { 24, 6, 19, 30, 3, 0.0 } };
        for (int k = 0; k < 3; k++) {
            const Part& part = parts[k];
            if (!(code >> part.has & 1)) {
                for (int a = 0; a < 3; a++) {
                    tracks[k * 3 + a].value = part.none;
                }
                continue;
            }
            const int fmt = static_cast<int>(code >> part.shift) & part.mask;
            const int axes = code >> part.same & 1 ? 1 : 3;
            for (int a = 0; a < axes; a++, p += 4) {
                if (code >> (part.constant + a) & 1) {
                    tracks[k * 3 + a].value = b.f32(p);
                } else {
                    tracks[k * 3 + a] = read_track(b, bo + b.s32(p), fmt, out.frames + 1);
                }
            }
            if (axes == 1) {
                tracks[k * 3 + 1] = tracks[k * 3 + 2] = tracks[k * 3];
            }
        }
        out.bones[b.str(bo + b.s32(bo))] = std::move(tracks);
    }
    return out;
}

Mat34 turned(const Vec3& degrees) {
    const double x = degrees[0] * Pi / 180, y = degrees[1] * Pi / 180, z = degrees[2] * Pi / 180;
    const double cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z),
                 sz = std::sin(z);
    return { { { cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx, 0 },
               { sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx, 0 },
               { -sy, cy * sx, cy * cx, 0 } } };
}

Mat34 pose_matrix(const Pose& p) {
    Mat34 m = turned(p.turn);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) {
            m[i][k] *= p.scale[k];
        }
        m[i][3] = p.offset[i];
    }
    return m;
}

Mat34 multiply(const Mat34& a, const Mat34& b) {
    Mat34 m{};
    for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 4; c++) {
            for (int k = 0; k < 3; k++) {
                m[i][c] += a[i][k] * b[k][c];
            }
        }
        m[i][3] += a[i][3];
    }
    return m;
}

Mat34 placed(const Vec3& pos, double yaw) {
    Mat34 m = turned({ 0, yaw, 0 });
    for (int i = 0; i < 3; i++) {
        m[i][3] = pos[i];
    }
    return m;
}

Mat34 inverse(const Mat34& a) {
    Mat34 m{};
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) {
            m[i][k] = a[k][i];
            m[i][3] -= a[k][i] * a[k][3];
        }
    }
    return m;
}

bool is_identity(const Mat34& a) {
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 4; k++) {
            if (std::fabs(a[i][k] - Identity[i][k]) >= 1e-3) {
                return false;
            }
        }
    }
    return true;
}

using Frame = std::vector<Mat34>; /* one for each bone */

/* ownLengths: every bone but the first two keeps the model's own length, as the animations are shared by everyone and
 * would put Brewster's beak in the wrong place */
Frame pose_bones(const std::vector<Bone>& bones, const Animation& anim, double f, bool ownLengths = false) {
    Frame out;
    for (const auto& bone : bones) {
        Pose p;
        if (!anim.sample(bone.name, f, p) || (ownLengths && bone.name != "root" && bone.name != "base")) {
            p.offset = bone.offset;
        }
        const Mat34 local = pose_matrix(p);
        out.push_back(bone.parent >= 0 ? multiply(out[bone.parent], local) : local);
    }
    return out;
}

struct Prop {
    const char *name, *path, *model;
};

constexpr Prop Props[] = {
    { "polish_cup", "Rmobj/obj_cafe1.brres", "obj_cafe1" }, { "duster", "Rmobj/obj_cafe2.brres", "obj_cafe2" },
    { "cup", "Rmobj/obj_cafe3.brres", "obj_cafe3" },        { "saucer", "Rmobj/obj_cafe4.brres", "obj_cafe4" },
    { "pot", "Rmobj/obj_cafe5.brres", "obj_cafe5" },
};

struct HeldProp {
    const char *prop, *animation, *hand;
};

enum class Seat { Brewster, Slides, Player };

struct RoostAnimation {
    const char* name;
    bool brewster;
    std::vector<HeldProp> props;
    Seat seat;
};

struct RoostTrack {
    std::string model;
    std::vector<std::string> bones;
    std::vector<int> anchor;
    std::vector<Frame> frames;
};

/* Brewster's animations with what he handles, and the cup while the player drinks. Every thing is worked out for
 * every frame here, so that the game only has to put it where he stands or where the player sits. */
void write_roost(Disc& disc, const Brres& brewster, const Brres& archive, const std::filesystem::path& path) {
    const std::vector<RoostAnimation> list = {
        { "pge_wait1", true, { { "polish_cup", "obj_cafe1_0", "Lhand" }, { "duster", "obj_cafe2_0", "Rhand" } }, Seat::Brewster },
        { "pge_wait2", true, {}, Seat::Brewster },
        { "pge_walk1", true, {}, Seat::Brewster },
        { "pge_pour1", true,
          { { "pot", "obj_cafe5_0", "Rhand" }, { "cup", "obj_cafe3_3", "Lhand" }, { "saucer", "obj_cafe4_3", "Lhand" } },
          Seat::Brewster },
        { "pge_milk1", true, { { "cup", "obj_cafe3_10", "Lhand" }, { "saucer", "obj_cafe4_7", "Lhand" } }, Seat::Brewster },
        { "pge_hand1", true, { { "cup", "obj_cafe3_6", "Lhand" }, { "saucer", "obj_cafe4_4", "Lhand" } }, Seat::Slides },
        { "pge_cls1", true, { { "cup", "obj_cafe3_0", "Lhand" }, { "saucer", "obj_cafe4_0", "Lhand" } }, Seat::Brewster },
        { "cafe_drink1", false, { { "cup", "obj_cafe3_7", nullptr }, { "saucer", "obj_cafe4_5", nullptr } }, Seat::Player },
        { "cafe_drink2", false, { { "cup", "obj_cafe3_8", nullptr }, { "saucer", "obj_cafe4_6", nullptr } }, Seat::Player },
    };
    const Mat34 brewsterPlace = placed({ 408, 0, 304 }, -90), seatPlace = placed({ 343, 0, 304 }, 90);
    const Mat34 toBrewster = inverse(brewsterPlace), toSeat = inverse(seatPlace);

    const auto bones = read_bones(brewster.b, brewster.models().get("pge"));
    const Group animations = archive.animations();
    std::map<std::string, std::pair<Brres, std::vector<Bone>>> props;
    for (const auto& p : Props) {
        Brres file(disc.read(p.path));
        auto propBones = read_bones(file.b, file.models().get(p.model));
        props.emplace(p.name, std::make_pair(std::move(file), std::move(propBones)));
    }

    struct Baked {
        const RoostAnimation* source;
        int frames;
        std::vector<double> seat;
        std::vector<RoostTrack> tracks;
    };
    std::vector<Baked> out;
    Frame potRest;
    for (const auto& a : list) {
        const std::int64_t off = animations.find(a.name);
        if (off < 0) {
            continue;
        }
        const Animation anim = read_animation(archive.b, off);
        Baked baked{ &a, anim.frames + 1, {}, {} };
        const int n = baked.frames;
        std::vector<Frame> poses;
        for (int f = 0; f < n; f++) {
            double w = a.seat == Seat::Player ? 1.0 : 0.0;
            if (a.seat == Seat::Slides) {
                w = std::min(1.0, std::max(0.0, (f - 50) / 88.0));
                w = w * w * (3 - 2 * w);
            }
            baked.seat.push_back(w);
            if (a.brewster) {
                poses.push_back(pose_bones(bones, anim, f, true));
            }
        }
        auto names = [](const std::vector<Bone>& list) {
            std::vector<std::string> v;
            for (const auto& bone : list) {
                v.push_back(bone.name);
            }
            return v;
        };
        if (a.brewster) {
            baked.tracks.push_back({ "brewster", names(bones), std::vector<int>(n, 1), poses });
        }
        for (const auto& held : a.props) {
            const auto& [file, propBones] = props.at(held.prop);
            const std::int64_t po = file.animations().find(held.animation);
            if (po < 0) {
                continue;
            }
            const Animation move = read_animation(file.b, po);
            const bool pot = std::strcmp(held.prop, "pot") == 0;
            RoostTrack track{ held.prop, names(propBones), {}, {} };
            Frame rest;
            std::vector<int> waiting;
            for (int f = 0; f < n; f++) {
                const Frame local = pose_bones(propBones, move, std::min(f, move.frames));
                const bool inHand = is_identity(local[0]) && held.hand != nullptr;
                const Mat34* place;
                if (inHand) {
                    track.anchor.push_back(1);
                    if (pot && std::all_of(local.begin(), local.end(), &is_identity)) {
                        waiting.push_back(f); /* on the counter, where the hand takes it from */
                        track.frames.emplace_back();
                        continue;
                    }
                    place = nullptr;
                    for (std::size_t i = 0; i < bones.size(); i++) {
                        if (bones[i].name == held.hand) {
                            place = &poses[f][i];
                        }
                    }
                    if (place == nullptr) {
                        damaged("Brewster has no hands");
                    }
                } else {
                    const bool his = a.brewster && baked.seat[f] < 1.0;
                    track.anchor.push_back(his ? 1 : 2);
                    place = his ? &toBrewster : &toSeat;
                }
                Frame placedFrame;
                for (const auto& m : local) {
                    placedFrame.push_back(multiply(*place, m));
                }
                if (pot && inHand && rest.empty()) {
                    rest = placedFrame;
                }
                track.frames.push_back(std::move(placedFrame));
            }
            if (pot) {
                if (rest.empty()) {
                    rest.assign(propBones.size(), Identity);
                }
                for (int f : waiting) {
                    track.frames[f] = rest;
                }
                potRest = rest;
            }
            baked.tracks.push_back(std::move(track));
        }
        out.push_back(std::move(baked));
    }
    /* the pot waits under the siphon while he does something else */
    for (auto& a : out) {
        const bool has = std::any_of(a.tracks.begin(), a.tracks.end(), [](const auto& t) { return t.model == "pot"; });
        if (!potRest.empty() && a.source->brewster && !has) {
            RoostTrack track{ "pot", {}, std::vector<int>(a.frames, 1), std::vector<Frame>(a.frames, potRest) };
            for (const auto& bone : props.at("pot").second) {
                track.bones.push_back(bone.name);
            }
            a.tracks.push_back(std::move(track));
        }
    }

    Writer w;
    auto matrix = [&w](const Mat34& m) {
        for (const auto& row : m) {
            for (double x : row) w.f32(x);
        }
    };
    w.magic("CFAN"), w.u32(1);
    matrix(multiply(toBrewster, seatPlace));
    w.u32(static_cast<std::uint32_t>(out.size()));
    for (const auto& a : out) {
        w.name(a.source->name, 32);
        w.u32(static_cast<std::uint32_t>(a.frames));
        for (double x : a.seat) w.f32(x);
        w.u32(static_cast<std::uint32_t>(a.tracks.size()));
        for (const auto& t : a.tracks) {
            w.name(t.model, 16);
            w.u32(static_cast<std::uint32_t>(t.bones.size()));
            for (const auto& bone : t.bones) w.name(bone, 16);
            for (int x : t.anchor) w.u8(x);
            for (int i = a.frames; i % 4 != 0; i++) w.u8(0);
            for (const auto& frame : t.frames) {
                for (const auto& m : frame) matrix(m);
            }
        }
    }
    w.save(path);
}

/* The player drinking, as an animation of the GameCube game. Both games' people have the same bones, but some are two
 * joints there: one with a turn that never changes, and one that the animation moves. */
struct PlayerJoint {
    const char* bone;
    int fixed[3];
    bool isFixed;
    int parent; /* the joint before with a turn that never changes, or -1 */
};

constexpr PlayerJoint PlayerJoints[26] = {
    { nullptr, { 0, 0, 90 }, true, -1 },   { "base", {}, false, 0 },      { nullptr, { 0, 0, 180 }, true, -1 },
    { "Lfoot1", {}, false, 2 },            { "Lfoot2", {}, false, -1 },   { "Lfoot3", {}, false, -1 },
    { nullptr, { 0, 0, 180 }, true, -1 },  { "Rfoot1", {}, false, 6 },    { "Rfoot2", {}, false, -1 },
    { "Rfoot3", {}, false, -1 },           { nullptr, { 0, 90, 0 }, true, -1 }, { "tail1", {}, false, 10 },
    { "tail2", {}, false, -1 },            { "chest", {}, false, -1 },    { nullptr, { 0, 0, -90 }, true, -1 },
    { "Larm1", {}, false, 14 },            { "Larm2", {}, false, -1 },    { nullptr, { 0, 0, 90 }, true, -1 },
    { "Rarm1", {}, false, 17 },            { "Rarm2", {}, false, -1 },    { "Rhand", {}, false, -1 },
    { "head", {}, false, -1 },             { nullptr, { 0, -90, 0 }, true, -1 }, { "mouth", {}, false, 22 },
    { nullptr, { 0, 0, 0 }, true, -1 },    { nullptr, { 0, 0, 0 }, true, -1 },
};

/* The turn as angles: of the two ways to say it, the one closest to the frame before */
Vec3 angles_of(const Mat3& m, const Vec3* before) {
    const double sy = std::clamp(-m[2][0], -1.0, 1.0);
    const double y = std::asin(sy) * 180 / Pi;
    double x = 0.0, z;
    if (std::fabs(sy) < 0.99999) {
        x = std::atan2(m[2][1], m[2][2]) * 180 / Pi;
        z = std::atan2(m[1][0], m[0][0]) * 180 / Pi;
    } else {
        z = std::atan2(-m[0][1], m[1][1]) * 180 / Pi;
    }
    Vec3 best{};
    double bestDistance = -1.0;
    for (Vec3 c : { Vec3{ x, y, z }, Vec3{ x + 180, 180 - y, z + 180 } }) {
        double d = 0.0;
        for (int i = 0; i < 3; i++) {
            const double p = before != nullptr ? (*before)[i] : 0.0;
            c[i] += 360.0 * std::nearbyint((p - c[i]) / 360.0);
            d += (c[i] - p) * (c[i] - p);
        }
        if (bestDistance < 0.0 || d < bestDistance) {
            bestDistance = d;
            best = c;
        }
    }
    return best;
}

void write_player(const Brres& archive, const std::filesystem::path& path) {
    const Group animations = archive.animations();
    Writer w;
    w.magic("CFPA"), w.u32(1), w.u32(2);
    for (const char* name : { "cafe_drink1", "cafe_drink2" }) {
        const Animation anim = read_animation(archive.b, animations.get(name));
        const int n = anim.frames + 1;
        std::vector<std::vector<double>> channels(3 + 26 * 3, std::vector<double>(n));
        std::array<Vec3, 26> before{};
        for (int f = 0; f < n; f++) {
            Pose root, base;
            anim.sample("root", f, root);
            anim.sample("base", f, base);
            for (int i = 0; i < 3; i++) {
                channels[i][f] = 125.0 * (root.offset[i] + base.offset[i]) - (i == 2 ? 125.0 * 7.0 : 0.0);
            }
            for (int j = 0; j < 26; j++) {
                const PlayerJoint& joint = PlayerJoints[j];
                Vec3 r{ static_cast<double>(joint.fixed[0]), static_cast<double>(joint.fixed[1]),
                        static_cast<double>(joint.fixed[2]) };
                if (!joint.isFixed) {
                    Pose p;
                    anim.sample(joint.bone, f, p);
                    Mat3 m = turn_of(turned(p.turn));
                    if (joint.parent >= 0) {
                        const int* t = PlayerJoints[joint.parent].fixed;
                        m = multiply(transpose(turn_of(turned({ static_cast<double>(t[0]), static_cast<double>(t[1]),
                                                                static_cast<double>(t[2]) }))), m);
                    }
                    r = angles_of(m, f > 0 ? &before[j] : nullptr);
                }
                before[j] = r;
                for (int i = 0; i < 3; i++) {
                    channels[3 + j * 3 + i][f] = r[i] * 10.0;
                }
            }
        }
        std::array<int, 26> flags{};
        std::vector<int> fixed, data;
        int moving = 0;
        for (std::size_t c = 0; c < channels.size(); c++) {
            const auto& v = channels[c];
            std::vector<int> q;
            for (double x : v) {
                q.push_back(static_cast<int>(std::nearbyint(x)));
            }
            if (*std::max_element(q.begin(), q.end()) == *std::min_element(q.begin(), q.end())) {
                fixed.push_back(q[0]);
                continue;
            }
            if (c < 3) {
                flags[0] |= 1 << (5 - c);
            } else {
                flags[(c - 3) / 3] |= 1 << (2 - (c - 3) % 3);
            }
            moving++;
            for (int i = 0; i < n; i++) {
                const int lo = std::max(i - 1, 0), hi = std::min(i + 1, n - 1);
                const double steep = (v[hi] - v[lo]) / std::max(hi - lo, 1) * 30.0;
                data.push_back(i + 1), data.push_back(q[i]);
                data.push_back(static_cast<int>(std::nearbyint(std::clamp(steep, -32768.0, 32767.0))));
            }
        }
        w.name(name, 32);
        w.u16(n), w.u16(26);
        for (int x : flags) w.u8(x);
        w.u16(static_cast<int>(fixed.size()));
        for (int x : fixed) w.u16(x);
        w.u16(moving);
        for (int i = 0; i < moving; i++) w.u16(n);
        w.u32(static_cast<std::uint32_t>(data.size()));
        for (int x : data) w.u16(x);
    }
    w.save(path);
}

/* ---- what they say ---- */

/* From City Folk's messages into the GameCube game's own codes */
void write_lines(const Bytes& file, const std::filesystem::path& path) {
    const View b(file);
    if (!b.is(0, "MESGbmg1")) {
        damaged("not a file of messages");
    }
    std::int64_t inf = -1, dat = -1, o = 0x20;
    for (std::uint32_t i = b.u32(0xC); i > 0; i--) {
        if (b.is(o, "INF1")) inf = o;
        if (b.is(o, "DAT1")) dat = o;
        o += b.u32(o + 4);
    }
    const int count = b.u16(inf + 8), entry = b.u16(inf + 10);
    const std::string page("\x7F\x04\xCD\x7F\x02", 5); /* wait for A, then clear */

    Writer w;
    w.magic("CELE"), w.u16(count);
    for (int i = 0; i < count; i++) {
        std::int64_t p = dat + 8 + b.u32(inf + 16 + static_cast<std::int64_t>(i) * entry);
        std::vector<std::string> lines(1);
        std::size_t choicesAt = 0;
        int choiceNum = 0;
        auto free_string = [](int n) { return std::string{ '\x7F', static_cast<char>(0x24 + n) }; };
        while (const int c = b.u16(p)) {
            if (c != 0x1A) {
                p += 2;
                std::string& line = lines.back();
                switch (c) {
                    case '\n': lines.emplace_back(); break;
                    case 0x2018: case 0x2019: line += '\''; break;
                    case 0x201C: case 0x201D: line += '"'; break;
                    case 0x2026: line += "..."; break;
                    case 0xE8: case 0xE9: line += 'e'; break;
                    case 0x2013: case 0x2014: line += '-'; break;
                    default: line += c >= 32 && c < 127 ? static_cast<char>(c) : '?'; break;
                }
                continue;
            }
            const int size = b.u8(p + 2), group = b.u8(p + 3), type = b.u16(p + 4);
            if (size < 6) {
                damaged("a message is broken");
            }
            const View args = b.sub(p + 6, static_cast<std::size_t>(size) - 6);
            p += size;
            std::string& line = lines.back();
            if (group == 5) {
                line += type == 5 ? "\x7F\x2F" : "\x7F\x1A"; /* the town, the player */
            } else if (group == 6 && type == 0 && args.size() >= 2) {
                line += { '\x7F', '\x03', static_cast<char>(std::min<int>(args.u8(1), 0x30)) };
            } else if (group == 7) { /* the answers are the lines after it */
                choiceNum = args.size() > 0 ? static_cast<int>(args.size() / 2) : type - 2;
                if (choicesAt == 0) {
                    choicesAt = lines.size();
                }
                lines.emplace_back();
            } else if (group == 4) {
                std::string label;
                for (std::size_t k = 1; k + 1 < args.size(); k += 2) {
                    label += static_cast<char>(args.u8(static_cast<std::int64_t>(k) + 1));
                }
                line += free_string(label.find("MONTH") != std::string::npos ? 2
                                    : label.find("DAY") != std::string::npos ? 1
                                    : label.find("AM") != std::string::npos  ? 5
                                                                             : 0);
            } else if (group == 3 && type == 5) { /* Brewster's temperature, without its decimals */
                if (!line.empty() && line.back() == '.') {
                    line.pop_back();
                }
            } else if (group == 3) {
                line += free_string(args.size() > 0 && args.u8(0) == 1 ? 4 : 3);
            } else if (group == 12 && args.size() > 4) { /* "guy" or "gal" */
                line += free_string(1);
            }
        }

        std::vector<std::string> labels;
        const std::size_t bodyLines = choicesAt != 0 ? choicesAt : lines.size();
        if (choicesAt != 0) {
            const std::size_t max = choiceNum != 0 ? static_cast<std::size_t>(std::max(choiceNum, 0)) : 4;
            for (std::size_t k = choicesAt + 1; k < lines.size() && k - choicesAt - 1 < max; k++) {
                const std::size_t from = lines[k].find_first_not_of(' '), to = lines[k].find_last_not_of(' ');
                if (from != std::string::npos) {
                    labels.push_back(lines[k].substr(from, to - from + 1));
                }
            }
        }
        /* its window has four lines, and empty ones fill up a page */
        std::string body;
        for (std::size_t k = 0; k < bodyLines; k += 4) {
            std::size_t from = k, to = std::min(k + 4, bodyLines);
            while (to > from && lines[to - 1].empty()) to--;
            while (from < to && lines[from].empty()) from++;
            if (from == to) {
                continue;
            }
            if (!body.empty()) {
                body += page;
            }
            for (std::size_t n = from; n < to; n++) {
                body += (n > from ? "\xCD" : "") + lines[n];
            }
        }
        w.u16(static_cast<int>(body.size()));
        w.raw(body.data(), body.size());
        w.u8(static_cast<int>(labels.size()));
        for (std::string label : labels) {
            label.resize(16, ' ');
            w.raw(label.data(), label.size());
        }
    }
    w.save(path);
}

/* ---- Celeste ----
 *
 * She is drawn with Blathers' model, so her pictures have to be laid out like his. Every dot that his model shows is
 * put on his body, the nearest place on hers is looked up, and its color is what the dot gets. Her beak, legs and
 * talons stay his, in her colors. */

struct OwlTexture {
    bool eye;
    int offset, w, h;
    bool mirrored;
};

#include "pc_cf_owl.inc"

/* The joints in the order of the matrices that his model uses */
constexpr const char* OwlJoints[] = { "base", "Lfoot1", "Lfoot2", "Lfoot3", "Rfoot1", "Rfoot2", "Rfoot3", "tail1",
                                      "chest", "Larm1", "Larm2", "Rarm1", "Rarm2", "mouth", "head" };
constexpr std::int64_t OwlVertices = 0x4AD1C0, OwlPalette = 0x4AF800, OwlSheet = 0x4B0020; /* in foresta.rel */
constexpr int OwlVertexNum = 0x1A90 / 16;
constexpr int SheetSize = 0x640;
constexpr int SeeThrough = 15;

struct SheetPart {
    int offset, w, h;
    bool keep;
};

constexpr SheetPart SheetParts[10] = {
    { 0x000, 16, 8, true },   { 0x040, 16, 16, true },  { 0x0C0, 32, 8, false },  { 0x140, 32, 8, false },
    { 0x1C0, 32, 8, false },  { 0x240, 32, 24, false }, { 0x3C0, 32, 24, false }, { 0x540, 16, 16, false },
    { 0x5C0, 16, 8, true },   { 0x600, 16, 8, true },
};

Vec3 minus(const Vec3& a, const Vec3& b) {
    return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
}

double dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 facing_of(const std::array<Vec3, 3>& t) {
    const Vec3 a = minus(t[1], t[0]), b = minus(t[2], t[0]);
    const Vec3 n{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    const double len = std::sqrt(dot(n, n));
    return len == 0.0 ? n : Vec3{ n[0] / len, n[1] / len, n[2] / len };
}

/* The place on the triangle closest to p, as shares of its corners */
Vec3 closest_on(const Vec3& p, const std::array<Vec3, 3>& t) {
    const Vec3 ab = minus(t[1], t[0]), ac = minus(t[2], t[0]), ap = minus(p, t[0]);
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return { 1, 0, 0 };
    const Vec3 bp = minus(p, t[1]);
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return { 0, 1, 0 };
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const double v = d1 / (d1 - d3);
        return { 1 - v, v, 0 };
    }
    const Vec3 cp = minus(p, t[2]);
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return { 0, 0, 1 };
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const double w = d2 / (d2 - d6);
        return { 1 - w, 0, w };
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return { 0, 1 - w, w };
    }
    const double den = 1 / (va + vb + vc), v = vb * den, w = vc * den;
    return { 1 - v - w, v, w };
}

template <std::size_t N>
std::array<double, N> blend(const Vec3& share, const std::array<std::array<double, N>, 3>& t) {
    std::array<double, N> out;
    for (std::size_t i = 0; i < N; i++) {
        out[i] = share[0] * t[0][i] + share[1] * t[1][i] + share[2] * t[2][i];
    }
    return out;
}

struct Skin {
    int material;
    std::array<Vec3, 3> pos;
    std::array<Vec2, 3> uv;
    Vec3 facing;
};

struct Grid {
    int w = 0, h = 0;
    std::vector<Color> px; /* a: 0 for a dot without a color */

    /* dots without one take the nearest */
    void fill() {
        std::vector<std::pair<int, int>> known;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                if (px[y * w + x].a != 0) {
                    known.emplace_back(x, y);
                }
            }
        }
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                if (px[y * w + x].a != 0 || known.empty()) {
                    continue;
                }
                int best = -1;
                std::pair<int, int> at;
                for (const auto& k : known) {
                    const int d = (k.first - x) * (k.first - x) + (k.second - y) * (k.second - y);
                    if (best < 0 || d < best) {
                        best = d;
                        at = k;
                    }
                }
                px[y * w + x] = px[at.second * w + at.first];
            }
        }
    }
};

int color_distance(const Color& a, const Color& b) {
    return (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) + (a.b - b.b) * (a.b - b.b);
}

std::vector<int> read_ci4(const View& b, int w, int h) {
    std::vector<int> out(static_cast<std::size_t>(w) * h);
    int i = 0;
    for (int by = 0; by < h; by += 8) {
        for (int bx = 0; bx < w; bx += 8) {
            for (int k = 0; k < 64; k++, i++) {
                const int v = b.u8(i / 2);
                out[(by + k / 8) * w + bx + k % 8] = i % 2 == 0 ? v >> 4 : v & 15;
            }
        }
    }
    return out;
}

void put_ci4(std::uint8_t* dst, const std::vector<int>& idx, int w, int h) {
    int i = 0;
    for (int by = 0; by < h; by += 8) {
        for (int bx = 0; bx < w; bx += 8) {
            for (int k = 0; k < 64; k += 2, i++) {
                const int at = (by + k / 8) * w + bx + k % 8;
                dst[i] = static_cast<std::uint8_t>(idx[at] << 4 | idx[at + 1]);
            }
        }
    }
}

void write_celeste(const Brres& file, const Bytes& rel, const std::filesystem::path& path) {
    const View& b = file.b;
    const View r(rel);
    const std::int64_t mo = file.models().get("ows");
    const auto bones = read_bones(b, mo);
    const ModelLists lists(b, mo);
    const auto layers = read_layers(b, lists.materials);
    const auto images = read_character_images(file, layers);

    auto bone_named = [&](const char* name) -> const Mat34& {
        for (const auto& bone : bones) {
            if (bone.name == name) {
                return bone.world;
            }
        }
        damaged("Celeste is missing a bone");
    };

    std::vector<Skin> skin;
    for (const auto& d : draw_order(b, mo, true)) {
        const Object o = read_object(b, lists.objects[d.object].second);
        for (const auto& t : o.tris) {
            Skin s{ d.material, {}, {}, {} };
            for (int k = 0; k < 3; k++) {
                const int node = t[k].hasMatrix ? t[k].matrix : o.node;
                const auto bone = std::find_if(bones.rbegin(), bones.rend(), [&](const Bone& x) { return x.node == node; });
                if (bone == bones.rend()) {
                    damaged("a part of Celeste belongs to no bone");
                }
                s.pos[k] = moved_by(bone->world, lists.position(o, t[k]));
                s.uv[k] = lists.texture(o, t[k]);
            }
            s.facing = facing_of(s.pos);
            skin.push_back(s);
        }
    }

    /* where every dot of his pictures is on his body */
    struct Dot {
        bool set = false;
        Vec3 pos, facing;
        const Skin* on = nullptr;
        Vec2 uv;
    };
    std::map<std::pair<bool, int>, std::vector<Dot>> dots;
    for (const auto& tri : OwlTriangles) {
        const OwlTexture& tex = OwlTextures[tri[0]];
        auto& map = dots[{ tex.eye, tex.offset }];
        map.resize(static_cast<std::size_t>(tex.w) * tex.h);
        std::array<Vec3, 3> pos;
        std::array<Vec2, 3> uv;
        for (int k = 0; k < 3; k++) {
            const std::int64_t v = OwlVertices + 16 * static_cast<std::int64_t>(tri[1 + k * 2]);
            pos[k] = moved_by(bone_named(OwlJoints[tri[2 + k * 2]]),
                           { r.s16(v) / 148.8, r.s16(v + 2) / 148.8, r.s16(v + 4) / 148.8 });
            uv[k] = { r.s16(v + 8) / 32.0, r.s16(v + 10) / 32.0 };
        }
        Vec3 facing = facing_of(pos);
        for (double& x : facing) {
            x = -x;
        }
        const double den = (uv[1][1] - uv[2][1]) * (uv[0][0] - uv[2][0]) + (uv[2][0] - uv[1][0]) * (uv[0][1] - uv[2][1]);
        if (std::fabs(den) < 1e-9) {
            continue;
        }
        const auto [u0, u1] = std::minmax({ uv[0][0], uv[1][0], uv[2][0] });
        const auto [v0, v1] = std::minmax({ uv[0][1], uv[1][1], uv[2][1] });
        for (int ty = static_cast<int>(std::floor(v0)); ty < static_cast<int>(std::ceil(v1)); ty++) {
            for (int tx = static_cast<int>(std::floor(u0)); tx < static_cast<int>(std::ceil(u1)); tx++) {
                const double px = tx + 0.5, py = ty + 0.5;
                double a = ((uv[1][1] - uv[2][1]) * (px - uv[2][0]) + (uv[2][0] - uv[1][0]) * (py - uv[2][1])) / den;
                double c = ((uv[2][1] - uv[0][1]) * (px - uv[2][0]) + (uv[0][0] - uv[2][0]) * (py - uv[2][1])) / den;
                double e = 1 - a - c;
                if (std::min({ a, c, e }) < -0.15) { /* a little over the edge is fine, for the seams */
                    continue;
                }
                a = std::max(a, 0.0), c = std::max(c, 0.0), e = std::max(e, 0.0);
                const double sum = a + c + e;
                int fx = std::clamp(tx, 0, tex.w - 1);
                if (tex.mirrored) {
                    fx = (tx % (2 * tex.w) + 2 * tex.w) % (2 * tex.w);
                    fx = fx >= tex.w ? 2 * tex.w - 1 - fx : fx;
                }
                Dot& dst = map[std::clamp(ty, 0, tex.h - 1) * tex.w + fx];
                dst.set = true;
                dst.pos = blend<3>({ a / sum, c / sum, e / sum }, pos);
                dst.facing = facing;
            }
        }
    }
    for (auto& [key, map] : dots) {
        for (Dot& dot_ : map) {
            if (!dot_.set) {
                continue;
            }
            double best = -1.0;
            for (const Skin& s : skin) {
                const Vec3 share = closest_on(dot_.pos, s.pos);
                const Vec3 away = minus(dot_.pos, blend<3>(share, s.pos));
                const double same = dot(dot_.facing, s.facing);
                double d = dot(away, away);
                if (same < 0.2) {
                    d = d * 4 + 4; /* it faces away: only when nothing else is near */
                }
                d /= 0.5 + 0.5 * std::max(same, 0.0);
                if (best < 0.0 || d < best) {
                    best = d;
                    dot_.on = &s;
                    dot_.uv = blend<2>(share, s.uv);
                }
            }
        }
    }

    auto wrapped = [](int i, int n, int mode) {
        if (mode == 0) {
            return std::clamp(i, 0, n - 1);
        }
        if (mode == 2) {
            i = (i % (2 * n) + 2 * n) % (2 * n);
            return i >= n ? 2 * n - 1 - i : i;
        }
        return (i % n + n) % n;
    };
    auto paint = [&](bool eye, int offset, int w, int h, int frame) {
        Grid g{ w, h, std::vector<Color>(static_cast<std::size_t>(w) * h) };
        const auto it = dots.find({ eye, offset });
        if (it != dots.end() && it->second.size() == g.px.size()) {
            for (std::size_t i = 0; i < g.px.size(); i++) {
                const Dot& dot_ = it->second[i];
                if (dot_.on == nullptr) {
                    continue;
                }
                const std::string& material = lists.materials[dot_.on->material].first;
                int tex = image_index(images, material);
                if (tex < 0) {
                    tex = image_index(images, material + "." + std::to_string(frame));
                }
                if (tex < 0) {
                    damaged("Celeste is missing a picture");
                }
                const Image& im = images[tex].image;
                const Layer& layer = layers[dot_.on->material];
                g.px[i] = im.get(wrapped(static_cast<int>(std::floor(dot_.uv[0] * im.w)), im.w, layer.wrapS),
                                 wrapped(static_cast<int>(std::floor(dot_.uv[1] * im.h)), im.h, layer.wrapT));
                g.px[i].a = 255;
            }
        }
        g.fill();
        return g;
    };

    std::array<Color, 16> his;
    for (int i = 0; i < 16; i++) {
        his[i] = rgb5a3(r.u16(OwlPalette + 2 * i));
        if (his[i].r == 90 && his[i].g == 57 && his[i].b == 32) { /* his brown is her dark gold */
            his[i] = { 180, 115, 0, his[i].a };
        }
    }
    auto kept_color = [&](std::size_t part, int i) {
        /* around the beak his face is brown, and hers is white */
        return part <= 1 && i == 7 ? Color{ 255, 255, 255, his[i].a } : his[i];
    };

    std::vector<Grid> grids;
    for (const auto& p : SheetParts) {
        grids.push_back(paint(false, p.offset, p.w, p.h, 0));
        if (!p.keep) { /* the yellow of her beak and feet belongs to the parts that stay his */
            for (Color& c : grids.back().px) {
                if (c.r > 150 && c.g > 80 && c.b < 70) {
                    c.a = 0;
                }
            }
            grids.back().fill();
        }
    }
    for (int f = 0; f < 8; f++) {
        grids.push_back(paint(true, 0, 32, 16, f));
    }

    /* at most 15 colors: the two that are closest become one until they fit */
    std::vector<std::pair<Color, long>> counts;
    auto count = [&](Color c) {
        c.a = 255;
        for (auto& e : counts) {
            if (e.first == c) {
                e.second++;
                return;
            }
        }
        counts.emplace_back(c, 1);
    };
    for (std::size_t k = 0; k < grids.size(); k++) {
        if (k < 10 && SheetParts[k].keep) {
            const SheetPart& p = SheetParts[k];
            for (int i : read_ci4(r.sub(OwlSheet + p.offset, static_cast<std::size_t>(p.w) * p.h / 2), p.w, p.h)) {
                if (his[i].a == 255) {
                    count(kept_color(k, i));
                }
            }
        } else {
            for (const Color& c : grids[k].px) {
                count(c);
            }
        }
    }
    while (counts.size() > 15) {
        long best = -1;
        std::size_t bi = 0, bj = 1;
        for (std::size_t i = 0; i < counts.size(); i++) {
            for (std::size_t j = i + 1; j < counts.size(); j++) {
                const long d = color_distance(counts[i].first, counts[j].first) * std::min(counts[i].second, counts[j].second);
                if (best < 0 || d < best) {
                    best = d;
                    bi = i, bj = j;
                }
            }
        }
        const auto [a, ka] = counts[bi];
        const auto [c, kc] = counts[bj];
        counts.erase(counts.begin() + static_cast<std::ptrdiff_t>(bj));
        counts.erase(counts.begin() + static_cast<std::ptrdiff_t>(bi));
        auto mean = [n = ka, m = kc](int x, int y) {
            return static_cast<int>(std::nearbyint(static_cast<double>(x * n + y * m) / static_cast<double>(n + m)));
        };
        const Color merged{ mean(a.r, c.r), mean(a.g, c.g), mean(a.b, c.b), 255 };
        const auto it = std::find_if(counts.begin(), counts.end(), [&](const auto& e) { return e.first == merged; });
        if (it != counts.end()) {
            it->second += ka + kc;
        } else {
            counts.emplace_back(merged, ka + kc);
        }
    }
    std::vector<Color> pal;
    for (const auto& e : counts) {
        pal.push_back(e.first);
    }
    pal.resize(15, Color{ 0, 0, 0, 255 });
    auto nearest = [&](const Color& c) {
        int best = 0;
        for (int i = 1; i < 15; i++) {
            if (color_distance(pal[i], c) < color_distance(pal[best], c)) {
                best = i;
            }
        }
        return best;
    };

    Bytes sheet(SheetSize + 8 * 0x100);
    for (std::size_t k = 0; k < grids.size(); k++) {
        const Grid& g = grids[k];
        std::vector<int> idx;
        if (k < 10 && SheetParts[k].keep) {
            idx = read_ci4(r.sub(OwlSheet + SheetParts[k].offset, static_cast<std::size_t>(g.w) * g.h / 2), g.w, g.h);
            for (int& i : idx) {
                i = his[i].a != 255 ? SeeThrough : nearest(kept_color(k, i));
            }
        } else {
            for (const Color& c : g.px) {
                idx.push_back(nearest(c));
            }
        }
        put_ci4(&sheet[k < 10 ? SheetParts[k].offset : SheetSize + (k - 10) * 0x100], idx, g.w, g.h);
    }
    Writer w;
    w.magic("CELT"), w.u32(2);
    for (const Color& c : pal) {
        w.u16(0x8000 | (c.r >> 3) << 10 | (c.g >> 3) << 5 | c.b >> 3);
    }
    w.u16(0x0FFF);
    for (int i = 0; i < 16; i++) w.u8(i);
    w.u16(0x3FF);
    w.raw(sheet.data(), sheet.size());
    w.save(path);
}

/* ---- the Roost's music ----
 *
 * On the disc it is notes and instruments, not a recording, so it is played here once and written down. */

constexpr int Rate = 32000;

struct SoundArchive {
    explicit SoundArchive(const Bytes& bytes) : b(bytes) {
        if (!b.is(0, "RSAR")) {
            damaged("not a sound archive");
        }
        base = static_cast<std::int64_t>(b.u32(0x18)) + 8;
        for (int i = 0; i < 5; i++) {
            tables[i] = table(ref(base + 8 * i));
        }
        const std::int64_t names = static_cast<std::int64_t>(b.u32(0x10)) + 8;
        mNames = names;
        mNameTable = names + b.u32(names);
    }
    std::int64_t ref(std::int64_t o) const { return base + b.u32(o + 4); }
    std::vector<std::int64_t> table(std::int64_t o) const {
        std::vector<std::int64_t> out;
        const std::uint32_t n = b.u32(o);
        for (std::uint32_t i = 0; i < n; i++) {
            out.push_back(ref(o + 4 + 8 * static_cast<std::int64_t>(i)));
        }
        return out;
    }
    std::int64_t sound(const char* name) const {
        const std::uint32_t n = b.u32(mNameTable);
        for (std::uint32_t i = 0; i < n; i++) {
            const std::int64_t at = mNames + b.u32(mNameTable + 4 + 4 * static_cast<std::int64_t>(i));
            if (b.is(at, name) && b.u8(at + static_cast<std::int64_t>(std::strlen(name))) == 0) {
                for (const std::int64_t o : tables[0]) {
                    if (b.u32(o) == i) {
                        return o;
                    }
                }
            }
        }
        damaged("the music is not on the disc");
    }
    /* a file, and the recordings that go with it */
    std::pair<View, View> file(std::uint32_t id) const {
        const std::int64_t place = table(ref(tables[3].at(id) + 0x14)).at(0);
        const std::int64_t group = tables[4].at(b.u32(place));
        const std::int64_t item = table(ref(group + 0x20)).at(b.u32(place + 4));
        return { b.sub(static_cast<std::int64_t>(b.u32(group + 0x10)) + b.u32(item + 4), b.u32(item + 8)),
                 b.sub(static_cast<std::int64_t>(b.u32(group + 0x18)) + b.u32(item + 12), b.u32(item + 16)) };
    }

    View b;
    std::int64_t base;
    std::array<std::vector<std::int64_t>, 5> tables; /* sounds, banks, players, files, groups */

private:
    std::int64_t mNames, mNameTable;
};

struct Wave {
    std::vector<float> pcm;
    int rate = 0;
    bool loop = false;
    std::int64_t loopStart = 0, loopEnd = 0;
};

Wave read_wave(const View& w, std::uint32_t i) {
    const std::int64_t tabl = w.u32(0x10);
    if (i >= w.u32(tabl + 8)) {
        damaged("an instrument has no recording");
    }
    const std::int64_t r = static_cast<std::int64_t>(w.u32(0x18)) + w.u32(tabl + 12 + 12 * static_cast<std::int64_t>(i) + 4);
    const std::int64_t d = r + w.u32(r + 0x10) + 8;
    const int fmt = w.u8(d);
    const std::int64_t channel = d + w.u32(d + w.u32(d + 16));
    const View raw = w.from(r + w.u32(r + 0x18) + 8 + w.u32(channel));
    Wave out;
    out.loop = w.u8(d + 1) != 0;
    out.rate = w.u8(d + 3) << 16 | w.u16(d + 4);
    out.loopStart = w.u32(d + 8), out.loopEnd = w.u32(d + 12);
    const std::int64_t end = out.loopEnd + 1;
    if (fmt != 2) {
        for (std::int64_t k = 0; k < end && k * (fmt + 1) + fmt < static_cast<std::int64_t>(raw.size()); k++) {
            out.pcm.push_back(fmt == 0 ? raw.s8(k) / 128.0f : raw.s16(2 * k) / 32768.0f);
        }
    } else {
        const std::int64_t coefs = d + w.u32(channel + 4);
        int h1 = 0, h2 = 0;
        for (std::int64_t f = 0; f < (end + 15) / 16 && f * 8 < static_cast<std::int64_t>(raw.size()); f++) {
            const int ps = raw.u8(f * 8), scale = 1 << (ps & 15);
            const int c1 = w.s16(coefs + (ps >> 4) * 4), c2 = w.s16(coefs + (ps >> 4) * 4 + 2);
            for (int k = 0; k < 14; k++) {
                const int byte = raw.u8(f * 8 + 1 + k / 2);
                int n = k % 2 == 0 ? byte >> 4 : byte & 15;
                n = n >= 8 ? n - 16 : n;
                const std::int64_t s =
                    (static_cast<std::int64_t>(n) * scale * 2048 + 1024 + static_cast<std::int64_t>(c1) * h1 +
                     static_cast<std::int64_t>(c2) * h2) >> 11;
                h2 = h1;
                h1 = static_cast<int>(std::clamp<std::int64_t>(s, -32768, 32767));
                out.pcm.push_back(static_cast<float>(h1) / 32768.0f);
            }
        }
        auto sample_of = [](std::int64_t n) { return n / 16 * 14 + std::max<std::int64_t>(n % 16 - 2, 0); };
        out.loopStart = sample_of(out.loopStart), out.loopEnd = sample_of(out.loopEnd);
    }
    if (out.pcm.size() < 2) {
        out.pcm.resize(2);
    }
    return out;
}

struct Region {
    int lastKey;
    int wave;
    std::array<int, 4> envelope; /* attack, decay, sustain, release */
    int key, volume, pan;
    double tune;
};

std::vector<std::vector<Region>> read_bank(const View& b) {
    const std::int64_t base = static_cast<std::int64_t>(b.u32(0x10)) + 8;
    std::vector<std::vector<Region>> out;
    auto region = [&](int key, std::uint32_t off) {
        const std::int64_t o = base + off;
        return Region{ key, b.s32(o), { b.u8(o + 4), b.u8(o + 5), b.u8(o + 6), b.u8(o + 7) },
                       b.u8(o + 12), b.u8(o + 13), b.u8(o + 14), b.f32(o + 16) };
    };
    const std::uint32_t n = b.u32(base);
    for (std::uint32_t i = 0; i < n; i++) {
        const std::int64_t r = base + 4 + 8 * static_cast<std::int64_t>(i);
        const int kind = b.u8(r + 1);
        const std::int64_t o = base + b.u32(r + 4);
        std::vector<Region> regions;
        if (kind == 1) {
            regions.push_back(region(127, b.u32(r + 4)));
        } else if (kind == 2) {
            const int count = b.u8(o);
            const std::int64_t rt = base + ((o + 1 + count - base + 3) & ~static_cast<std::int64_t>(3));
            for (int k = 0; k < count; k++) {
                regions.push_back(region(b.u8(o + 1 + k), b.u32(rt + 8 * k + 4)));
            }
        } else if (kind == 3) {
            for (int k = b.u8(o); k <= b.u8(o + 1); k++) {
                regions.push_back(region(k, b.u32(o + 4 + 8 * (k - b.u8(o)) + 4)));
            }
        }
        out.push_back(std::move(regions));
    }
    return out;
}

struct Voice { /* what a part of the song plays with right now */
    int program = 0, volume = 127, expression = 127, pan = 64, bend = 0, bendRange = 2;
    std::array<int, 4> envelope{ -1, -1, -1, -1 };
};

struct Note {
    int tick, key, velocity, length;
    Voice voice;
};

struct Song {
    std::vector<Note> notes;
    std::vector<std::pair<int, int>> tempos;
    int timebase = 48, loopStart = -1, loopEnd = -1;
};

Song read_song(const View& d, std::uint32_t start) {
    struct Part {
        std::int64_t pc;
        int wait = 0, transpose = 0, jumps = 0;
        bool noteWait = true, done = false;
        std::vector<std::int64_t> stack;
        std::vector<std::pair<std::int64_t, int>> loops;
        Voice voice;
    };
    const std::int64_t data = d.u32(0x10), base = data + d.u32(data + 8);
    std::map<int, Part> parts;
    parts[0].pc = base + start;
    std::map<std::int64_t, int> visits;
    Song song;

    for (int tick = 0; tick < 48 * 4 * 400; tick++) {
        std::vector<int> order;
        for (const auto& p : parts) {
            order.push_back(p.first);
        }
        for (const int id : order) {
            Part& t = parts[id];
            auto u24 = [&](std::int64_t o) { return static_cast<std::int64_t>(d.u8(o) << 16 | d.u8(o + 1) << 8 | d.u8(o + 2)); };
            auto length = [&] {
                int v = 0, c;
                do {
                    c = d.u8(t.pc++);
                    v = v << 7 | (c & 0x7F);
                } while (c & 0x80);
                return v;
            };
            for (int steps = 0; !t.done && t.wait == 0; steps++) {
                if (steps > 100000) {
                    damaged("the music never goes on");
                }
                if (id == 0) {
                    visits.emplace(t.pc, tick);
                }
                const int op = d.u8(t.pc++);
                if (op < 0x80) {
                    const int velocity = d.u8(t.pc++), len = length();
                    song.notes.push_back({ tick, op + t.transpose, velocity, len, t.voice });
                    if (t.noteWait) {
                        t.wait = len;
                    }
                } else if (op == 0x80) {
                    t.wait = length();
                } else if (op == 0x81) {
                    t.voice.program = length();
                } else if (op == 0x88) {
                    const int n = d.u8(t.pc);
                    Part part{};
                    part.pc = base + u24(t.pc + 1);
                    t.pc += 4;
                    parts[n] = std::move(part);
                } else if (op == 0x89) {
                    t.pc = base + u24(t.pc);
                    t.jumps++;
                    if (id == 0 && song.loopEnd < 0) {
                        const auto it = visits.find(t.pc);
                        song.loopEnd = tick;
                        song.loopStart = it != visits.end() ? it->second : 0;
                    }
                    t.done = t.jumps > 2;
                } else if (op == 0x8A) {
                    t.stack.push_back(t.pc + 3);
                    t.pc = base + u24(t.pc);
                } else if (op == 0xFD) {
                    if (t.stack.empty()) {
                        damaged("the music is broken");
                    }
                    t.pc = t.stack.back();
                    t.stack.pop_back();
                } else if (op == 0xFE) {
                    t.pc += 2;
                } else if (op == 0xB0) {
                    song.timebase = std::max<int>(d.u8(t.pc++), 1);
                } else if (op >= 0xC0 && op <= 0xDF) {
                    const int v = d.u8(t.pc++), s = v > 127 ? v - 256 : v;
                    switch (op) {
                        case 0xC0: t.voice.pan = v; break;
                        case 0xC1: t.voice.volume = v; break;
                        case 0xC3: t.transpose = s; break;
                        case 0xC4: t.voice.bend = s; break;
                        case 0xC5: t.voice.bendRange = v; break;
                        case 0xC7: t.noteWait = v != 0; break;
                        case 0xD0: case 0xD1: case 0xD2: case 0xD3: t.voice.envelope[op - 0xD0] = v; break;
                        case 0xD4: t.loops.emplace_back(t.pc, v); break;
                        case 0xD5: t.voice.expression = v; break;
                        default: break; /* vibrato and echo */
                    }
                } else if (op == 0xE0 || op == 0xE1 || op == 0xE3) {
                    if (op == 0xE1) {
                        song.tempos.emplace_back(tick, std::max<int>(d.s16(t.pc), 1));
                    }
                    t.pc += 2;
                } else if (op == 0xFC) {
                    if (!t.loops.empty()) {
                        auto& loop = t.loops.back();
                        if (loop.second == 0 || --loop.second > 0) {
                            t.pc = loop.first;
                        } else {
                            t.loops.pop_back();
                        }
                    }
                } else {
                    t.done = true;
                }
            }
            if (t.wait > 0) {
                t.wait--;
            }
        }
        if (std::all_of(parts.begin(), parts.end(), [](const auto& p) { return p.second.done; })) {
            break;
        }
    }
    return song;
}

double loudness(int v) {
    return (v / 127.0) * (v / 127.0);
}

void write_music(const Bytes& archiveBytes, const std::filesystem::path& path, const Progress& progress) {
    const SoundArchive archive(archiveBytes);
    const View& b = archive.b;
    const std::int64_t sound = archive.sound("BGM_CAFE");
    const std::int64_t detail = archive.ref(sound + 0x18);
    const Song song = read_song(archive.file(b.u32(sound + 4)).first, b.u32(detail));
    const auto bankFile = archive.file(b.u32(archive.tables[1].at(b.u32(detail + 4)) + 4));
    const auto bank = read_bank(bankFile.first);
    std::map<int, Wave> waves;
    if (song.notes.empty() || song.loopEnd <= song.loopStart) {
        damaged("the music is empty");
    }

    auto time_at = [&](int tick) {
        double t = 0.0;
        int last = 0, bpm = 120;
        for (const auto& [at, tempo] : song.tempos) {
            if (at > tick) {
                break;
            }
            t += (at - last) * 60.0 / (static_cast<double>(bpm) * song.timebase);
            last = at, bpm = tempo;
        }
        return t + (tick - last) * 60.0 / (static_cast<double>(bpm) * song.timebase);
    };
    auto fall = [](int x) { return x == 127 ? 0xFFFF : x == 126 ? 0x3C00 : x < 50 ? x * 2 + 1 : 0x1E00 / (126 - x); };

    int lastTick = 0;
    for (const auto& n : song.notes) {
        lastTick = std::max(lastTick, n.tick + n.length);
    }
    const auto total = static_cast<std::int64_t>((time_at(lastTick) + 6.0) * Rate);
    if (total > static_cast<std::int64_t>(Rate) * 60 * 20) {
        damaged("the music is too long");
    }
    std::vector<float> mix(static_cast<std::size_t>(total) * 2);
    for (const auto& note : song.notes) {
        if (progress.cancelRequested) {
            throw ConvertError(Result::Canceled, "");
        }
        if (static_cast<std::size_t>(note.voice.program) >= bank.size() || bank[note.voice.program].empty()) {
            continue;
        }
        const auto& regions = bank[note.voice.program];
        const auto it = std::find_if(regions.begin(), regions.end(), [&](const Region& r) { return note.key <= r.lastKey; });
        const Region& region = it != regions.end() ? *it : regions.back();
        auto wave = waves.find(region.wave);
        if (wave == waves.end()) {
            wave = waves.emplace(region.wave, read_wave(bankFile.second, static_cast<std::uint32_t>(region.wave))).first;
        }
        const Wave& w = wave->second;
        const auto size = static_cast<std::int64_t>(w.pcm.size());
        std::array<int, 4> envelope = region.envelope;
        for (int i = 0; i < 4; i++) {
            if (note.voice.envelope[i] >= 0) {
                envelope[i] = note.voice.envelope[i];
            }
        }
        const double bend = note.voice.bend * note.voice.bendRange / 127.0;
        const double ratio = std::pow(2.0, (note.key - region.key + bend) / 12.0) * region.tune * w.rate / Rate;
        const auto from = static_cast<std::int64_t>(time_at(note.tick) * Rate);
        auto off = static_cast<std::int64_t>((time_at(note.tick + note.length) - time_at(note.tick)) * Rate);
        if (note.length == 0) {
            off = static_cast<std::int64_t>(static_cast<double>(size) / ratio) + 1;
        }
        const std::int64_t n = std::min(total - from, off + Rate * 8);

        const double pan = std::clamp(region.pan - 64 + (note.voice.pan - 64), -64, 63) / 127.0 + 0.5;
        const double amp = loudness(note.velocity) * loudness(note.voice.volume) * loudness(note.voice.expression) *
                           loudness(region.volume);
        const auto left = static_cast<float>(std::cos(pan * Pi / 2)), right = static_cast<float>(std::sin(pan * Pi / 2));

        /* the envelope, in the steps of the console's sound library */
        constexpr double Silence = -92544.0;
        constexpr int AttackTable[] = { 0, 1, 5, 14, 26, 38, 51, 63, 73, 84, 92, 100, 109, 116, 123, 127, 132, 137, 143 };
        const int attack = envelope[0] >= 109 ? AttackTable[std::min(127 - envelope[0], 18)] : 255 - envelope[0];
        const double sustain = envelope[2] >= 127 ? 0.0
                               : envelope[2] == 0
                                   ? Silence
                                   : std::max(Silence, std::trunc(20 * std::log10(loudness(envelope[2])) * 10 * 128));
        const std::int64_t loopEnd = std::min(w.loopEnd, size - 1);
        const bool looped = w.loop && loopEnd > w.loopStart;
        constexpr int Step = 96;
        double level = Silence;
        int phase = 0;
        for (std::int64_t k = 0; k < n; k += Step) {
            if (k >= off && phase < 2) {
                phase = 2;
            }
            if (phase == 0) {
                level = level * attack / 256.0;
                if (envelope[0] == 127 || level > -1) {
                    level = 0.0, phase = 1;
                }
            } else if (phase == 1) {
                level = std::max(level - fall(envelope[1]), sustain);
            } else {
                level -= fall(envelope[3]);
            }
            if (level <= Silence) {
                break;
            }
            const auto gain = static_cast<float>(std::pow(10.0, level / 1280.0 / 20.0));
            for (std::int64_t s = k; s < std::min(k + Step, n); s++) {
                double pos = static_cast<double>(s) * ratio;
                if (looped) {
                    if (pos > static_cast<double>(loopEnd)) {
                        pos = w.loopStart + std::fmod(pos - w.loopStart, static_cast<double>(loopEnd - w.loopStart));
                    }
                } else if (pos >= static_cast<double>(size - 1)) {
                    break;
                } else {
                    pos = std::min(pos, static_cast<double>(size - 2));
                }
                const auto i = static_cast<std::int64_t>(pos);
                const auto part = static_cast<float>(pos - static_cast<double>(i));
                const float v = (w.pcm[i] * (1 - part) + w.pcm[std::min(i + 1, size - 1)] * part) * gain *
                                static_cast<float>(amp);
                mix[(from + s) * 2] += v * left;
                mix[(from + s) * 2 + 1] += v * right;
            }
        }
    }

    /* the beginning, then the part that repeats as it sounds the second time around */
    const auto ls = static_cast<std::int64_t>(time_at(song.loopStart) * Rate);
    const auto le = static_cast<std::int64_t>(time_at(song.loopEnd) * Rate);
    if (le + (le - ls) > total) {
        damaged("the music is too short");
    }
    std::vector<float> out(mix.begin(), mix.begin() + ls * 2);
    out.insert(out.end(), mix.begin() + le * 2, mix.begin() + (le + (le - ls)) * 2);
    float peak = 1e-6f;
    for (float v : out) {
        peak = std::max(peak, std::fabs(v));
    }
    Writer w;
    const auto bytes = static_cast<std::uint32_t>(out.size() * 2);
    w.magic("RIFF"), w.u32(36 + bytes), w.magic("WAVE"), w.magic("fmt "), w.u32(16);
    w.u16(1), w.u16(2), w.u32(Rate), w.u32(Rate * 4), w.u16(4), w.u16(16);
    w.magic("data"), w.u32(bytes);
    for (float v : out) {
        w.u16(static_cast<int>(v / peak * 0.6f * 32767.0f));
    }
    w.save(path);
    Writer loop;
    const std::string text = std::to_string(ls) + "\n";
    loop.raw(text.data(), text.size());
    loop.save(std::filesystem::path(path) += ".loop");
}

} // namespace

bool is_ready(const std::filesystem::path& dir) {
    std::ifstream f(dir / "version.txt");
    int version = 0;
    return f >> version && version == DataVersion;
}

Result convert(const std::string& cityFolkDisc, const std::string& gameDisc, const std::filesystem::path& outputDir,
               Progress& progress, std::string& message) {
    const auto step = [&progress](int percent) {
        progress.percent = percent;
        if (progress.cancelRequested) {
            throw ConvertError(Result::Canceled, "");
        }
    };
    try {
        Disc disc(cityFolkDisc, Result::CannotOpen);
        if (disc.id() != "RUUE01") {
            message = disc.id();
            return Result::WrongGame;
        }
        Bytes rel;
        {
            Disc game(gameDisc, Result::NeedsGameDisc);
            if (game.id().substr(0, 4) != "GAFE") {
                return Result::NeedsGameDisc;
            }
            rel = yaz0(game.read("foresta.rel.szs"));
        }
        std::error_code ec;
        std::filesystem::remove(outputDir / "version.txt", ec); /* only a finished one counts */
        step(5);

        constexpr struct { const char *file, *path, *texture, *palette; } Sky[] = {
            { "cloud.tga", "Sky/bg_cloud.brres", "tex_cloud", nullptr },
            { "star.tga", "Sky/bg_star.brres", "tex_star", nullptr },
            { "moon.tga", "Sky/bg_moon.brres", "tex_moon", "pl_moon" },
        };
        for (const auto& s : Sky) {
            const Brres file(disc.read(s.path));
            Palette pal;
            if (s.palette != nullptr) {
                pal = read_palette(file.b, file.palettes().get(s.palette));
            }
            Image im;
            if (!read_texture(file.b, file.textures().get(s.texture), &pal, im)) {
                damaged("a picture is of an unknown kind");
            }
            write_tga(outputDir / s.file, im);
        }
        step(10);
        write_room(Brres(disc.read("BgData/BgModel/233.brres")), "idr_ms_astro", outputDir / "rooms/idr_ms_astro.cfroom");
        step(20);
        write_room(Brres(disc.read("BgData/BgModel/234.brres")), "idr_cafe", outputDir / "rooms/idr_cafe.cfroom");
        step(30);
        write_lines(disc.read("Script/ENG/npc_SP/NPC_hu-ko.bmg"), outputDir / "celeste.msg");
        write_lines(disc.read("Script/ENG/npc_SP/NPC_master.bmg"), outputDir / "brewster.msg");
        write_celeste(Brres(disc.read("Npc/Special/Model/14.brres")), rel, outputDir / "celeste.tex");
        step(45);

        const Brres brewster(disc.read("Npc/Special/Model/23.brres"));
        write_character(brewster, "pge", nullptr, outputDir / "chars/brewster.cfchar");
        constexpr struct { const char *path, *model, *file, *leaveOut; } Things[] = {
            { "Rmobj/obj_cafe3.brres", "obj_cafe3", "cup_coffee", nullptr },
            { "Rmobj/obj_cafe6.brres", "obj_cafe6", "cup_milk", nullptr },
            { "Rmobj/obj_cafe3.brres", "obj_cafe3", "cup_empty", "m_cff" }, /* the same without its coffee */
            { "Rmobj/obj_cafe4.brres", "obj_cafe4", "saucer", nullptr },
            { "Rmobj/obj_cafe5.brres", "obj_cafe5", "pot", nullptr },
            { "Rmobj/obj_cafe1.brres", "obj_cafe1", "polish_cup", nullptr },
            { "Rmobj/obj_cafe2.brres", "obj_cafe2", "duster", nullptr },
        };
        for (const auto& t : Things) {
            write_character(Brres(disc.read(t.path)), t.model, t.leaveOut,
                            outputDir / "chars" / (std::string(t.file) + ".cfchar"));
        }
        step(50);
        {
            const Brres archive(disc.read("Anm/Anm.brcha"));
            write_roost(disc, brewster, archive, outputDir / "anims/roost.cfanim");
            write_player(archive, outputDir / "anims/player.cfpanm");
        }
        step(60);
        const Bytes sounds = disc.read("Sound/rv_forest.brsar");
        step(80);
        write_music(sounds, outputDir / "music/roost.wav", progress);

        Writer version;
        const std::string text = std::to_string(DataVersion) + "\n";
        version.raw(text.data(), text.size());
        version.save(outputDir / "version.txt");
        progress.percent = 100;
        return Result::Success;
    } catch (const ConvertError& e) {
        message = e.what();
        return e.result;
    } catch (const std::exception& e) {
        message = e.what();
        return Result::Damaged;
    }
}

} // namespace acgc::cityfolk
