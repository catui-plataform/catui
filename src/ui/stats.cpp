#include "ui/stats.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

#include "ui/widgets.hpp"

namespace catui {

const std::vector<StatPart>& stat_parts() {
    static const std::vector<StatPart> all = {{"jogo", "game"}, {"placa de vídeo", "graphics card"}, {"processador", "processor"}, {"memória", "memory"}, {"tempo", "time"}};
    return all;
}

const StatName& name_of(Stat s) {
    static const StatName all[size_t(Stat::Count)] = {
        {"fps", "fps", "fps", "quadros por segundo", "frames a second", 0},
        {"lossless", "fps com lossless", "fps with lossless", "o do jogo e o que chega na tela", "of the game, and what reaches the screen", 0},
        {"lows", "1% e 0.1% low", "1% and 0.1% low", "o fps dos quadros mais lentos", "the fps of the slowest frames", 0},
        {"frame_time", "tempo de quadro", "frame time", "milissegundos de cada quadro", "milliseconds of each frame", 0},
        {"graph", "gráfico dos quadros", "frame graph", "cada quadro, um a um", "each frame, one by one", 0},
        {"work", "tempo do core", "core time", "o que o core leva por quadro", "what the core takes for a frame", 0},
        {"picture", "resolução", "resolution", "o tamanho da imagem do jogo", "the size of the picture of the game", 0},
        {"gpu", "uso da gpu", "gpu usage", "", "", 1},
        {"gpu_temp", "temperatura da gpu", "gpu temperature", "", "", 1},
        {"gpu_clock", "clock da gpu", "gpu clock", "", "", 1},
        {"gpu_power", "consumo da gpu", "gpu power", "em watts", "in watts", 1},
        {"gpu_fan", "ventoinha da gpu", "gpu fan", "", "", 1},
        {"vram", "memória de vídeo", "video memory", "", "", 1},
        {"cpu", "uso da cpu", "cpu usage", "", "", 2},
        {"cpu_temp", "temperatura da cpu", "cpu temperature", "", "", 2},
        {"cpu_clock", "clock da cpu", "cpu clock", "do núcleo mais rápido agora", "of the fastest core now", 2},
        {"cpu_threads", "uso por núcleo", "usage by core", "uma barra para cada um", "a bar for each", 2},
        {"ram", "memória ram", "ram", "", "", 3},
        {"game", "só do jogo", "the game alone", "a cpu e a ram que ele usa", "the cpu and ram it takes", 3},
        {"played", "tempo de jogo", "time played", "desde que o jogo abriu", "since the game opened", 4},
        {"clock", "relógio", "clock", "", "", 4},
    };
    return all[size_t(s)];
}

bool answers(const Reading& r, Stat s) {
    if (!r.serial) return true;
    switch (s) {
        case Stat::GpuUse: return known(r.gpu);
        case Stat::GpuTemp: return known(r.gpu_temp);
        case Stat::GpuClock: return known(r.gpu_mhz);
        case Stat::GpuPower: return known(r.gpu_watts);
        case Stat::GpuFan: return known(r.fan);
        case Stat::Vram: return known(r.vram);
        case Stat::CpuUse:
        case Stat::CpuThreads: return r.serial < 2 || known(r.cpu);  // Usage needs two readings.
        case Stat::CpuTemp: return known(r.cpu_temp);
        case Stat::CpuClock: return known(r.cpu_mhz);
        case Stat::Ram: return known(r.ram);
        default: return true;
    }
}

StatSet Stats::level(int which) {
    StatSet out;
    if (which >= 2) return out.set();
    for (Stat s : {Stat::Fps, Stat::FrameTime, Stat::Graph}) out.set(size_t(s));
    if (which == 1)
        for (Stat s : {Stat::Lossless, Stat::GpuUse, Stat::GpuTemp, Stat::GpuPower, Stat::Vram, Stat::CpuUse, Stat::CpuTemp, Stat::Ram}) out.set(size_t(s));
    return out;
}
int Stats::level() const {
    int which = 0;
    while (which < kLevels && shown != level(which)) ++which;
    return which;
}
std::string stats_level_name(int level) {
    static const char* const names[][2] = {{"básico", "basic"}, {"detalhado", "detailed"}, {"completo", "everything"}, {"do seu jeito", "your own"}};
    return tr(names[level][0], names[level][1]);
}

const StatsPlace& stats_place(int place) {
    static const StatsPlace all[Stats::kPlaces] = {{"top_left", -1, -1}, {"top", 0, -1}, {"top_right", 1, -1}, {"right", 1, 0},
                                                   {"bottom_right", 1, 1}, {"bottom", 0, 1}, {"bottom_left", -1, 1}, {"left", -1, 0}};
    return all[size_t(place)];
}
std::string stats_place_name(int place) {
    static const char* const names[Stats::kPlaces][2] = {{"em cima à esquerda", "top left"}, {"em cima no centro", "top center"}, {"em cima à direita", "top right"},
                                                         {"no meio à direita", "middle right"}, {"embaixo à direita", "bottom right"}, {"embaixo no centro", "bottom center"},
                                                         {"embaixo à esquerda", "bottom left"}, {"no meio à esquerda", "middle left"}};
    return tr(names[place][0], names[place][1]);
}

void FrameTimes::add(float seconds) {
    ++added_;
    if (times_.size() < kMost) return times_.push_back(seconds), void(next_ = 0);
    times_[next_] = seconds, next_ = (next_ + 1) % kMost;
}
float FrameTimes::fps() const {
    float sum = 0;
    size_t n = 0;
    while (n < size() && sum < 1) sum += ago(n++);
    return sum > 0 ? float(n) / sum : kUnknown;
}
float FrameTimes::low(float share) const {
    if (size() < 100) return kUnknown;  // Not enough frames for a 1% low.
    std::vector<float> all = times_;
    const size_t n = std::max<size_t>(1, size_t(float(all.size()) * share));
    std::nth_element(all.begin(), all.begin() + long(n - 1), all.end(), std::greater<float>());
    float sum = 0;
    for (size_t i = 0; i < n; ++i) sum += all[i];
    return sum > 0 ? float(n) / sum : kUnknown;
}

namespace {

constexpr int kEdge = 6, kPad = 7, kLine = 10, kWide = 152, kGraph = 26, kSoft = 6;
constexpr Color kHot = rgb(0xff6a4d), kWarm = rgb(0xffb347);
constexpr Color kGame = rgb(0x86d11f), kGpu = rgb(0x4fc3ff), kCpu = rgb(0xff9f5a), kRam = rgb(0xc58bff), kTime = rgb(0xf2d45c), kMade = rgb(0x4fe3c1);

std::string text(const char* format, double v) {
    char out[32];
    std::snprintf(out, sizeof out, format, v);
    return out;
}

struct Piece {
    std::string text;
    Color ink = 0;
    Font font = Font::Thin;
    // Longest possible text, used to reserve space so the layout doesn't change with the values.
    std::string most{};
    int room() const { return std::max(Canvas::text_width(text, font), Canvas::text_width(most, font)); }
};
struct Row {
    std::string name;
    Color color = 0;
    std::vector<Piece> says;
    float amount = kUnknown;
    std::vector<float> bars{};
    bool graph = false;
};

Color heat(float celsius) { return celsius >= 90 ? kHot : celsius >= 80 ? kWarm : 0; }

std::vector<Row> rows(const StatSet& on, const Reading& r, const StatsPanel::Of& of, const FrameTimes& frames) {
    auto wants = [&](Stat s) { return on[size_t(s)]; };
    std::vector<Row> out;
    auto put = [&](Row row) {
        if (!row.says.empty() || row.graph || !row.bars.empty()) out.push_back(std::move(row));
    };
    auto say = [](Row& row, bool wanted, const char* format, float v, double most, Color ink = 0) {
        if (wanted && known(v)) row.says.push_back({text(format, double(v)), ink, Font::Thin, text(format, most)});
    };
    Row fps{"FPS", kGame};
    if (wants(Stat::Fps)) fps.says.push_back({known(frames.fps()) ? text("%.0f", double(frames.fps())) : "-", kGame, Font::Big, "888"});
    if (wants(Stat::FrameTime) && frames.size()) say(fps, true, "%.1f MS", 1000 / frames.fps(), 88.8);
    put(fps);
    Row made{"LSFG", kMade};
    if (wants(Stat::Lossless) && of.made.kind == FrameGenState::Working) {
        made.says.push_back({text("%.0f", double(of.made.base)) + " > " + text("%.0f", double(of.made.shown)), kMade, Font::Thin, "888 > 888"});
        say(made, of.made.gpu_ms > 0, "%.1f MS", of.made.gpu_ms, 88.8);
    }
    put(made);
    Row lows{"LOW", kGame};
    if (wants(Stat::Lows)) {
        const float one = frames.low(0.01f), tenth = frames.low(0.001f);
        lows.says.push_back({known(one) ? "1% " + text("%.0f", double(one)) : "1% -", 0, Font::Thin, "1% 888"});
        lows.says.push_back({known(tenth) ? "0.1% " + text("%.0f", double(tenth)) : "0.1% -", 0, Font::Thin, "0.1% 888"});
    }
    put(lows);
    Row graph{"", kGame};
    graph.graph = wants(Stat::Graph);
    put(graph);
    Row core{"CORE", kGame};
    say(core, wants(Stat::Work), "%.2f MS", of.work, 88.88);
    put(core);
    Row picture{tr("IMG", "RES"), kGame};
    if (wants(Stat::Picture) && of.width > 0) picture.says.push_back({std::to_string(of.width) + "X" + std::to_string(of.height)});
    put(picture);

    Row gpu{"GPU", kGpu};
    say(gpu, wants(Stat::GpuUse), "%.0f%%", r.gpu, 100), say(gpu, wants(Stat::GpuTemp), "%.0f°C", r.gpu_temp, 100, heat(r.gpu_temp));
    say(gpu, wants(Stat::GpuClock), "%.0f MHZ", r.gpu_mhz, 8888), say(gpu, wants(Stat::GpuPower), "%.0f W", r.gpu_watts, 888);
    say(gpu, wants(Stat::GpuFan), r.fan_percent ? "FAN %.0f%%" : "%.0f RPM", r.fan, r.fan_percent ? 100 : 8888);
    if (wants(Stat::GpuUse)) gpu.amount = r.gpu;
    put(gpu);
    auto memory = [&](const char* name, Color color, bool wanted, float used, float total) {
        Row row{name, color};
        if (wanted && known(used)) {
            row.says.push_back({text("%.1f", double(used)) + (known(total) ? " / " + text("%.1f", double(total)) : "") + " GB"});
            if (total > 0) row.amount = 100 * used / total;
        }
        put(row);
    };
    memory("VRAM", kGpu, wants(Stat::Vram), r.vram, r.vram_total);
    Row cpu{"CPU", kCpu};
    say(cpu, wants(Stat::CpuUse), "%.0f%%", r.cpu, 100), say(cpu, wants(Stat::CpuTemp), "%.0f°C", r.cpu_temp, 100, heat(r.cpu_temp));
    say(cpu, wants(Stat::CpuClock), "%.0f MHZ", r.cpu_mhz, 8888);
    if (wants(Stat::CpuUse)) cpu.amount = r.cpu;
    put(cpu);
    Row threads{"", kCpu};
    if (wants(Stat::CpuThreads)) threads.bars = r.threads;
    put(threads);
    memory("RAM", kRam, wants(Stat::Ram), r.ram, r.ram_total);
    Row game{tr("JOGO", "GAME"), kRam};
    say(game, wants(Stat::Game), "CPU %.0f%%", r.game_cpu, 100), say(game, wants(Stat::Game), "%.2f GB", r.game_ram, 88.88);
    put(game);
    Row time{tr("TEMPO", "TIME"), kTime};
    if (wants(Stat::Played)) {
        const int s = int(of.played);
        char played[24];
        std::snprintf(played, sizeof played, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        time.says.push_back({played});
    }
    if (wants(Stat::Clock)) time.says.push_back({clock_text(), time.says.empty() ? 0 : kTime});
    put(time);
    return out;
}

}  // namespace

void StatsPanel::make(App& app, const Reading& now, const Of& of, int width) {
    const Stats& look = app.settings.stats;
    const Theme& t = app.theme();
    const std::vector<Row> all = rows(look.shown, now, of, frames);
    // Without a background, draw a dark strip behind each line to keep it readable.
    const bool bare = look.back < 0.5f;
    // Collect the drawing calls first, since the size of the panel is only known at the end.
    std::vector<std::function<void(Canvas&)>> marks;
    graph_ = {};
    auto put = [&](int x, int y, const Piece& p) {
        marks.push_back([=](Canvas& c) {
            c.text(x, y, p.text, p.ink ? p.ink : bare ? rgb(0xffffff) : t.text, p.font);
        });
    };
    auto fill = [&](const Rect& r, Color color) { marks.push_back([=](Canvas& c) { c.fill(r, color); }); };
    std::vector<Rect> strips;
    auto strip = [&](int x, int y, int right) {
        if (bare) strips.push_back({x - 3, y - 3, right - x + 6, 11});
    };
    const Color quiet = bare ? see_through(brand::black, 0.6f) : mix(t.panel, t.text, 0.16f);
    auto meter = [&](const Rect& r, float percent, Color color) {
        fill(r, quiet), fill({r.x, r.y, int(std::lround(float(r.w) * std::clamp(percent, 0.f, 100.f) / 100)), r.h}, color);
    };
    auto columns = [&](const Rect& r, const std::vector<float>& of_each, Color color) {
        const int n = int(of_each.size()), gap = n * 3 <= r.w ? 1 : 0, w = std::max(1, (r.w + gap) / std::max(1, n) - gap);
        for (int i = 0; i < n && (i + 1) * (w + gap) - gap <= r.w; ++i) {
            const int x = r.x + i * (w + gap), h = std::max(1, int(std::lround(float(r.h) * of_each[size_t(i)] / 100)));
            fill({x, r.y, w, r.h}, quiet), fill({x, r.bottom() - h, w, h}, color);
        }
    };
    int w = 0, h = 0;
    if (look.bar) {
        constexpr int kHigh = 14, kBetween = 11, kGraphWide = 72;
        int x = 0, y = 0;
        for (const Row& row : all) {
            const int name = row.name.empty() ? 0 : Canvas::text_width(row.name) + 5;
            int wide = name;
            if (row.graph) wide = kGraphWide;
            else if (!row.bars.empty()) wide = std::min(int(row.bars.size()) * 3, 96);
            else for (size_t i = 0; i < row.says.size(); ++i) wide += row.says[i].room() + (i ? 6 : 0);
            if (x && x + wide > width - 2 * kPad) x = 0, y += kHigh;
            if (row.graph) graph_ = {kPad + x, y + 4, wide, 12};
            else if (!row.bars.empty()) columns({kPad + x, y + 5, wide, 10}, row.bars, row.color);
            else {
                int at = kPad + x + name;
                put(kPad + x, y + 8, {row.name, row.color, Font::Small});
                int from = kPad + x;
                for (const Piece& p : row.says) {
                    const int pw = p.room();
                    if (at + pw > width - kPad && at > kPad + name) strip(from, y + 8, at - 6), from = at = kPad + name, y += kHigh, wide = std::min(wide, width - 2 * kPad);
                    put(at, p.font == Font::Big ? y + 5 : y + 8, p), at += pw + 6;
                }
                strip(from, y + 8, at - 6);
            }
            w = std::max(w, x + wide), x += wide + kBetween;
        }
        w += 2 * kPad, h = y + kHigh + 6;
    } else {
        w = std::min(width, kWide);
        int names = 0, y = kPad;
        for (const Row& row : all) names = std::max(names, row.name.empty() ? 0 : Canvas::text_width(row.name) + 7);
        for (const Row& row : all) {
            const Rect wide{kPad, y, w - 2 * kPad, 0};
            if (row.graph) {
                graph_ = {wide.x, y, wide.w, kGraph}, y += kGraph + 5;
                continue;
            }
            if (!row.bars.empty()) {
                columns({wide.x, y, wide.w, 12}, row.bars, row.color), y += 12 + 5;
                continue;
            }
            const bool big = row.says.front().font == Font::Big;
            put(wide.x, y + (big ? 5 : 0), {row.name, row.color, Font::Small});
            int x = wide.x + names, from = wide.x;
            for (const Piece& p : row.says) {
                const int pw = p.room();
                if (x + pw > wide.right() && x > wide.x + names) strip(from, y, x - 8), from = x = wide.x + names, y += kLine;
                put(x, y + (big && p.font != Font::Big ? 5 : 0), p), x += pw + 8;
            }
            strip(from, y + (big ? 5 : 0), x - 8);
            y += big ? kLine + 5 : kLine;
            if (known(row.amount)) meter({wide.x, y - 2, wide.w, 2}, row.amount, row.color), y += 5;
        }
        h = y - 5 + kPad;
    }
    if (all.empty()) w = h = 0;
    w_ = w, h_ = h, whole_ = under_ = {};
    if (!w) return;
    Canvas layer;
    layer.resize(w + 2 * kSoft, h + 2 * kSoft), layer.clear(0);
    const Rect box{kSoft, kSoft, w, h};
    if (look.back > 0) {
        layer.fill_round(box, t.panel, app.look.panel());
        draw_panel(app, layer, box);
        const Image solid = layer.image();
        layer.clear(0), layer.blend(solid, 0, 0, look.back);
    }
    Canvas ink;
    ink.resize(w, h), ink.clear(0);
    for (const Rect& r : strips) ink.fill(r, see_through(brand::black, 0.6f));
    for (const auto& mark : marks) mark(ink);
    layer.blend(ink.image(), kSoft, kSoft);
    whole_ = layer.image();
}

void StatsPanel::draw_graph(App& app, Canvas& c, const Rect& r) const {
    const Theme& t = app.theme();
    const bool bare = app.settings.stats.back < 0.5f;
    c.fill(r, bare ? see_through(brand::black, 0.45f) : see_through(mix(t.panel, t.text, 0.16f), 0.5f));
    const int n = int(std::min(frames.size(), size_t(r.w)));
    if (!n) return;
    float slowest = 0, sum = 0;
    for (int i = 0; i < n; ++i) slowest = std::max(slowest, frames.ago(size_t(i))), sum += frames.ago(size_t(i));
    const float mean = sum / float(n);
    // Pick the smallest scale that fits all values with the average near the middle.
    float top = 0.2f;
    for (float step : {0.1f, 0.05f, 1 / 30.f, 0.02f, 0.01f})
        if (slowest <= step && mean * 1.6f <= step) top = step;
    auto high = [&](float seconds) { return r.bottom() - 1 - int(std::lround(std::min(seconds / top, 1.f) * float(r.h - 1))); };
    int before = high(frames.ago(size_t(n - 1)));
    for (int i = n - 1; i >= 0; --i) {
        const float took = frames.ago(size_t(i));
        const int y = high(took), from = std::min(y, before), to = std::max(y, before);
        c.fill({r.right() - 1 - i, from, 1, to - from + 1}, took > mean * 2 ? kHot : took > mean * 1.5f ? kWarm : kGame);
        before = y;
    }
}

void StatsPanel::ready(App& app, const Reading& now, const Of& of, int width) {
    const Stats& s = app.settings.stats;
    const std::vector<int> key{width, int(of.made.kind), now.serial > 0, s.bar, int(std::lround(s.back * 10)), int(s.shown.to_ulong()), app.settings.dark, app.look.version,
                               portuguese(), of.width, of.height, int(app.theme().panel), int(app.theme().text)};
    if (key == key_ && app.time >= made_ && app.time - made_ < 0.5) return;
    make(app, now, of, width), key_ = key, made_ = app.time;
}

void StatsPanel::put(App& app, Canvas& c, int x, int y) {
    if (whole_.empty()) return;
    const Rect at = intersect({x - kSoft, y - kSoft, whole_.w, whole_.h}, c.bounds()), clip = c.clip();
    const bool keeps = clip.w == c.w() && clip.h == c.h() && at.w > 0;
    auto line = [&](int row) { return &c.image().px[size_t(at.y + row) * size_t(c.w()) + size_t(at.x)]; };
    const size_t wide = size_t(std::max(0, at.w));
    bool same = keeps && under_.w == at.w && under_.h == at.h;
    for (int row = 0; same && row < at.h; ++row) same = std::memcmp(line(row), &under_.at(0, row), wide * sizeof(Color)) == 0;
    if (same) c.blit(over_, {0, 0, at.w, at.h}, at.x, at.y);
    else {
        auto copy = [&](Image& to) {
            to = Image(at.w, at.h);
            for (int row = 0; row < at.h; ++row) std::copy_n(line(row), wide, &to.at(0, row));
        };
        if (keeps) copy(under_);
        c.blend(whole_, x - kSoft, y - kSoft);
        if (keeps) copy(over_);
    }
    if (graph_.w) draw_graph(app, c, graph_.moved(x, y));
}

Rect StatsPanel::draw_at(App& app, Canvas& c, const Reading& now, const Of& of, int x, int y, int width) {
    ready(app, now, of, width);
    put(app, c, x, y);
    return {x, y, w_, h_};
}

Rect StatsPanel::draw(App& app, Canvas& c, const Reading& now, const Of& of) {
    ready(app, now, of, c.w() - 2 * kEdge);
    const StatsPlace& place = stats_place(app.settings.stats.place);
    auto at = [](int side, int room, int length) { return side < 0 ? kEdge : side > 0 ? room - kEdge - length : (room - length) / 2; };
    // Move down while the player bubble is visible in that corner.
    const int down = place.y < 0 && (place.x < 0 || app.settings.stats.bar || at(place.x, c.w(), w_) < 60) ? app.player_bubble.under() : 0;
    const Rect r{at(place.x, c.w(), w_), at(place.y, c.h(), h_) + down, w_, h_};
    put(app, c, r.x, r.y);
    return r;
}

}  // namespace catui
