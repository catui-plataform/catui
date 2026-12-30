#include "library/animated.hpp"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#include "library/store.hpp"

namespace catui {

namespace {

constexpr int kSide = 320, kFps = 20, kSeconds = 20;
constexpr size_t kBytes = size_t(128) << 20;
// Maximum size of the folder. The oldest files are deleted first.
constexpr uintmax_t kFolder = uintmax_t(768) << 20;
constexpr char kMagic[8] = {'C', 'A', 'T', 'A', 'N', 'I', 'M', '1'};
// Magic number, width, height, frame count and a reserved field, 4 bytes each.
constexpr size_t kHead = 24;
constexpr uint64_t kFresh = 10000;  // ms a frame stays in memory after being read
// File format: header, RGBA frames, then the duration of each frame in ms (4 bytes each).

fs::path folder() { return data_dir() / "animations"; }

// The name includes the size and modification time, so changed files are converted again.
fs::path made_of(const fs::path& file) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    const auto time = int64_t(fs::last_write_time(file, ec).time_since_epoch().count());
    char name[32];
    std::snprintf(name, sizeof name, "%016zx.anim", std::hash<std::string>{}(file.string() + "|" + std::to_string(size) + "|" + std::to_string(time)));
    return folder() / name;
}

uint32_t word(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
void put_word(std::ofstream& out, uint32_t v) {
    const char b[4] = {char(v & 0xff), char(v >> 8 & 0xff), char(v >> 16 & 0xff), char(v >> 24)};
    out.write(b, 4);
}

void trim_folder() {
    std::error_code ec;
    std::vector<std::pair<fs::file_time_type, fs::path>> all;
    uintmax_t total = 0;
    for (fs::directory_iterator it(folder(), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec), all.push_back({it->last_write_time(ec), it->path()});
    std::sort(all.begin(), all.end());
    for (const auto& [time, path] : all) {
        if (total <= kFolder) break;
        total -= std::min(total, fs::file_size(path, ec));
        fs::remove(path, ec);
    }
}

// Pipes may return less than requested.
bool read_all(SDL_IOStream* in, void* to, size_t n) {
    for (size_t got = 0; got < n;) {
        const size_t r = SDL_ReadIO(in, static_cast<uint8_t*>(to) + got, n - got);
        if (r == 0 && SDL_GetIOStatus(in) != SDL_IO_STATUS_NOT_READY) return false;
        if (r == 0) SDL_Delay(1);
        got += r;
    }
    return true;
}

// Reads a line of the PAM header, like "WIDTH 320".
bool line(SDL_IOStream* in, std::string& out) {
    out.clear();
    for (char c; read_all(in, &c, 1);) {
        if (c == '\n') return true;
        if (out.size() > 64) return false;
        out += c;
    }
    return false;
}

}  // namespace

fs::path ffmpeg_program() { return tool_program(kFfmpeg); }

int make_animation(const fs::path& ffmpeg, const fs::path& file, const fs::path& out) {
    const std::string side = std::to_string(kSide);
    const std::string filter = "fps=" + std::to_string(kFps) + ",scale=w=min(" + side + "\\,iw):h=min(" + side +
                               "\\,ih):force_original_aspect_ratio=decrease:flags=area";
    const std::vector<std::string> args{ffmpeg.string(), "-v", "error", "-nostdin", "-t", std::to_string(kSeconds), "-i", file.string(), "-an", "-sn",
                                        "-vf", filter, "-pix_fmt", "rgba", "-c:v", "pam", "-f", "image2pipe", "-"};
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, false);
#ifdef _WIN32
    // Don't open a console window.
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!process) return log("animate: %s", SDL_GetError()), 2;
    SDL_IOStream* in = SDL_GetProcessOutput(process);

