#include "core/zip.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>

namespace catui {
namespace {

constexpr uint32_t kLocal = 0x04034b50, kCentral = 0x02014b50, kEnd = 0x06054b50, kEnd64 = 0x06064b50, kFind64 = 0x07064b50;
constexpr uint64_t kBig = 0xffffffffu;
constexpr uint16_t kUtf8 = 1 << 11, kStored = 0, kDeflated = 8;
constexpr size_t kChunk = 256 * 1024, kWindow = 32768;

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t size) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            t[i] = i;
            for (int k = 0; k < 8; ++k) t[i] = t[i] & 1 ? 0xedb88320u ^ t[i] >> 1 : t[i] >> 1;
        }
        return t;
    }();
    crc = ~crc;
    while (size--) crc = table[(crc ^ *data++) & 255] ^ crc >> 8;
    return ~crc;
}

uint64_t number(const std::string& b, size_t at, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes && at + size_t(i) < b.size(); ++i) v |= uint64_t(uint8_t(b[at + size_t(i)])) << 8 * i;
    return v;
}
void put(std::string& b, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) b += char(v >> 8 * i);
}

int64_t from_dos(uint32_t v) {
    std::tm t{};
    t.tm_sec = int(v & 31) * 2, t.tm_min = int(v >> 5 & 63), t.tm_hour = int(v >> 11 & 31);
    t.tm_mday = int(v >> 16 & 31), t.tm_mon = int(v >> 21 & 15) - 1, t.tm_year = int(v >> 25) + 80, t.tm_isdst = -1;
    return int64_t(std::mktime(&t));
}
uint32_t to_dos(int64_t time) {
    const std::time_t at = std::time_t(time);
    const std::tm* t = std::localtime(&at);
    if (!t || t->tm_year < 80) return 1 << 21 | 1 << 16;
    return uint32_t(t->tm_year - 80) << 25 | uint32_t(t->tm_mon + 1) << 21 | uint32_t(t->tm_mday) << 16 | uint32_t(t->tm_hour) << 11 | uint32_t(t->tm_min) << 5 | uint32_t(t->tm_sec / 2);
}

bool is_utf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i++]);
        int more = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
        if (more < 0) return false;
        for (; more > 0; --more)
            if (i >= s.size() || uint8_t(s[i++]) >> 6 != 2) return false;
    }
    return true;
}
// Old zips have names in the code page of whoever made them. Latin 1 is the closest guess.
std::string to_utf8(const std::string& s) {
    if (is_utf8(s)) return s;
    std::string out;
    for (const char c : s)
        if (uint8_t(c) < 0x80) out += c;
        else out += char(0xc0 | uint8_t(c) >> 6), out += char(0x80 | (uint8_t(c) & 63));
    return out;
}

