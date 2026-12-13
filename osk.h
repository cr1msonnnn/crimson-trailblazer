// Reads the cursor images out of an osu! skin (.osk, which is a zip file).
// Portable C++ with no libraries. Skins are downloads from strangers, so every
// size and offset in the file is checked before it is used.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace osk {

constexpr size_t kMaxImage = 16u << 20;   // bytes, packed or unpacked
constexpr uint32_t kMaxSide = 4096;       // pixels

struct Image {
    std::string file;  // "cursor.png", "cursor@2x.png", ... or empty if absent
    std::vector<uint8_t> data;
};

struct Result {
    Image cursor, trail;
    std::string error;  // empty on success
};

namespace detail {

inline uint32_t u16(const uint8_t* p) { return p[0] | p[1] << 8; }
inline uint32_t u32(const uint8_t* p) { return u16(p) | u16(p + 2) << 16; }

// --- DEFLATE (RFC 1951) ---
struct Bits {
    const uint8_t* p;
    size_t n, pos = 0;
    uint32_t buf = 0;
    int count = 0;
    bool bad = false;
    unsigned get(int need) {
        while (count < need) {
            if (pos >= n) { bad = true; return 0; }
            buf |= (uint32_t)p[pos++] << count;
            count += 8;
        }
        unsigned v = buf & ((1u << need) - 1);
        buf >>= need;
        count -= need;
        return v;
    }
};

struct Huffman {
    uint16_t count[16];
    uint16_t symbol[288];
    bool build(const uint8_t* lengths, int n) {
        for (uint16_t& c : count) c = 0;
        for (int i = 0; i < n; ++i) count[lengths[i]]++;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left = left * 2 - count[len];
            if (left < 0) return false;  // more codes than bits allow
        }
        uint16_t offset[16] = {};
        for (int len = 1; len < 15; ++len) offset[len + 1] = offset[len] + count[len];
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offset[lengths[i]]++] = (uint16_t)i;
        return true;
    }
    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= (int)b.get(1);
            if (b.bad) return -1;
            if (code - first < count[len]) return symbol[index + code - first];
            index += count[len];
            first = (first + count[len]) * 2;
            code *= 2;
        }
        return -1;
    }
};

// Unpacks exactly `size` bytes, or fails.
inline bool inflate(const uint8_t* src, size_t n, size_t size, std::vector<uint8_t>& out) {
    static const uint16_t lenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10,  11,  13,  15,  17,  19,  23, 27,
                                         31, 35, 43, 51, 59, 67, 83, 99,  115, 131, 163, 195, 227, 258};
    static const uint8_t lenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t distBase[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                          33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                          1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t distExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                          6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    Bits b{src, n};
    out.clear();
    out.reserve(size);
    for (bool last = false; !last;) {
        last = b.get(1) != 0;
        unsigned type = b.get(2);
        if (b.bad || type == 3) return false;
        if (type == 0) {  // stored
            b.buf = 0;
            b.count = 0;
            if (b.n - b.pos < 4) return false;
            uint32_t len = u16(b.p + b.pos), inverse = u16(b.p + b.pos + 2);
            b.pos += 4;
            if (len != (inverse ^ 0xFFFF) || b.n - b.pos < len || size - out.size() < len)
                return false;
            out.insert(out.end(), b.p + b.pos, b.p + b.pos + len);
            b.pos += len;
            continue;
        }
        Huffman lit, dist;
        uint8_t lengths[320] = {};
        int nlit = 288, ndist = 30;
        if (type == 1) {  // fixed codes
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (int i = 0; i < 30; ++i) lengths[288 + i] = 5;
        } else {  // dynamic codes
            nlit = (int)b.get(5) + 257;
            ndist = (int)b.get(5) + 1;
            int ncode = (int)b.get(4) + 4;
            if (nlit > 286 || ndist > 30) return false;
            uint8_t codeLengths[19] = {};
            for (int i = 0; i < ncode; ++i) codeLengths[order[i]] = (uint8_t)b.get(3);
            Huffman codes;
            if (b.bad || !codes.build(codeLengths, 19)) return false;
            for (int i = 0; i < nlit + ndist;) {
                int s = codes.decode(b);
                if (s < 0) return false;
                if (s < 16) { lengths[i++] = (uint8_t)s; continue; }
                if (s == 16 && i == 0) return false;
                uint8_t value = s == 16 ? lengths[i - 1] : 0;
                int repeat = s == 16 ? 3 + (int)b.get(2) : s == 17 ? 3 + (int)b.get(3)
                                                                   : 11 + (int)b.get(7);
                if (b.bad || i + repeat > nlit + ndist) return false;
                while (repeat--) lengths[i++] = value;
            }
        }
        if (!lit.build(lengths, nlit) || !dist.build(lengths + nlit, ndist)) return false;
        for (;;) {
            int s = lit.decode(b);
            if (s < 0) return false;
            if (s == 256) break;
            if (s < 256) {
                if (out.size() >= size) return false;
                out.push_back((uint8_t)s);
                continue;
            }
            s -= 257;
            if (s >= 29) return false;
            size_t len = lenBase[s] + b.get(lenExtra[s]);
            int d = dist.decode(b);
            if (d < 0 || d >= 30) return false;
            size_t back = distBase[d] + b.get(distExtra[d]);
            if (b.bad || back > out.size() || size - out.size() < len) return false;
            while (len--) out.push_back(out[out.size() - back]);
        }
    }
    return out.size() == size;
}