    trim_folder();
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    fs::path part = out;
    part += ".part";
    std::ofstream to(part, std::ios::binary);
    to.write(kMagic, 8);
    for (int i = 0; i < 4; ++i) put_word(to, 0);
    int w = 0, h = 0;
    std::vector<uint8_t> frame, last;
    std::vector<uint32_t> lasts;
    const uint32_t step = 1000 / kFps;
    std::string text;
    while (line(in, text) && text == "P7") {
        int fw = 0, fh = 0, depth = 0;
        while (line(in, text) && text != "ENDHDR") {
            if (text.starts_with("WIDTH ")) fw = std::atoi(text.c_str() + 6);
            else if (text.starts_with("HEIGHT ")) fh = std::atoi(text.c_str() + 7);
            else if (text.starts_with("DEPTH ")) depth = std::atoi(text.c_str() + 6);
        }
        if (fw <= 0 || fh <= 0 || fw > kSide || fh > kSide || depth != 4 || (w && (fw != w || fh != h))) break;
        w = fw, h = fh;
        frame.resize(size_t(w) * size_t(h) * 4);
        if (!read_all(in, frame.data(), frame.size())) break;
        if (frame == last) {  // Identical frame, so make the previous one last longer.
            lasts.back() += step;
            continue;
        }
        if ((lasts.size() + 1) * frame.size() > kBytes) break;
        to.write(reinterpret_cast<const char*>(frame.data()), std::streamsize(frame.size()));
        lasts.push_back(step), last.swap(frame);
    }
    int code = 0;
    SDL_KillProcess(process, true);
    SDL_WaitProcess(process, true, &code);
    SDL_DestroyProcess(process);
    for (uint32_t l : lasts) put_word(to, l);
    to.seekp(8);
    put_word(to, uint32_t(w)), put_word(to, uint32_t(h)), put_word(to, uint32_t(lasts.size()));
    to.close();
    if (lasts.empty() || !to) return fs::remove(part, ec), 1;
    fs::rename(part, out, ec);
    return ec ? 1 : 0;
}

std::vector<std::string> small_video_command(const fs::path& ffmpeg, const fs::path& file, const fs::path& out, size_t most) {
    const std::string side = std::to_string(kSide), rate = std::to_string(most * 8 / 1000 * 85 / 100 / kSeconds);
    return {ffmpeg.string(), "-v", "error", "-nostdin", "-y", "-t", std::to_string(kSeconds), "-i", file.string(), "-an", "-sn", "-map_metadata", "-1",
            "-vf", "fps=" + std::to_string(kFps) + ",scale=w=min(" + side + "\\,iw):h=min(" + side + "\\,ih):force_original_aspect_ratio=decrease:force_divisible_by=2:flags=area",
            "-c:v", "libx264", "-preset", "slow", "-crf", "20", "-maxrate", rate + "k", "-bufsize", rate + "k", "-pix_fmt", "yuv420p", "-fs", std::to_string(most), out.string()};
}

int Media::slide(double time, double& since, float& gone) const {
    const int n = std::max<int>(1, int(files.size()));
    const double each = double(std::max(1, seconds));
    const double k = std::floor(std::max(0.0, time) / each);
    since = k * each, gone = float((time - since) / each);
    return int(std::fmod(k, double(n)));
}

void write_media(Json& j, const Media& m) {
    j["files"] = Json::array();
    for (const fs::path& f : m.files) j["files"].push(f.string());
    j["loop"] = m.motion.loop == Motion::PingPong ? "pingpong" : "forward";
    j["fit"] = m.motion.fit == Motion::Fit ? "fit" : m.motion.fit == Motion::Stretch ? "stretch" : "fill";
    j["speed"] = double(m.motion.speed), j["seconds"] = m.seconds;
}

Media media_of(const Json& j) {
    Media m;
    for (const Json& f : j["files"].arr())
        if (const std::string s = f.str_or(""); !s.empty()) m.files.push_back(s);
    m.motion.loop = j["loop"].str_or("") == "pingpong" ? Motion::PingPong : Motion::Forward;
    const std::string fit = j["fit"].str_or("");
    m.motion.fit = fit == "fit" ? Motion::Fit : fit == "stretch" ? Motion::Stretch : Motion::Fill;
    const float speed = float(j["speed"].as_number(1));
    for (float s : kSpeeds) m.motion.speed = std::fabs(s - speed) < std::fabs(m.motion.speed - speed) ? s : m.motion.speed;
    const int seconds = int(j["seconds"].as_int(5));
    for (int s : kSlideSeconds) m.seconds = std::abs(s - seconds) < std::abs(m.seconds - seconds) ? s : m.seconds;
    return m;
}

void Animations::make_apart(bool on) { apart_ = on; }

const uint8_t* Animations::Clip::frame(int i) const { return map.data() + kHead + size_t(i) * size_t(w) * size_t(h) * 4; }