constexpr uint16_t kLengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLengthMore[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kFarBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kFarMore[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

struct Huffman {
    std::array<uint16_t, 16> count{};
    std::array<uint16_t, 288> symbol{};
    void make(const uint8_t* lengths, int n) {
        count.fill(0);
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        std::array<uint16_t, 16> at{};
        for (size_t i = 1; i < 15; ++i) at[i + 1] = uint16_t(at[i] + count[i]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[at[lengths[i]]++] = uint16_t(i);
    }
};

class Inflate {
public:
    Inflate(std::ifstream& in, uint64_t packed, const std::function<bool(const uint8_t*, size_t)>& out) : in_(in), left_(packed), out_(out), window_(kWindow * 2), buffer_(kChunk) {}
    bool run() {
        for (bool last = false; !last && ok_;) {
            last = bits(1);
            const uint32_t kind = bits(2);
            if (kind == 0) stored();
            else if (kind == 1) fixed();
            else if (kind == 2) dynamic();
            else ok_ = false;
        }
        return ok_ && flush();
    }

private:
    int byte() {
        if (at_ == size_) {
            size_ = size_t(std::min<uint64_t>(left_, buffer_.size())), at_ = 0;
            in_.read(reinterpret_cast<char*>(buffer_.data()), std::streamsize(size_));
            if (!size_ || size_t(in_.gcount()) != size_) return size_ = 0, ok_ = false, 0;
            left_ -= size_;
        }
        return buffer_[at_++];
    }
    uint32_t bits(int n) {
        while (have_ < n && ok_) hold_ |= uint32_t(byte()) << have_, have_ += 8;
        const uint32_t v = hold_ & ((1u << n) - 1);
        hold_ >>= n, have_ -= n;
        return v;
    }
    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (size_t length = 1; length < 16 && ok_; ++length) {
            code |= int(bits(1));
            const int count = h.count[length];
            if (code - count < first) return h.symbol[size_t(index + code - first)];
            index += count, first = (first + count) << 1, code <<= 1;
        }
        return ok_ = false, 0;
    }
    bool flush() {
        if (pos_ > sent_ && ok_) ok_ = out_(window_.data() + sent_, pos_ - sent_);
        sent_ = pos_;
        return ok_;
    }
    void write(uint8_t c) {
        if (pos_ == window_.size()) flush(), std::memcpy(window_.data(), window_.data() + kWindow, kWindow), pos_ = sent_ = kWindow;
        window_[pos_++] = c, ++total_;
    }
    void stored() {
        hold_ = 0, have_ = 0;
        const uint32_t size = bits(16), check = bits(16);
        if ((size ^ check) != 0xffff) ok_ = false;
        for (uint32_t i = 0; i < size && ok_; ++i) write(uint8_t(byte()));
    }
    void fixed() {
        uint8_t lengths[288];
        for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        literals_.make(lengths, 288);
        std::fill_n(lengths, 30, uint8_t(5));
        far_.make(lengths, 30), codes();
    }
    void dynamic() {
        static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = int(bits(5)) + 257, fars = int(bits(5)) + 1, count = int(bits(4)) + 4;
        uint8_t lengths[320] = {};
        if (literals > 286 || fars > 30) return void(ok_ = false);
        for (int i = 0; i < count; ++i) lengths[kOrder[i]] = uint8_t(bits(3));
        Huffman h;
        h.make(lengths, 19);
        std::fill_n(lengths, 19, uint8_t(0));
        for (int i = 0; i < literals + fars && ok_;) {
            const int s = decode(h);
            if (s < 16) {
                lengths[i++] = uint8_t(s);
                continue;
            }
            if (s == 16 && !i) return void(ok_ = false);
            const uint8_t like = s == 16 ? lengths[i - 1] : uint8_t(0);
            int times = s == 16 ? 3 + int(bits(2)) : s == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
            if (i + times > literals + fars) return void(ok_ = false);
            while (times--) lengths[i++] = like;
        }
        literals_.make(lengths, literals), far_.make(lengths + literals, fars), codes();
    }
    void codes() {
        while (ok_) {
            const int s = decode(literals_);
            if (s == 256) return;
            if (s < 256) {
                write(uint8_t(s));
                continue;
            }
            const size_t l = size_t(s - 257);
            if (l >= 29) return void(ok_ = false);
            int length = kLengthBase[l] + int(bits(kLengthMore[l]));
            const size_t d = size_t(decode(far_));
            if (d >= 30) return void(ok_ = false);
            const size_t far = kFarBase[d] + bits(kFarMore[d]);
            if (far > total_) return void(ok_ = false);
            for (; length > 0 && ok_; --length) {
                if (pos_ == window_.size()) flush(), std::memcpy(window_.data(), window_.data() + kWindow, kWindow), pos_ = sent_ = kWindow;
                window_[pos_] = window_[pos_ - far], ++pos_, ++total_;
            }
        }
    }

    std::ifstream& in_;
    uint64_t left_, total_ = 0;
    const std::function<bool(const uint8_t*, size_t)>& out_;
    std::vector<uint8_t> window_, buffer_;
    size_t at_ = 0, size_ = 0, pos_ = 0, sent_ = 0;
    uint32_t hold_ = 0;
    int have_ = 0;
    bool ok_ = true;
    Huffman literals_, far_;
};

// Fixed codes and one try per match: most of what is packed here is already compressed.
class Deflate {
public:
    explicit Deflate(std::ofstream& out) : out_(out), head_(1 << 15, 0) {}
    void block(const uint8_t* data, size_t size, bool last) {
        // Offset by 1 in head_, where 0 is an empty place.
        const size_t from = past_.size();
        past_.insert(past_.end(), data, data + size);
        const size_t was = packed_.size();
        const uint64_t hold = hold_;
        const int have = have_;
        bits(last, 1), bits(1, 2);
        for (size_t i = from; i < past_.size();) {
            size_t length = 0, far = 0;
            if (i + 4 <= past_.size()) {
                uint32_t next;
                std::memcpy(&next, &past_[i], 4);
                uint32_t& place = head_[next * 2654435761u >> 17];
                if (place && i - (place - 1) <= kWindow) {
                    const size_t at = place - 1, most = std::min<size_t>(258, past_.size() - i);
                    while (length < most && past_[at + length] == past_[i + length]) ++length;
                    far = i - at;
                }
                place = uint32_t(i + 1);
            }
            if (length < 4) literal(past_[i++]);
            else match(int(length), int(far)), i += length;
        }
        literal(256);
        if (packed_.size() - was > size + 8) {
            packed_.resize(was), hold_ = hold, have_ = have;
            stored(data, size, last);
        }
        if (last) align();
        out_.write(packed_.data(), std::streamsize(packed_.size())), sent_ += packed_.size(), packed_.clear();
        if (past_.size() > kWindow) {
            const uint32_t gone = uint32_t(past_.size() - kWindow);
            past_.erase(past_.begin(), past_.begin() + long(gone));
            for (uint32_t& p : head_) p = p > gone ? p - gone : 0;
        }
    }
    uint64_t sent() const { return sent_; }

private:
    void bits(uint32_t v, int n) {
        hold_ |= uint64_t(v) << have_, have_ += n;
        while (have_ >= 8) packed_ += char(hold_), hold_ >>= 8, have_ -= 8;
    }
    void align() {
        if (have_) bits(0, 8 - have_);
    }
    void code(uint32_t v, int n) {
        uint32_t turned = 0;
        for (int i = 0; i < n; ++i) turned |= (v >> i & 1) << (n - 1 - i);
        bits(turned, n);
    }
    void literal(int s) {
        if (s < 144) code(uint32_t(0x30 + s), 8);
        else if (s < 256) code(uint32_t(0x190 + s - 144), 9);
        else if (s < 280) code(uint32_t(s - 256), 7);
        else code(uint32_t(0xc0 + s - 280), 8);
    }
    void match(int length, int far) {
        const int l = int(std::upper_bound(kLengthBase, kLengthBase + 29, length) - kLengthBase) - 1, d = int(std::upper_bound(kFarBase, kFarBase + 30, far) - kFarBase) - 1;
        literal(257 + l), bits(uint32_t(length - kLengthBase[l]), kLengthMore[l]);
        code(uint32_t(d), 5), bits(uint32_t(far - kFarBase[d]), kFarMore[d]);
    }
    void stored(const uint8_t* data, size_t size, bool last) {
        for (size_t at = 0; at < size || !at;) {
            const size_t n = std::min<size_t>(65535, size - at);
            bits(last && at + n == size, 1), bits(0, 2), align();
            bits(uint32_t(n), 16), bits(uint32_t(~n & 0xffff), 16);
            packed_.append(reinterpret_cast<const char*>(data + at), n);
            if (!n) break;
            at += n;
        }
    }

    std::ofstream& out_;
    std::vector<uint8_t> past_;
    std::vector<uint32_t> head_;
    std::string packed_;
    uint64_t hold_ = 0, sent_ = 0;
    int have_ = 0;
};

std::string read_at(std::ifstream& in, uint64_t at, size_t size) {
    std::string out(size, '\0');
    in.clear(), in.seekg(std::streamoff(at)), in.read(out.data(), std::streamsize(size));
    out.resize(size_t(in.gcount()));
    return out;
}

}  // namespace

std::optional<std::vector<ZipEntry>> read_zip(const fs::path& file) {
    std::error_code ec;
    const uint64_t whole = fs::file_size(file, ec);
    std::ifstream in(file, std::ios::binary);
    if (ec || !in || whole < 22) return {};
    const uint64_t tail_at = whole - std::min<uint64_t>(whole, 65535 + 22);
    const std::string tail = read_at(in, tail_at, size_t(whole - tail_at));
    size_t end = tail.size() < 22 ? 0 : tail.size() - 22;
    while (end && number(tail, end, 4) != kEnd) --end;
    if (number(tail, end, 4) != kEnd) return {};
    uint64_t count = number(tail, end + 10, 2), size = number(tail, end + 12, 4), at = number(tail, end + 16, 4);
    if ((count == 0xffff || size == kBig || at == kBig) && end >= 20 && number(tail, end - 20, 4) == kFind64) {
        const std::string big = read_at(in, number(tail, end - 12, 8), 56);
        if (number(big, 0, 4) != kEnd64) return {};
        count = number(big, 32, 8), size = number(big, 40, 8), at = number(big, 48, 8);
    }
    if (at + size > whole || size > 512u << 20) return {};
    const std::string list = read_at(in, at, size_t(size));
    std::vector<ZipEntry> all;
    for (size_t p = 0; p + 46 <= list.size() && all.size() < count;) {
        if (number(list, p, 4) != kCentral) return {};
        const size_t name = size_t(number(list, p + 28, 2)), extra = size_t(number(list, p + 30, 2)), note = size_t(number(list, p + 32, 2));
        if (p + 46 + name + extra > list.size()) return {};
        ZipEntry e;
        e.flags = uint16_t(number(list, p + 8, 2)), e.method = uint16_t(number(list, p + 10, 2)), e.time = from_dos(uint32_t(number(list, p + 12, 4)));
        e.crc = uint32_t(number(list, p + 16, 4)), e.packed = number(list, p + 20, 4), e.size = number(list, p + 24, 4), e.at = number(list, p + 42, 4);
        e.name = to_utf8(list.substr(p + 46, name));
        std::replace(e.name.begin(), e.name.end(), '\\', '/');
        for (size_t x = p + 46 + name, stop = x + extra; x + 4 <= stop; x += 4 + size_t(number(list, x + 2, 2))) {
            if (number(list, x, 2) != 1) continue;
            size_t v = x + 4;
            for (uint64_t* big : {&e.size, &e.packed, &e.at})
                if (*big == kBig) *big = number(list, v, 8), v += 8;
        }
        all.push_back(std::move(e)), p += 46 + name + extra + note;
    }
    return all;
}

bool unzip_entry(std::ifstream& in, const ZipEntry& e, std::ostream& out, const ZipStep& step) {
    if (e.flags & 1 || (e.method != kStored && e.method != kDeflated)) return false;
    const std::string head = read_at(in, e.at, 30);
    if (number(head, 0, 4) != kLocal) return false;
    in.clear(), in.seekg(std::streamoff(e.at + 30 + number(head, 26, 2) + number(head, 28, 2)));
    uint32_t crc = 0;
    uint64_t size = 0;
    const std::function<bool(const uint8_t*, size_t)> take = [&](const uint8_t* data, size_t n) {
        crc = crc32(crc, data, n), size += n;
        if (size > e.size) return false;
        out.write(reinterpret_cast<const char*>(data), std::streamsize(n));
        return bool(out) && step(n);
    };
    if (!e.packed) return !e.size;
    if (e.method == kDeflated) return Inflate(in, e.packed, take).run() && size == e.size && crc == e.crc;
    std::vector<uint8_t> buffer(kChunk);
    for (uint64_t left = e.packed; left;) {
        const size_t n = size_t(std::min<uint64_t>(left, buffer.size()));
        in.read(reinterpret_cast<char*>(buffer.data()), std::streamsize(n));
        if (size_t(in.gcount()) != n || !take(buffer.data(), n)) return false;
        left -= n;
    }
    return size == e.size && crc == e.crc;
}

fs::path safe_zip_path(const std::string& name) {
    fs::path out;
    for (size_t from = 0; from <= name.size();) {
        const size_t to = std::min(name.find('/', from), name.size());
        std::string part = name.substr(from, to - from);
        from = to + 1;
        std::erase_if(part, [](char c) { return uint8_t(c) < 32 || std::strchr("<>:\"|?*", c); });
        if (!part.empty() && part != "." && part != "..") out /= part;
    }
    return out;
}

void ZipWriter::header(const ZipEntry& e, bool central) {
    const bool wide = e.wide || e.size >= kBig || e.packed >= kBig, far = central && e.at >= kBig;
    std::string extra, b;
    if (wide) put(extra, e.size, 8), put(extra, e.packed, 8);
    if (far) put(extra, e.at, 8);
    if (!extra.empty()) {
        std::string head;
        put(head, 1, 2), put(head, extra.size(), 2), extra = head + extra;
    }
    put(b, central ? kCentral : kLocal, 4);
    if (central) put(b, 45, 2);
    put(b, wide || far ? 45 : 20, 2), put(b, kUtf8, 2), put(b, e.method, 2), put(b, to_dos(e.time), 4), put(b, e.crc, 4);
    put(b, wide ? kBig : e.packed, 4), put(b, wide ? kBig : e.size, 4), put(b, e.name.size(), 2), put(b, extra.size(), 2);
    if (central) put(b, 0, 2), put(b, 0, 2), put(b, 0, 2), put(b, e.folder() ? 16 : 0, 4), put(b, far ? kBig : e.at, 4);
    b += e.name, b += extra;
    out_.write(b.data(), std::streamsize(b.size()));
}

bool ZipWriter::add_folder(std::string name, int64_t time) {
    ZipEntry e;
    e.name = std::move(name) + "/", e.time = time, e.at = uint64_t(out_.tellp());
    header(e, false), entries_.push_back(std::move(e));
    return bool(out_);
}

bool ZipWriter::add(const std::string& name, const fs::path& file, int64_t time, const ZipStep& step) {
    std::error_code ec;
    ZipEntry e;
    e.name = name, e.time = time, e.method = kDeflated, e.at = uint64_t(out_.tellp());
    const uint64_t asked = fs::file_size(file, ec);
    std::ifstream in(file, std::ios::binary);
    if (ec || !in) return false;
    // The header is written again once the sizes are known, so it has to keep its length.
    e.wide = asked >= kBig - (kBig >> 8);
    header(e, false);
    Deflate pack(out_);
    std::vector<uint8_t> now(kChunk), next(kChunk);
    auto read = [&](std::vector<uint8_t>& into) { return in.read(reinterpret_cast<char*>(into.data()), std::streamsize(into.size())), size_t(in.gcount()); };
    for (size_t n = read(now);;) {
        const size_t after = n == now.size() ? read(next) : 0;
        e.crc = crc32(e.crc, now.data(), n), e.size += n;
        pack.block(now.data(), n, !after);
        if (!out_ || !step(n)) return false;
        if (!after) break;
        now.swap(next), n = after;
    }
    e.packed = pack.sent();
    if (in.bad() || (!e.wide && (e.size >= kBig || e.packed >= kBig))) return false;
    const auto end = out_.tellp();
    out_.seekp(std::streamoff(e.at));
    header(e, false), out_.seekp(end), entries_.push_back(std::move(e));
    return bool(out_);
}

bool ZipWriter::finish() {
    const uint64_t at = uint64_t(out_.tellp());
    for (const ZipEntry& e : entries_) header(e, true);
    const uint64_t end = uint64_t(out_.tellp()), size = end - at, count = entries_.size();
    std::string b;
    if (count >= 0xffff || at >= kBig || size >= kBig) {
        put(b, kEnd64, 4), put(b, 44, 8), put(b, 45, 2), put(b, 45, 2), put(b, 0, 8), put(b, count, 8), put(b, count, 8), put(b, size, 8), put(b, at, 8);
        put(b, kFind64, 4), put(b, 0, 4), put(b, end, 8), put(b, 1, 4);
    }
    put(b, kEnd, 4), put(b, 0, 4), put(b, std::min<uint64_t>(count, 0xffff), 2), put(b, std::min<uint64_t>(count, 0xffff), 2);
    put(b, std::min(size, kBig), 4), put(b, std::min(at, kBig), 4), put(b, 0, 2);
    out_.write(b.data(), std::streamsize(b.size())), out_.close();
    return bool(out_);
}

}  // namespace catui