inline uint32_t crc32(const std::vector<uint8_t>& data) {
    uint32_t c = 0xFFFFFFFFu;
    for (uint8_t byte : data) {
        c ^= byte;
        for (int i = 0; i < 8; ++i) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

// --- zip ---
struct Entry {
    std::string name;  // lower case, forward slashes
    uint32_t flags, method, crc, packed, size, offset;
};

inline bool readAt(FILE* f, long fileSize, uint32_t offset, size_t n, std::vector<uint8_t>& out) {
    if (offset > (uint32_t)fileSize || n > (size_t)((uint32_t)fileSize - offset)) return false;
    out.resize(n);
    return std::fseek(f, (long)offset, SEEK_SET) == 0 && std::fread(out.data(), 1, n, f) == n;
}

inline bool listEntries(FILE* f, long fileSize, std::vector<Entry>& entries) {
    if (fileSize < 22) return false;
    // The end record is last, followed only by a comment of up to 64 KB.
    size_t tail = std::min<size_t>((size_t)fileSize, 22 + 65535);
    std::vector<uint8_t> end, dir;
    if (!readAt(f, fileSize, (uint32_t)(fileSize - (long)tail), tail, end)) return false;
    size_t at = tail - 22;
    while (u32(&end[at]) != 0x06054b50 || at + 22 + u16(&end[at + 20]) > tail) {
        if (at == 0) return false;
        --at;
    }
    uint32_t count = u16(&end[at + 10]), bytes = u32(&end[at + 12]), start = u32(&end[at + 16]);
    if (bytes > (16u << 20) || !readAt(f, fileSize, start, bytes, dir)) return false;
    size_t p = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (dir.size() - p < 46 || u32(&dir[p]) != 0x02014b50) return false;
        size_t nameLen = u16(&dir[p + 28]);
        size_t total = 46 + nameLen + u16(&dir[p + 30]) + u16(&dir[p + 32]);
        if (dir.size() - p < total) return false;
        Entry e{std::string((const char*)&dir[p + 46], nameLen), u16(&dir[p + 8]), u16(&dir[p + 10]),
                u32(&dir[p + 16]), u32(&dir[p + 20]), u32(&dir[p + 24]), u32(&dir[p + 42])};
        for (char& c : e.name) {
            if (c == '\\') c = '/';
            else if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        }
        entries.push_back(std::move(e));
        p += total;
    }
    return true;
}

// The folder holding the skin: normally the top of the zip, but some skins are
// zipped with their folder. Deeper folders hold spares, which are ignored.
inline std::string skinRoot(const std::vector<Entry>& entries) {
    std::string folder;
    bool shared = true;
    for (const Entry& e : entries) {
        if (e.name == "skin.ini" || e.name == "cursor.png" || e.name == "cursor@2x.png" ||
            e.name == "cursortrail.png" || e.name == "cursortrail@2x.png")
            return "";
        if (e.name.compare(0, 9, "__macosx/") == 0) continue;
        std::string first = e.name.substr(0, e.name.find('/') + 1);
        if (first.empty() || (!folder.empty() && first != folder)) shared = false;
        folder = first;
    }
    return shared ? folder : "";
}

inline bool extract(FILE* f, long fileSize, const Entry& e, std::vector<uint8_t>& out,
                    std::string& error) {
    if (e.flags & 1) { error = "the skin is password protected"; return false; }
    if (e.method != 0 && e.method != 8) { error = "unsupported zip compression"; return false; }
    if (e.size > kMaxImage || e.packed > kMaxImage) { error = "an image is too large"; return false; }
    std::vector<uint8_t> head, packed;
    error = "the file is damaged";
    if (!readAt(f, fileSize, e.offset, 30, head) || u32(head.data()) != 0x04034b50) return false;
    uint32_t data = e.offset + 30 + u16(&head[26]) + u16(&head[28]);
    if (!readAt(f, fileSize, data, e.packed, packed)) return false;
    if (e.method == 0) out = std::move(packed);
    else if (!inflate(packed.data(), packed.size(), e.size, out)) return false;
    if (out.size() != e.size || crc32(out) != e.crc) return false;

    static const uint8_t png[8] = {137, 'P', 'N', 'G', '\r', '\n', 26, '\n'};
    if (out.size() < 24 || !std::equal(png, png + 8, out.begin())) {
        error = "an image is not a PNG";
        return false;
    }
    auto big = [&](int i) {
        return (uint32_t)out[i] << 24 | out[i + 1] << 16 | out[i + 2] << 8 | out[i + 3];
    };
    uint32_t w = big(16), h = big(20);
    if (!w || !h || w > kMaxSide || h > kMaxSide) { error = "an image is too large"; return false; }
    error.clear();
    return true;
}

}  // namespace detail

// Takes cursor and cursortrail from the skin, preferring the @2x versions.
inline Result read(FILE* f) {
    Result result;
    long size = -1;
    if (std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
    std::vector<detail::Entry> entries;
    if (size < 0 || !detail::listEntries(f, size, entries)) {
        result.error = "this is not a readable .osk (zip) file";
        return result;
    }
    const std::string root = detail::skinRoot(entries);
    auto take = [&](const char* base, Image& image) {
        for (const char* suffix : {"@2x.png", ".png"}) {
            std::string file = std::string(base) + suffix;
            for (const detail::Entry& e : entries) {
                if (e.name != root + file) continue;
                if (detail::extract(f, size, e, image.data, result.error)) image.file = file;
                return;
            }
        }
    };
    take("cursor", result.cursor);
    if (result.error.empty()) take("cursortrail", result.trail);
    if (result.error.empty() && result.cursor.file.empty() && result.trail.file.empty())
        result.error = "the skin has no cursor.png or cursortrail.png";
    return result;
}

}  // namespace osk