Animations::ClipPtr Animations::open(const fs::path& file) {
    auto c = std::make_shared<Clip>();
    if (!c->map.open(made_of(file)) || c->map.size() < kHead || std::memcmp(c->map.data(), kMagic, 8) != 0) return nullptr;
    const uint8_t* p = c->map.data();
    c->w = int(word(p + 8)), c->h = int(word(p + 12)), c->count = int(word(p + 16));
    const size_t bytes = size_t(c->w) * size_t(c->h) * 4;
    if (c->w <= 0 || c->h <= 0 || c->w > kSide || c->h > kSide || c->count <= 0 || c->map.size() != kHead + size_t(c->count) * (bytes + 4)) return nullptr;
    uint32_t at = 0;
    for (int i = 0; i < c->count; ++i) c->ends.push_back(at += std::max(1u, word(c->frame(c->count) + size_t(i) * 4)));
    c->asked.resize(size_t(c->count)), c->read = std::vector<std::atomic<uint64_t>>(size_t(c->count));
    return c;
}

Animations::ClipPtr Animations::clip(const fs::path& file) {
    const auto it = clips_.find(file.string());
    if (it == clips_.end()) return nullptr;
    return it->second->used = SDL_GetTicks(), it->second;
}

void Animations::keep(const std::string& key, ClipPtr clip) {
    tried_.insert(key);
    if (!clip) return;
    const uint64_t now = SDL_GetTicks();
    if (clips_.size() >= 16) {
        const auto old = std::min_element(clips_.begin(), clips_.end(), [](const auto& a, const auto& b) { return a.second->used < b.second->used; });
        if (!apart_ || old->second->used + 1000 < now) tried_.erase(old->first), clips_.erase(old);
    }
    clip->used = now;
    clips_[key] = std::move(clip);
}

void Animations::take_opened() {
    std::vector<std::pair<std::string, ClipPtr>> opened;
    {
        const std::lock_guard hold(lock_);
        opened.swap(opened_);
    }
    for (auto& [key, clip] : opened) opening_.erase(key), keep(key, std::move(clip));
}

void Animations::read_ahead(const ClipPtr& clip, int frame) {
    const uint64_t now = std::max<uint64_t>(1, SDL_GetTicks());
    uint64_t& asked = clip->asked[size_t(frame)];
    if (asked && now - asked < kFresh / 2) return;
    asked = now;
    reader_.add([clip, frame] {
        const volatile uint8_t* p = clip->frame(frame);
        for (size_t i = 0, n = size_t(clip->w) * size_t(clip->h) * 4; i < n; i += 4096) p[i];
        clip->read[size_t(frame)] = std::max<uint64_t>(1, SDL_GetTicks());
    });
}

const fs::path& Animations::tool() {
    if (!tool_known_) tool_ = ffmpeg_program(), tool_known_ = true;
    return tool_;
}

void Animations::look_for_tool() { tool_known_ = false; }

Animations::State Animations::state(const fs::path& file) {
    const std::string key = file.string();
    if (apart_) take_opened();
    if (clip(file)) return Ready;
    if (failed_.count(key)) return Failed;
    if (doing_ == file || std::find(waiting_.begin(), waiting_.end(), file) != waiting_.end()) return Working;
    if (!tried_.count(key)) {
        if (apart_) {
            if (opening_.insert(key).second)
                reader_.add([this, file, key] {
                    ClipPtr opened = open(file);
                    const std::lock_guard hold(lock_);
                    opened_.emplace_back(key, std::move(opened));
                });
            return Reading;
        }
        keep(key, open(file));
        if (clip(file)) return Ready;
    }
    if (tool().empty()) return NoTool;
    waiting_.push_back(file);
    if (!apart_) {  // Without a window, scripts need the result right away.
        start();
        int code = 0;
        while (job_.busy() && !job_.ended(code)) SDL_Delay(5);
        update();
        return clip(file) ? Ready : Failed;
    }
    return Working;
}

void Animations::start() {
    if (job_.busy() || waiting_.empty()) return;
    doing_ = waiting_.front(), waiting_.pop_front();
    if (!job_.start({self_path().string(), "animate", tool().string(), doing_.string(), made_of(doing_).string()}))
        failed_[doing_.string()] = true, doing_.clear();
}

void Animations::update() {
    if (!doing_.empty() && !job_.busy()) {
        if (keep(doing_.string(), open(doing_)); !clip(doing_)) failed_[doing_.string()] = true, log("no animation of %s", doing_.string().c_str());
        doing_.clear();
    }
    if (int code = 0; job_.busy() && job_.ended(code)) return update();
    start();
}

int Animations::frame_at(const Clip& c, double time, const Motion& motion) {
    const uint32_t total = c.ends.back();
    uint64_t ms = uint64_t(std::max(0.0, time) * 1000 * double(motion.speed));
    if (motion.loop == Motion::PingPong) {
        ms %= uint64_t(total) * 2;
        if (ms >= total) ms = uint64_t(total) * 2 - 1 - ms;
    } else ms %= total;
    return std::min(int(std::upper_bound(c.ends.begin(), c.ends.end(), uint32_t(ms)) - c.ends.begin()), c.count - 1);
}

std::shared_ptr<const Animations::Reel> Animations::reel(const fs::path& file) {
    const ClipPtr c = clip(file);
    return c ? std::make_shared<const Reel>(c) : nullptr;
}
double Animations::Reel::seconds(const Motion& motion) const { return double(clip_->ends.back()) / 1000 / double(motion.speed) * (motion.loop == Motion::PingPong ? 2 : 1); }
Image Animations::Reel::frame(double time, const Motion& motion, int w, int h, Color back, const Crop& crop) const {
    const Color* from = reinterpret_cast<const Color*>(clip_->frame(frame_at(*clip_, time, motion)));
    return cover_fit(fitted(from, clip_->w, clip_->h, motion, w, h, back), w, h, crop);
}

Image Animations::Reel::whole(double time) const {
    const auto* from = reinterpret_cast<const Color*>(clip_->frame(frame_at(*clip_, time, Motion{})));
    return fitted(from, clip_->w, clip_->h, Motion{}, clip_->w, clip_->h, kClear);
}

bool Animations::show(Showing& s, const fs::path& file, double time, const Motion& motion, int w, int h, Color back) {
    const ClipPtr c = w > 0 && h > 0 ? clip(file) : nullptr;
    if (!c) return false;
    const int frame = frame_at(*c, time, motion);
    if (apart_) {
        for (const double ahead : {0.0, 0.05, 0.1}) read_ahead(c, frame_at(*c, time + ahead, motion));
        const uint64_t read = c->read[size_t(frame)];
        if (!read || SDL_GetTicks() > read + kFresh) return s.fine && s.clip == c.get() && s.w == w && s.h == h;
    }
    make(s, c.get(), frame, reinterpret_cast<const Color*>(c->frame(frame)), c->w, c->h, motion, w, h, back);
    return true;
}

void Animations::show_still(Showing& s, const std::shared_ptr<const Image>& picture, const Motion& motion, int w, int h, Color back) {
    if (picture && !picture->empty() && w > 0 && h > 0) make(s, picture.get(), 0, picture->px.data(), picture->w, picture->h, motion, w, h, back);
}

void Animations::make(Showing& s, const void* clip, int frame, const Color* from, int cw, int ch, const Motion& motion, int w, int h, Color back) {
    if (s.fine && s.frame == frame && s.w == w && s.h == h && s.motion == motion && s.back == back && s.clip == clip) return;
    s.frame = frame, s.w = w, s.h = h, s.motion = motion, s.back = back, s.clip = clip;
    auto out = std::make_shared<Image>(fitted(from, cw, ch, motion, w, h, back));
    s.small = cover_fit(*out, w, h);
    s.fine = std::move(out);
}

Image Animations::fitted(const Color* from, int cw, int ch, const Motion& motion, int w, int h, Color back) {
    // Keep the aspect ratio when filling, the presenter crops it. Otherwise use the shape of the
    // area.
    int iw = cw, ih = ch;
    if (motion.fit != Motion::Fill) {
        if (int64_t(cw) * h < int64_t(ch) * w) iw = std::max(1, int(int64_t(ch) * w / h));
        else ih = std::max(1, int(int64_t(cw) * h / w));
    }
    const bool clear = back == kClear;
    Image out(iw, ih, clear ? 0 : back | 0xff000000u);
    const int ox = (iw - cw) / 2, oy = (ih - ch) / 2;
    for (int y = 0; y < ih; ++y)
        for (int x = 0; x < iw; ++x) {
            int sx = x, sy = y;
            if (motion.fit == Motion::Stretch) sx = x * cw / iw, sy = y * ch / ih;
            else if (motion.fit == Motion::Fit && ((sx = x - ox) < 0 || sx >= cw || (sy = y - oy) < 0 || sy >= ch)) continue;
            const Color p = from[size_t(sy) * size_t(cw) + size_t(sx)];
            out.at(x, y) = clear || p >> 24 == 255 ? p : over(p, back | 0xff000000u);
        }
    return out;
}

}  // namespace catui
