#include "ui/widgets.hpp"
#include "ui/notices.hpp"
#include "ui/avatar.hpp"
#include "ui/wallpaper.hpp"
#include "ui/waves.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iterator>
#include <map>
#include <sstream>
#include <tuple>

namespace catui {

namespace mask {
const char* const warning[8] = {"....#....", "...###...", "...#.#...", "..##.##..", "..##.##..", ".#######.", ".###.###.", "#########"};
const char* const leave[7] = {"####.....", "#.....#..", "#......#.", "#..######", "#......#.", "#.....#..", "####....."};
const char* const trash[7] = {"...###...", "#########", ".#.....#.", ".#.#.#.#.", ".#.#.#.#.", ".#.....#.", "..#####.."};
const char* const plug[7] = {"..#...#..", "..#...#..", ".#######.", ".#.....#.", "..#...#..", "...###...", "....#...."};
const char* const pencil[7] = {"......##.", ".....#..#", "....#..#.", "...#..#..", "..#..#...", ".###.#...", ".##......"};
const char* const move[7] = {"....#....", "...###...", ".#..#..#.", "#########", ".#..#..#.", "...###...", "....#...."};
const char* const resize[7] = {"####.....", "##.......", "#.#......", "...#.#...", "......#.#", ".......##", ".....####"};
const char* const sliders[7] = {"..#......", "#########", "..#......", ".........", "......#..", "#########", "......#.."};
const char* const save[7] = {"#######..", "#.#..#.#.", "#.####..#", "#.......#", "#.#####.#", "#.#...#.#", "#########"};
const char* const picture[7] = {"#########", "#.....#.#", "#..#....#", "#.###...#", "#######.#", "#########", "#########"};
const char* const info[7] = {"..#####..", ".#..#..#.", "#.......#", "#...#...#", "#...#...#", ".#..#..#.", "..#####.."};
const char* const chip[7] = {".#.#.#.#.", "#########", ".#.....#.", "##.###.##", ".#.....#.", "#########", ".#.#.#.#."};
const char* const icons[7] = {"####.####", "#..#.#..#", "####.####", ".........", "####.####", "#..#.#..#", "####.####"};
const char* const monitor[7] = {"#########", "#.......#", "#.......#", "#.......#", "#########", "....#....", "..#####.."};
const char* const layers[7] = {"######...", "#....#...", "#..######", "#..#.#..#", "######..#", "...#....#", "...######"};
const char* const import[7] = {"....#....", "....#....", "..#.#.#..", "...###...", "#...#...#", "#.......#", "#########"};
const char* const pad[7] = {".#######.", "#.......#", "#.#...#.#", "###..#.##", "#.#...#.#", "#.......#", ".##...##."};
const char* const folder[7] = {"####.....", "#..#####.", "#.......#", "#.......#", "#.......#", "#.......#", "#########"};
const char* const trophy[7] = {"#.#####.#", "#.#####.#", ".#.###.#.", "...###...", "....#....", "...###...", "..#####.."};
const char* const speaker[7] = {"...#.....", "..##..#..", "####...#.", "####.#.#.", "####...#.", "..##..#..", "...#....."};
const char* const mute[7] = {"...#.....", "..##.....", "####.#..#", "####..##.", "####..##.", "..##.#..#", "...#....."};
const char* const palette[7] = {"..#####..", ".#.#.#.#.", "#.......#", "#.#...###", "#.....#..", ".#....#..", "..####..."};
const char* const note[7] = {"...####..", "...####..", "...#..#..", "...#..#..", ".###.##..", ".###.##..", "........."};
const char* const drum[7] = {"#.......#", ".#.....#.", "..#####..", ".#######.", ".#.....#.", ".#.....#.", "..#####.."};
const char* const wave[7] = {"..#......", ".###.....", "##.##...#", "#...#...#", "....##.##", ".....###.", "......#.."};
const char* const guitar[7] = {".......##", "......#..", ".##..#...", "#####....", "##.##....", "#####....", ".###....."};
const char* const fast[7] = {"#...#....", "##..##...", "###.###..", "########.", "###.###..", "##..##...", "#...#...."};
const char* const undo[7] = {"..#......", ".##......", "#######..", ".##....#.", "..#....#.", ".......#.", "..#####.."};
const char* const sync[7] = {"..#####.#", ".#.....##", "......###", ".........", "###......", "##.....#.", "#.#####.."};
const char* const copy[7] = {"..######.", "..#....#.", "####...#.", "#..#...#.", "#..#####.", "#..#.....", "####....."};
const char* const paste[7] = {"..###..", "#######", "#.....#", "#.###.#", "#.....#", "#.###.#", "#######"};
const char* const send[7] = {"......###", "...####.#", "####...##", ".##...##.", "...#.##..", "...###...", "....#...."};
const char* const stop[7] = {".......", ".#####.", ".#####.", ".#####.", ".#####.", ".#####.", "......."};
const char* const store[7] = {"#########", "#.#.#.#.#", "#########", ".#.....#.", ".#.###.#.", ".#.#.#.#.", ".#######."};
const char* const wrench[7] = {"......#.#", "......###", ".....##..", "....##...", "...##....", ".###.....", ".##......"};
const char* const key[7] = {".........", ".###.....", "#...#....", "#...#####", "#...#.#.#", ".###.....", "........."};
const char* const at[7] = {"..#####..", ".#.....#.", "#..##.#.#", "#.#..##.#", "#..##.##.", ".#.......", "..#####.."};
const char* const discord[7] = {".#######.", "#########", "##..#..##", "##..#..##", "#########", "##.###.##", ".#.....#."};
const char* const chat[7] = {".#######.", "#########", "##.#.#.##", "#########", ".#######.", "..##.....", ".#......."};
const char* const eye[7] = {"..#####..", ".#.....#.", "#..###..#", "#..###..#", "#..###..#", ".#.....#.", "..#####.."};
const char* const no_eye[7] = {"#.#####..", ".##....#.", "#.####..#", "#..##...#", "#..#.##.#", ".#....##.", "..#####.#"};
const char* const people[7] = {"..##.....", ".####.##.", ".####.##.", "..##.....", ".####.##.", "########.", "########."};
const char* const person_off[7] = {"..##.....", ".####....", ".####....", "..##..###", ".####....", "######...", "######..."};
const char* const bell[7] = {"....#....", "..#####..", "..#####..", "..#####..", ".#######.", ".........", "...###..."};
const char* const play[7] = {"##.....", "####...", "######.", "#######", "######.", "####...", "##....."};
const char* const clock[7] = {"..###..", ".#...#.", "#..#..#", "#..##.#", "#.....#", ".#...#.", "..###.."};
const char* const calendar[7] = {"#.#.#.#", "#######", "#.....#", "#.#.#.#", "#.....#", "#.#.#.#", "#######"};
const char* const arrow_down[5] = {"..#..", "..#..", "#.#.#", ".###.", "..#.."};
const char* const wifi[3][11] = {
    {"...............", "...............", "...............", "...............", "...............", "...............", "...............", "...............", "......###......", "......###......", ".......#......."},
    {"...............", "...............", "...............", "...............", ".....#####.....", "...#########...", "...##.....##...", "...............", "...............", "...............", "..............."},
    {"....#######....", "..###########..", ".####.....####.", ".##.........##.", "...............", "...............", "...............", "...............", "...............", "...............", "..............."},
};
const char* const bluetooth[12] = {"...##...", "...###..", "...####.", "##.##.##", ".######.", "..####..", "..####..", ".######.", "##.##.##", "...####.", "...###..", "...##..."};
const char* const bolt[8] = {"...##.", "..##..", ".##...", "#####.", ".#####", "...##.", "..##..", ".##..."};
}  // namespace mask

const Image& emulator_icon(const std::string& id, IconCut cut) {
    static std::map<std::string, Image> kept;
    const std::string name = id == "melondsds" ? "melonds" : id == "mupen64plus_next_gles3" ? "mupen64plus_next" : id;
    const std::string file = (cut == IconCut::Disc ? "cores/disc/" : cut == IconCut::Big ? "cores/big/" : "cores/") + name + ".png";
    auto [it, fresh] = kept.try_emplace(file);
    if (fresh) it->second = load_image(asset_path(file).string());
    return it->second;
}


static bool g_still = false;
void set_still(bool still) { g_still = still; }
bool still() { return g_still; }

float ease_out(float t) {
    if (g_still) return 1;
    t = 1 - std::clamp(t, 0.f, 1.f);
    return 1 - t * t * t;
}
float ease_back(float t, float bounce) {
    if (g_still) return 1;
    t = std::clamp(t, 0.f, 1.f) - 1;
    return 1 + t * t * ((bounce + 1) * t + bounce);
}
float follow(float from, float to, double dt, float speed) {
    if (g_still) return to;
    float next = to + (from - to) * std::exp(-speed * float(dt));
    return std::fabs(next - to) < 0.3f ? to : next;
}

static const char* const kHead[] = {"..#.........#..", ".###.......###.", ".####.....####.", ".#############.", "###############", "###############",
                                    "###..#####..###", "###..#####..###", "###############", "#######.#######", ".#############.", "...#########..."};

void draw_head(Canvas& c, int x, int y, Color fur) { c.mask(kHead, 12, x, y, fur); }

namespace icon {
static bool disc(float x, float y, float cx, float cy, float rx, float ry) { return (x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry) <= 1; }
static bool box(float x, float y, float cx, float cy, float w, float h) { return std::fabs(x - cx) <= w && std::fabs(y - cy) <= h; }

bool house(float x, float y) {
    const bool roof = y >= -0.68f && y <= 0.02f && std::fabs(x) <= 0.06f + (y + 0.68f) * 1.06f, walls = box(x, y, 0, 0.28f, 0.55f, 0.34f);
    return (roof || walls) && !box(x, y, -0.24f, 0.12f, 0.11f, 0.11f) && !box(x, y, 0.22f, 0.45f, 0.11f, 0.2f);
}
bool pad(float x, float y) {
    const float ax = std::fabs(x);
    const bool body = box(x, y, 0, -0.06f, 0.5f, 0.32f) || disc(ax, y, 0.46f, -0.08f, 0.3f, 0.36f) || disc(ax, y, 0.54f, 0.2f, 0.23f, 0.34f);
    const bool cross = box(x, y, -0.38f, -0.1f, 0.17f, 0.06f) || box(x, y, -0.38f, -0.1f, 0.06f, 0.17f);
    return body && !disc(x, y, 0, 0.42f, 0.34f, 0.26f) && !cross && !disc(x, y, 0.28f, -0.02f, 0.08f, 0.08f) && !disc(x, y, 0.47f, -0.18f, 0.08f, 0.08f);
}
bool cup(float x, float y) {
    const float ax = std::fabs(x);
    const bool bowl = box(x, y, 0, -0.42f, 0.44f, 0.24f) || (y > -0.2f && disc(x, y, 0, -0.2f, 0.44f, 0.42f));
    const bool handle = disc(ax, y, 0.48f, -0.34f, 0.28f, 0.26f) && !disc(ax, y, 0.48f, -0.34f, 0.15f, 0.13f);
    return ((bowl || handle) && !disc(x, y, 0, -0.28f, 0.13f, 0.13f)) || box(x, y, 0, 0.35f, 0.1f, 0.2f) || box(x, y, 0, 0.56f, 0.34f, 0.1f);
}
bool person(float x, float y) { return disc(x, y, 0, -0.32f, 0.33f, 0.33f) || (y <= 0.64f && disc(x, y, 0, 0.62f, 0.56f, 0.52f)); }
bool gears(float x, float y) {
    for (auto [cx, cy] : {std::pair{-0.32f, -0.38f}, {0.4f, 0.02f}, {-0.3f, 0.42f}}) {
        const float dx = x - cx, dy = y - cy, d = std::hypot(dx, dy), tooth = std::cos(std::atan2(dy, dx) * 8) > 0 ? 0.34f : 0.27f;
        if (d <= tooth) return d >= 0.12f;
    }
    return false;
}
bool bag(float x, float y) {
    if (y >= -0.25f && y <= 0.8f && std::abs(x) <= 0.7f) return true;
    const float d = std::hypot(x, y + 0.25f);
    return y < -0.25f && d >= 0.24f && d <= 0.42f;
}
bool card(float x, float y) {
    if (std::abs(x) > 0.66f || std::abs(y) > 0.82f || x - y > 1.12f) return false;
    if (y < -0.28f && y > -0.62f) return std::fmod(x + 2.0f, 0.3f) > 0.13f;
    return !(std::abs(x) < 0.42f && y > 0.02f && y < 0.56f);
}
bool robot(float x, float y) {
    const float ax = std::fabs(x);
    const bool dome = y <= -0.18f && disc(x, y, 0, -0.18f, 0.5f, 0.44f) && !disc(ax, y, 0.2f, -0.36f, 0.08f, 0.08f);
    const bool antenna = y >= -0.8f && y <= -0.5f && std::fabs(ax - 0.2f - (-0.5f - y) * 0.6f) <= 0.06f;
    const bool body = box(x, y, 0, 0.16f, 0.5f, 0.26f), arm = box(ax, y, 0.68f, 0.1f, 0.09f, 0.2f), leg = box(ax, y, 0.21f, 0.56f, 0.1f, 0.16f);
    return dome || antenna || body || arm || leg;
}
bool head(float x, float y) {
    const int col = int((x + 1) / 2 * 15), row = int((y + 1) / 2 * 12);
    return col >= 0 && col < 15 && row >= 0 && row < 12 && kHead[row][col] == '#';
}
}  // namespace icon

void draw_switch(App& app, Canvas& c, int right, int mid, bool on, float since, bool quiet, int high) {
    const Theme& t = app.theme();
    const float change = ease_out(std::min(1.f, since / 0.16f));
    const int w = high * 11 / 6, half = high / 2;
    const Rect pill{right - w, mid - half, w, high};
    c.fill_round(pill, on ? (quiet ? t.dim : app.look.accent) : t.panel_light, half);
    const int from = on ? pill.x + half : pill.right() - half, to = on ? pill.right() - half : pill.x + half;
    c.circle(from + int(std::lround(float(to - from) * change)), mid, half - 2, on ? brand::cream : t.dim);
}

// Seconds at each end, and scroll speed in pixels per second.
static constexpr float kFitWait = 1.1f, kFitSpeed = 28;
static float fitted_cycle(int over) { return over > 0 ? 2 * (kFitWait + float(over) / kFitSpeed) : 0; }
float fitted_turn(float held, std::initializer_list<int> overs, size_t which) {
    if (held < 0) return -1;
    float all = 0, from = 0;
    size_t i = 0;
    for (int over : overs) {
        if (i++ == which) from = all;
        all += fitted_cycle(over);
    }
    if (all <= 0) return -1;
    const float at = std::fmod(held, all) - from;
    return at >= 0 && at < fitted_cycle(*(overs.begin() + which)) ? at : -1;
}

void draw_fitted(App&, Canvas& c, int x, int y, int width, std::string_view s, Color color, float held, Font font) {
    const int over = Canvas::text_width(s, font) - width;
    if (over <= 0) return c.text(x, y, s, color, font);
    constexpr float kWait = kFitWait;
    const float go = float(over) / kFitSpeed, p = held < 0 ? 0 : std::fmod(held, fitted_cycle(over));
    float k = p < kWait ? 0 : p < kWait + go ? (p - kWait) / go : p < 2 * kWait + go ? 1 : 1 - (p - 2 * kWait - go) / go;
    k = k * k * (3 - 2 * k);
    // Fade the side with hidden text instead of using "...", so nothing pops in or out when it
    // starts moving.
    const int shift = int(std::lround(k * float(over))), top = 3, high = (font == Font::Big ? 10 : 5) + top + 3, fade = font == Font::Big ? 16 : 10;
    static Canvas line;
    line.resize(width, high);
    line.clear(0);
    line.text(-shift, top, s, color, font);
    Image out = line.image();
    for (int px = 0; px < width; ++px) {
        float a = 1;
        if (shift > 0) a = std::min(a, float(px) / float(fade));
        if (shift < over) a = std::min(a, float(width - 1 - px) / float(fade));
        if (a >= 1) continue;
        a = std::max(0.f, a);
        for (int py = 0; py < high; ++py) {
            Color& v = out.at(px, py);
            v = (v & 0xffffffu) | uint32_t(std::lround(float(v >> 24) * a)) << 24;
        }
    }
    c.blend(out, x, y - top);
}

void draw_download(App& app, Canvas& c, const Rect& r, bool coming) {
    const int d = std::max(16, std::min(r.w, r.h) * 2 / 5);
    const Rect disc{r.cx() - d / 2, r.cy() - d / 2, d, d};
    c.fill_round(disc, see_through(app.theme().panel, 0.85f), d / 2);
    if (coming) return draw_loading(app, c, disc.cx(), disc.cy(), d / 2 - 4);
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            if (mask::arrow_down[y][x] == '#') c.fill({disc.cx() - 5 + x * 2, disc.cy() - 5 + y * 2, 2, 2}, app.look.accent);
}

void draw_ffmpeg(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const StoreItem* ffmpeg = app.store.find(kFfmpeg);
    const bool coming = app.store.bringing() == kFfmpeg, waits = app.store.queued(kFfmpeg) || app.store.wanted == kFfmpeg;
    const std::vector<std::string> why = wrap(tr("gifs e vídeos tocam com o ffmpeg do catui. ele vem da loja uma vez só e fica nos arquivos do catui.",
                                                 "gifs and videos play with the ffmpeg of catui. it comes from the store once and stays in the files of catui."),
                                              r.w - 4);
    const int tall = 42 + 12 + int(why.size()) * 9 + 14 + 11 + 8, top = r.y + std::max(0, (r.h - tall) / 2);
    const Rect card{r.x, top, r.w, 42};
    c.fill_round(card, mix(t.panel, t.back, 0.2f), 6);
    const Rect mark{card.x + 7, card.y + 7, 28, 28};
    c.fill_round(mark, app.look.accent, 6);
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 7; ++x)
            if (mask::play[y][x] == '#') c.fill({mark.cx() - 6 + x * 2, mark.cy() - 7 + y * 2, 2, 2}, brand::cream);
    c.text(mark.right() + 9, card.y + 9, "ffmpeg", t.text, Font::Big);
    std::string about;
    if (ffmpeg) {
        char size[32];
        std::snprintf(size, sizeof size, "%.0f MB", double(ffmpeg->size) / double(1 << 20));
        about = tr("versão ", "version ") + ffmpeg->version + " // " + size;
    } else about = app.store.read || app.store.failed ? tr("a loja ainda não o tem", "the store has none yet") : tr("quer baixar o ffmpeg?", "download ffmpeg?");
    draw_fitted(app, c, mark.right() + 9, card.y + 25, card.right() - 8 - (mark.right() + 9), about, t.dim);
    int y = card.bottom() + 12;
    for (const std::string& l : why) c.text(r.x + 2, y, l, t.dim), y += 9;
    const Rect bar{r.x, y + 14 + 11 - 9, r.w, 8};
    const std::string now = coming ? app.store.status : waits ? tr("esperando a loja...", "waiting for the store...") : tr("pronto para baixar", "ready to download");
    std::string right;
    if (coming && app.store.progress >= 0) {
        right = std::to_string(int(app.store.progress * 100)) + "%";
        if (app.store.speed > 0) right += " // " + std::to_string(int(app.store.speed / float(1 << 20) * 10) / 10) + "." + std::to_string(int(app.store.speed / float(1 << 20) * 10) % 10) + " MB/S";
    }
    const int right_w = Canvas::text_width(right);
    if (!right.empty()) c.text(bar.right() - right_w, bar.y - 11, right, t.text);
    draw_fitted(app, c, r.x, bar.y - 11, bar.w - right_w - 8, now, coming ? t.text : t.dim);
    c.fill_round(bar, t.panel_light, 3);
    if (coming && app.store.progress >= 0) c.fill_round({bar.x, bar.y, std::max(6, int(float(bar.w) * app.store.progress)), bar.h}, app.look.accent, 3);
    else if (coming || waits) {
        const int run = bar.w / 4, at = int(std::fmod(app.time * 0.8, 1.0) * double(bar.w + run)) - run;
        const Rect lit = intersect({bar.x + at, bar.y, run, bar.h}, bar);
        if (lit.w > 0) c.fill_round(lit, see_through(app.look.accent, 0.7f), 3);
    }
}

bool bring_ffmpeg(App& app) {
    if (app.store.bringing() == kFfmpeg || app.store.queued(kFfmpeg) || app.store.wanted == kFfmpeg) return app.mixer.sfx("back"), false;
    app.store.wanted = kFfmpeg;
    return app.mixer.sfx("ok"), true;
}

std::string when_text(int64_t at) {
    if (at <= 0) return tr("sem data", "no date");
    const std::time_t then = std::time_t(at), now = std::time(nullptr);
    const std::tm a = *std::localtime(&then), b = *std::localtime(&now);
    char hour[8], text[32];
    std::snprintf(hour, sizeof hour, "%02d:%02d", a.tm_hour, a.tm_min);
    const std::time_t before = now - 24 * 3600;
    const std::tm y = *std::localtime(&before);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return std::string(tr("hoje ", "today ")) + hour;
    if (a.tm_year == y.tm_year && a.tm_yday == y.tm_yday) return std::string(tr("ontem ", "yesterday ")) + hour;
    std::snprintf(text, sizeof text, portuguese() ? "%02d/%02d/%d" : "%02d-%02d-%d", portuguese() ? a.tm_mday : a.tm_mon + 1, portuguese() ? a.tm_mon + 1 : a.tm_mday, a.tm_year + 1900);
    return text;
}

std::string day_text(int64_t at) {
    const std::time_t then = std::time_t(at), now = std::time(nullptr);
    std::tm a = *std::localtime(&then), b = *std::localtime(&now);
    const int year = a.tm_year, month = a.tm_mon, day = a.tm_mday;
    for (std::tm* t : {&a, &b}) t->tm_hour = 12, t->tm_min = t->tm_sec = 0, t->tm_isdst = -1;
    const int days = int(std::lround(std::difftime(std::mktime(&b), std::mktime(&a)) / 86400));
    if (days <= 0) return tr("hoje", "today");
    if (days == 1) return tr("ontem", "yesterday");
    auto ago = [](int n, const char* pt, const char* en) { return portuguese() ? "há " + std::to_string(n) + pt : std::to_string(n) + en; };
    if (days < 14) return ago(days, " dias", " days ago");
    if (days < 35) return ago(days / 7, " semanas", " weeks ago");
    static const char* const pt[] = {"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"};
    static const char* const en[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    const std::string name = tr(pt[month], en[month]);
    if (year != b.tm_year) return name + tr(" de ", " ") + std::to_string(year + 1900);
    return portuguese() ? std::to_string(day) + " de " + name : name + " " + std::to_string(day);
}

std::string time_text(int64_t seconds) {
    const int64_t minutes = std::max<int64_t>(1, seconds / 60);
    if (minutes < 60) return std::to_string(minutes) + " min";
    const std::string hours = std::to_string(minutes / 60) + " h";
    return minutes >= 6000 || minutes % 60 == 0 ? hours : hours + " " + std::to_string(minutes % 60) + " min";
}

std::string size_text(uint64_t bytes) {
    char text[24];
    if (bytes < 1024) std::snprintf(text, sizeof text, "%d B", int(bytes));
    else if (bytes < 1 << 20) std::snprintf(text, sizeof text, "%d KB", int(bytes / 1024));
    else if (bytes < 1 << 30) std::snprintf(text, sizeof text, "%.1f MB", double(bytes) / (1 << 20));
    else std::snprintf(text, sizeof text, "%.*f GB", bytes < 100ull << 30 ? 1 : 0, double(bytes) / (1 << 30));
    return text;
}

void HoldAsk::open(App& app) { open_ = true, let_go_ = false, hold_ = 0, app.mixer.sfx("open"); }

bool HoldAsk::act(App& app, Act a) {
    if (!open_) return false;
    if (a == Act::Back || a == Act::Menu) open_ = false, app.mixer.sfx("back");
    return true;
}

bool HoldAsk::update(App& app, double dt) {
    constexpr float kHold = 1.4f;
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    const bool held = app.input.holding(Act::Ok);
    if (!held) let_go_ = true;
    hold_ = open_ && held && let_go_ ? hold_ + float(dt) / kHold : std::max(0.f, hold_ - float(dt) * 3);
    if (!open_ || hold_ < 1) return false;
    return open_ = false, true;
}

void HoldAsk::draw(App& app, Canvas& c, const std::string& ask, const std::string& gone, const std::string& stays, const std::function<void(Canvas&, const Rect&)>& face, const char* word) {
    if (out_ <= 0) return;
    const Theme& t = app.theme();
    const Color red = notice_color(NoticeKind::Alert);
    const int w = std::min(320, c.w() - 20), h = std::min((w < 240 ? 160 : 112) + popup_foot(app), c.h() - 20);
    draw_popup(app, c, layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, out_, open_, {{Act::Back, tr("cancelar", "cancel")}}, [&](Canvas& on, const Rect& body) {
        const float full = std::min(1.f, hold_);
        const int shake = full > 0 && !still() ? int(std::lround(std::sin(app.time * 70) * (0.6 + full * 1.8))) : 0;
        face(on, {body.x + 14 + shake, body.y + 14, 44, 44});
        const int x = body.x + 14 + 44 + 14, room = body.right() - 14 - x;
        const bool big = Canvas::text_width(ask, Font::Big) <= room;
        on.text(x, body.y + (big ? 14 : 17), big ? ask : ellipsis(ask, room), t.text, big ? Font::Big : Font::Small);
        int y = body.y + 32;
        auto say = [&](const std::string& text, Color ink) {
            for (const std::string& line : wrap(text, room, Font::Thin)) on.text(x, y, line, ink, Font::Thin), y += 9;
            y += 3;
        };
        say(gone, red), say(stays, t.dim);
        const Rect bar{body.x + 14, body.bottom() - 8 - 21, body.w - 28, 21};
        if (!word) word = tr("segure para apagar", "hold to delete");
        const int kw = key_width(app, Act::Ok), wx = bar.cx() - (kw + 7 + Canvas::text_width(word)) / 2;
        draw_panel(app, on, bar);
        on.text(wx + kw + 7, bar.y + 8, word, t.text);
        const Rect was = on.clip();
        on.set_clip(intersect(was, {bar.x, bar.y, int(std::lround(full * float(bar.w))), bar.h}));
        on.fill_round(bar, red, app.look.panel());
        on.text(wx + kw + 7, bar.y + 8, word, brand::ink);
        on.set_clip(was);
        draw_key(app, on, Act::Ok, wx, bar.y + 4);
        app.spots.button(on, bar, Act::Ok);
    });
}

void draw_mask(Canvas& c, const char* const* icon, int cx, int cy, int times, Color ink) {
    const int wide = int(std::strlen(icon[0]));
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < wide; ++x)
            if (icon[y][x] == '#') c.fill({cx - wide * times / 2 + x * times, cy - 7 * times / 2 + y * times, times, times}, ink);
}

void draw_more(App& app, Canvas& c, int tip_x, int tip_y, Toward way, int hidden) {
    const float seen = std::clamp(float(hidden) / 24.f, 0.f, 1.f);
    if (seen <= 0) return;
    constexpr int kHalf = 3;
    app.spots.button(c, {tip_x - 6, tip_y - 6, 12, 12}, way == Toward::Left ? Act::Left : way == Toward::Right ? Act::Right : way == Toward::Up ? Act::Up : Act::Down);
    const int nudge = int(std::lround(std::sin(app.time * 5) * 1.5));
    const Color ink = see_through(app.theme().text, seen);
    for (int k = -kHalf; k <= kHalf; ++k) {
        const int d = std::abs(k);
        switch (way) {
            case Toward::Left: c.fill({tip_x - nudge + d, tip_y + k, 2, 1}, ink); break;
            case Toward::Right: c.fill({tip_x + nudge - d - 2, tip_y + k, 2, 1}, ink); break;
            case Toward::Up: c.fill({tip_x + k, tip_y - nudge + d, 1, 2}, ink); break;
            case Toward::Down: c.fill({tip_x + k, tip_y + nudge - d - 2, 1, 2}, ink); break;
        }
    }
}

void draw_more_beside(App& app, Canvas& c, int from, int to, const Rect& seen, int above, int below, ListRoll* roll) {
    constexpr int kInset = 6;
    constexpr float kPress = 88;
    const int x = (from + to - 1) / 2;
    auto arrow = [&](int y, Toward way, int hidden, float by) {
        draw_more(app, c, x, y, way, hidden);
        if (roll && hidden > 0) app.spots.add(c, {x - 8, y - 8, 16, 16}, nullptr, [roll, by](App&) { roll->move(by); });
    };
    arrow(seen.y + kInset, Toward::Up, above, -kPress), arrow(seen.bottom() - kInset, Toward::Down, below, kPress);
}

void draw_choice(App& app, Canvas& c, int right, int mid, int w, std::string_view text, bool focused, float since, int way, bool quiet, float held, int high) {
    const Theme& t = app.theme();
    const float change = ease_out(std::min(1.f, since / 0.16f));
    const bool buttons = high > 16;
    const Rect b{right - w, mid - high / 2, w, high};
    if (!buttons) draw_panel(app, c, b);
    const int slide = int(std::lround((1 - change) * 8 * float(way)));
    const Rect was = c.clip();
    const int arrows = buttons ? 34 : 15;  // Width of an arrow and its gap.
    c.set_clip(intersect({b.x + arrows, b.y, b.w - 2 * arrows, b.h}, was));
    if (const int tw = Canvas::text_width(text); text.empty()) {
    } else if (tw <= b.w - 2 * arrows) c.text_center(b.cx() + slide, b.y + (b.h - 5) / 2, text, quiet ? t.dim : t.text);
    else draw_fitted(app, c, b.x + arrows + slide, b.y + (b.h - 5) / 2, b.w - 2 * arrows, text, quiet ? t.dim : t.text, focused ? held : -1);
    c.set_clip(was);
    const bool lit = focused && since < 0.14f;
    const bool less = app.spots.button(c, {b.x, b.y, arrows + 3, b.h}, Act::Left), more = app.spots.button(c, {b.right() - arrows - 3, b.y, arrows + 3, b.h}, Act::Right);
    if (buttons) {
        const Color ink = quiet ? t.dim : t.text;
        const int side = arrows - 4;
        c.fill_round({b.x, b.y, side, b.h}, t.panel_light, app.look.key()), c.fill_round({b.right() - side, b.y, side, b.h}, t.panel_light, app.look.key());
        c.text_center(b.x + side / 2, mid - 2, "<", less || (lit && way < 0) ? app.look.accent : ink);
        c.text_center(b.right() - side / 2, mid - 2, ">", more || (lit && way > 0) ? app.look.accent : ink);
        return;
    }
    c.text(b.x + 6, b.y + 6, "<", less || (lit && way < 0) ? app.look.accent : focused ? t.text : t.dim);
    c.text(b.right() - 10, b.y + 6, ">", more || (lit && way > 0) ? app.look.accent : focused ? t.text : t.dim);
}

void draw_slider(App& app, Canvas& c, int right, int mid, float value, std::string_view text, bool quiet) {
    const Theme& t = app.theme();
    const Rect number{right - 24, mid - 8, 24, 16}, bar{number.x - 8 - 76, mid - 4, 76, 8};
    app.spots.slide(c, {bar.x, bar.y - 4, bar.w, bar.h + 8}, value);
    c.fill_round(bar, t.panel_light, 4);
    const int filled = int(std::lround(std::clamp(value, 0.f, 1.f) * float(bar.w)));
    if (filled > 0) c.fill_round({bar.x, bar.y, std::max(filled, 8), bar.h}, quiet ? t.dim : app.look.accent, 4);
    draw_panel(app, c, number);
    c.text_center(number.cx(), number.y + (number.h - 5) / 2, text, quiet ? t.dim : t.text);
}

void draw_place_icon(App& app, Canvas& c, const Rect& r, Color color, Shape shape) {
    const int radius = app.look.dock_icon(r.w);
    c.fill_round(r, mix(color, brand::cream, 0.3f), radius);
    c.fill_round(r.grown(-1), color, std::max(0, radius - 1));
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x)
            if (shape((float(x) + 0.5f) / float(r.w) * 2 - 1, (float(y) + 0.5f) / float(r.h) * 2 - 1)) c.fill({r.x + x, r.y + y, 1, 1}, rgb(0xffffff));
}

Still::Key rest_key(App& app, const Canvas& c) {
    return {c.w(), c.h(), app.settings.dark, app.settings.portuguese, int(app.time / 10), app.look.version};
}

void draw_pattern(App&, Canvas& c) { c.clear(0); }

// Caches generated images by size.
template <class Make>
static const Image& kept(const Look& look, int w, int h, int radius, int kind, Make make) {
    static int version = 0;
    static std::map<std::tuple<int, int, int, int>, Image> all;
    if (version != look.version) all.clear(), version = look.version;
    const std::tuple key{w, h, radius, kind};
    if (auto it = all.find(key); it != all.end()) return it->second;
    if (all.size() > 80) all.clear();
    return all[key] = make();
}
static constexpr int kSoft = 14;  // Padding for the shadow and the glow.
static float fade(float d, float reach) {
    float t = std::clamp(1 - d / reach, 0.f, 1.f);
    return t * t;
}

void draw_panel(App& app, Canvas& c, const Rect& r, bool solid, int radius) {
    const bool dark = app.settings.dark;
    if (radius < 0) radius = app.look.panel();
    const bool clear = app.look.material >= 0.5f;
    // Make it more opaque over a running game, so the text is readable.
    const bool busy = solid && clear && !c.backdrop.on();
    const Image& glass = kept(app.look, r.w, r.h, radius, 1 + dark + 2 * solid + 4 * clear + 8 * busy, [&] {
        const Theme& t = app.theme();
        const float w = float(r.w), h = float(r.h), round = float(std::min({radius, r.w / 2, r.h / 2})), bevel = std::min(9.f, h / 3);
        auto at = [&](int x, int y) {
            const float px = float(x - kSoft) + 0.5f, py = float(y - kSoft) + 0.5f, d = edge_distance(px, py, w, h, round);
            const float low = std::clamp(py / h, 0.f, 1.f), below = edge_distance(px, py - 2, w, h, round);
            Color p = see_through(t.shadow, fade(std::max(below, 0.f), 5) * std::min(1.f, (dark ? 0.25f : 0.16f) * app.look.shadow));
            if (in_round(x - kSoft, y - kSoft, r.w, r.h, radius)) {
                Color body = mix(t.panel, t.edge, (dark ? 0.10f : 0.5f) * (1 - low));
                body = mix(body, t.edge, fade(-d, bevel) * (dark ? 0.18f - 0.1f * low : 0.7f));
                if (on_rim(x - kSoft, y - kSoft, r.w, r.h, radius)) body = mix(body, dark ? t.edge : t.panel_light, dark ? 0.55f - 0.25f * low : 0.25f + 0.45f * low);
                const float k = solid ? app.look.front_glass : app.look.glass;
                p = see_through(body, busy ? 0.62f : clear ? k * app.look.clear_glass / app.look.glass * (app.look.material >= 1.5f ? 0.6f : 1.f) : k);
            }
            return p;
        };
        // Rows have the same color along the middle, so calculate it only once.
        Image out(r.w + 2 * kSoft, r.h + 2 * kSoft);
        for (int y = 0; y < out.h; ++y) {
            const float py = float(y - kSoft) + 0.5f;
            auto side = [&](float at_y) { return std::fabs(at_y - h / 2) - h / 2 + round; };
            const float far = round + std::max({-std::min(side(py), 0.f), -std::min(side(py - 2), 0.f), 0.f}) + 2;
            const int from = kSoft + int(std::ceil(far)), to = kSoft + r.w - int(std::ceil(far));
            for (int x = 0; x < out.w; ++x) {
                if (x == from && from + 1 < to) {
                    const Color p = at(x, y);
                    std::fill(&out.at(from, y), &out.at(to, y), p);
                    x = to - 1;
                    continue;
                }
                out.at(x, y) = at(x, y);
            }
        }
        return out;
    });
    if (solid) c.frost(r, radius);
    if (clear) c.glass(r, radius);
    c.blend(glass, r.x - kSoft, r.y - kSoft);
}

void draw_growing_panel(App& app, Canvas& c, const Rect& r, int widest, bool solid) {
    if (r.w >= widest) return draw_panel(app, c, r, solid);
    // Cut outside of the corner highlight, where both halves look the same.
    constexpr int kCut = 12;
    const Rect before = c.clip();
    c.set_clip(intersect(before, {r.x - kSoft, r.y - kSoft, kCut + kSoft, r.h + 2 * kSoft}));
    draw_panel(app, c, {r.x, r.y, widest, r.h}, solid);
    c.set_clip(intersect(before, {r.x + kCut, r.y - kSoft, r.w - kCut + kSoft, r.h + 2 * kSoft}));
    draw_panel(app, c, {r.right() - widest, r.y, widest, r.h}, solid);
    c.set_clip(before);
}

const Image& picture_of(const char* const* mask) {
    static std::map<const char* const*, Image> kept;
    Image& out = kept[mask];
    if (out.empty()) {
        out = Image(9, 7);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 9 && mask[y][x]; ++x) out.at(x, y) = mask[y][x] == '#' ? 0xffffffffu : 0;
    }
    return out;
}

void draw_accent(App& app, Canvas& c, const Image& mask, int x, int y, float alpha) {
    c.shimmer(mask, x, y, app.look.accent, app.look.accent_to, float(app.time) * app.look.speed, alpha);
}

void draw_focus(App& app, Canvas& c, const Rect& r, int radius, float alpha) {
    draw_light(app, c, r, radius, app.look.accent, app.look.accent_to, alpha);
    if (!app.settings.strong_focus || alpha <= 0.05f) return;
    // Accessibility option: a solid 2 pixel outline instead of the animated highlight.
    const Rect out = r.grown(2), seen = intersect(out, c.clip());
    const Color ink = see_through(app.look.accent, std::min(1.f, alpha));
    for (int y = seen.y; y < seen.bottom(); ++y)
        for (int x = seen.x; x < seen.right(); ++x)
            if (in_round(x - out.x, y - out.y, out.w, out.h, radius + 2) && !in_round(x - r.x, y - r.y, r.w, r.h, radius)) c.fill({x, y, 1, 1}, ink);
}

void draw_loading(App& app, Canvas& c, int cx, int cy, int radius) {
    const int size = 2 * radius + 1;
    auto disc = [&](int x, int y, int r) { return (x - radius) * (x - radius) + (y - radius) * (y - radius) <= r * r + r; };
    // Stores the angle of each pixel in the red channel, from 0 to 255 clockwise.
    const Image& ring = kept(app.look, size, size, radius, -3, [&] {
        Image out(size, size);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (disc(x, y, radius) && !disc(x, y, radius - 2)) {
                    const float turn = std::atan2(float(x - radius), float(radius - y)) / 6.2832f;
                    out.at(x, y) = 0xff000000u | uint32_t(int(std::floor((turn - std::floor(turn)) * 256)) & 255);
                }
        return out;
    });
    static Image arc;
    arc.w = arc.h = size, arc.px.assign(size_t(size) * size, 0);
    const int head = int(std::floor(app.time * 1.2 * 256)) & 255;
    for (size_t i = 0; i < arc.px.size(); ++i)
        if (const Color p = ring.px[i]; p >> 24) {
            // Distance to the head of the arc, in 1/256 of a turn.
            const int behind = (head - int(p & 255)) & 255;
            if (behind >= 192) continue;
            const float k = 1 - float(behind) / 192;
            arc.px[i] = see_through(mix(app.look.accent_to, mix(app.look.accent, 0xffffffffu, 0.35f), k), k * k);
        }
    c.blend(arc, cx - radius, cy - radius);
}

void Arrival::keep(const Canvas& c, const fs::path& game, const Rect& r, int radius) {
    const Rect a = intersect(r, c.bounds());
    if (a.w < 1 || a.h < 1) return;
    waiting_ = Image(r.w, r.h);
    for (int y = a.y; y < a.bottom(); ++y)
        for (int x = a.x; x < a.right(); ++x)
            if (in_round(x - r.x, y - r.y, r.w, r.h, radius)) waiting_.at(x - r.x, y - r.y) = c.image().at(x, y) | 0xff000000u;
    waits_ = game;
}

void Arrival::update(App& app, double dt) {
    if (const Game* now = app.library.fetching(); !waits_.empty() && (!now || now->path != waits_)) {
        const auto& games = app.library.games();
        const auto g = std::find_if(games.begin(), games.end(), [&](const Game& g) { return g.path == waits_; });
        if (g != games.end() && !g->art.empty()) was_ = std::move(waiting_), game_ = waits_, t_ = 0;
        waiting_ = {}, waits_.clear();
    }
    if (t_ < 1 && (t_ += float(dt) / 0.6f) >= 1) t_ = 1, was_ = {};
}

void Arrival::draw(Canvas& c, const Rect& r) const {
    const float k = 1 - t_;
    c.blend(was_, r, k * k * (3 - 2 * k));
}

void draw_note(App& app, Canvas& c, const Rect& box, std::string_view text) {
    const std::string note = ellipsis(std::string(text), box.w - 40, Font::Thin);
    draw_panel(app, c, {box.x, box.y, box.w, kNoteHeight}, false, app.look.key());
    c.mask(mask::warning, 8, box.x + 6, box.y + 3, rgb(0xe0504a));
    c.text(box.cx() - Canvas::text_width(note, Font::Thin) / 2, box.y + 5, note, app.theme().dim, Font::Thin);
}

void draw_light(App& app, Canvas& c, const Rect& r, int radius, Color from, Color to, float alpha) {
    const Image& light = kept(app.look, r.w, r.h, radius, 0, [&] {
        Image out(r.w + 2 * kSoft, r.h + 2 * kSoft);
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x) {
                float d = edge_distance(float(x - kSoft) + 0.5f, float(y - kSoft) + 0.5f, float(r.w), float(r.h), float(radius));
                const int ix = x - kSoft, iy = y - kSoft;
                // Short outer glow, faint enough not to look like a second border.
                const float out_t = std::clamp(1 - std::max(0.f, d) / 7.f, 0.f, 1.f);
                float a = out_t * out_t * out_t * 0.16f * app.look.halo;
                if (in_round(ix, iy, r.w, r.h, radius)) a = in_round(ix - 2, iy - 2, r.w - 4, r.h - 4, std::max(0, radius - 2)) ? fade(std::max(0.f, -d - 2), 5) * 0.45f : 1;
                out.at(x, y) = see_through(brand::cream, a);
            }
        return out;
    });
    c.shimmer(light, r.x - kSoft, r.y - kSoft, from, to, float(app.time) * app.look.speed, alpha);
}

void draw_button(App& app, Canvas& c, const Rect& r, std::string_view text, bool chosen, Color tint) {
    c.fill_round(r, chosen ? (tint ? tint : app.look.accent) : app.theme().text, app.look.key());
    c.text_center(r.cx(), r.y + (r.h - 5) / 2, text, chosen ? brand::ink : app.theme().panel);
}

int row_button_width(std::string_view text) { return text.empty() ? 25 : std::max(64, Canvas::text_width(text) + 30); }

void draw_row_button(App& app, Canvas& c, const Rect& r, const char* const* icon, std::string_view text, bool chosen, bool pressed) {
    draw_button(app, c, pressed ? Rect{r.x, r.y + 1, r.w, r.h - 1} : r, "", chosen);
    const Color ink = chosen ? brand::ink : app.theme().panel;
    const int w = text.empty() ? 7 : 7 + 6 + Canvas::text_width(text), x = r.cx() - w / 2;
    c.mask(icon, 7, x, r.y + 5 + pressed, ink);
    c.text(x + 13, r.y + 6 + pressed, text, ink);
}

constexpr int kTouchMark = 13;
static void draw_touch_mark(App& app, Canvas& c, Act act, int x, int y) {
    const Theme& t = app.theme();
    const bool down = app.input.since(act) < 0.14f;
    const Rect r{x, y, kTouchMark, kTouchMark};
    c.fill_round(r, down ? app.look.accent : t.dim, 6);
    c.fill_round(r.grown(-2), t.panel, 4);
    c.fill_round(r.grown(-4), down ? app.look.accent : t.text, 2);
}

// 1 forward, -1 back, 0 for the rest.
static int turns(Act act) {
    if (act == Act::PrevPage || act == Act::PrevArea || act == Act::Left || act == Act::Up) return -1;
    return act == Act::NextPage || act == Act::NextArea || act == Act::Right || act == Act::Down ? 1 : 0;
}
static void draw_touch_arrow(App& app, Canvas& c, Act act, int x, int y, bool upright) {
    const Color ink = app.input.since(act) < 0.14f ? app.look.accent : app.theme().dim;
    for (int i = -5; i <= 5; ++i) {
        const int out = 2 + (turns(act) < 0 ? std::abs(i) : 5 - std::abs(i));
        c.fill(upright ? Rect{x + 6 + i, y + out, 1, 3} : Rect{x + out, y + 6 + i, 3, 1}, ink);
    }
}

int draw_key(App& app, Canvas& c, Act act, int x, int y, bool upright) {
    if (app.input.touching()) {
        const Rect r{x, y, kTouchMark, kTouchMark};
        app.spots.button(c, turns(act) ? r.grown(5) : r.grown(1), act);
        if (turns(act)) draw_touch_arrow(app, c, act, x, y, upright);
        else draw_touch_mark(app, c, act, x, y);
        return kTouchMark;
    }
    const bool under = app.spots.button(c, {x, y - 1, key_width(app, act), 15}, act);
    return draw_prompt(app, c, app.input.prompt(act), x, y - under, app.input.since(act) < 0.14f);
}

int draw_prompt(App& app, Canvas& c, const std::string& name, int x, int y, bool down) {
    if (const Glyph* g = app.prompts.glyph(name, down)) {
        draw_glyph(c, *g, x, y + (13 - g->h()) / 2 + (down && g->fine));
        return g->w();
    }
    const std::string text = Prompts::label(name);
    const int w = std::max(13, Canvas::text_width(text) + 10);
    draw_button(app, c, {x, y + (down ? 1 : 0), w, 13 - (down ? 1 : 0)}, text);
    return w;
}

int hints_height(App& app) {
    int tallest = 13;
    for (const Binding& b : bindings())
        if (const Glyph* g = app.prompts.glyph(app.input.prompt(b.act))) tallest = std::max(tallest, g->h());
    return tallest + 12;
}

static Canvas& nowhere() {  // Dummy canvas used to measure.
    static Canvas none;
    return none;
}

int key_width(App& app, Act act) { return app.input.touching() ? kTouchMark : draw_prompt(app, nowhere(), app.input.prompt(act), 0, 0, app.input.since(act) < 0.14f); }

void draw_page_tabs(App& app, Canvas& c, const Rect& r, const std::vector<PageTab>& tabs, int chosen, float lit, bool keys) {
    const Theme& t = app.theme();
    constexpr int kGap = 6;
    const int n = int(tabs.size()), left = key_width(app, Act::PrevPage), right = key_width(app, Act::NextPage), x0 = r.x + left + kGap;
    const int w = (r.right() - right - kGap - x0 - (n - 1) * kGap) / std::max(1, n);
    if (keys) draw_key(app, c, Act::PrevPage, r.x, r.cy() - 6), draw_key(app, c, Act::NextPage, r.right() - right, r.cy() - 6);
    for (int i = 0; i < n; ++i) {
        const PageTab& tab = tabs[size_t(i)];
        const Rect at{x0 + i * (w + kGap), r.y, w, r.h};
        const bool on = i == chosen;
        draw_panel(app, c, at);
        const bool under = keys && app.spots.add(c, at, nullptr, [way = i - chosen](App& app) {
            for (int k = 0; k < std::abs(way); ++k) Spots::press(app, way < 0 ? Act::PrevPage : Act::NextPage);
        });
        if (on || under) c.fill_round(at.grown(-1), see_through(t.text, 0.07f), std::max(0, app.look.panel() - 1));
        const std::string news = tab.news ? std::to_string(tab.news) : "";
        const int chip = tab.news ? std::max(9, Canvas::text_width(news) + 5) : 0;
        const bool named = Canvas::text_width(tab.name) <= at.w - 26 - (chip ? chip + 5 : 0);
        const int x = at.cx() - ((named ? 14 + Canvas::text_width(tab.name) : 9) + (chip ? chip + 5 : 0)) / 2;
        c.mask(tab.icon, 7, x, at.cy() - 4, on ? app.look.accent : t.dim);
        if (named) c.text(x + 14, at.cy() - 3, tab.name, on ? t.text : t.dim);
        if (!chip) continue;
        const Rect badge{x + (named ? 14 + Canvas::text_width(tab.name) : 9) + 5, at.cy() - 5, chip, 9};
        c.fill_round(badge, brand::orange, 4);
        c.text_center(badge.cx() + 1, badge.y + 2, news, brand::ink);
    }
    c.fill_round({x0 + int(std::lround(lit * float(w + kGap))) + w / 4, r.bottom() - 2, w / 2, 2}, app.look.accent, 1);
}

static std::string now(App& app) { return app.visible ? clock_text() : "19:16"; }
static void draw_battery(App& app, Canvas& c, int x, int y, const DeviceStatus& d) {
    constexpr int kLow = 15, kFull = 16;
    const Theme& t = app.theme();
    const Color ink = d.charging ? brand::green : d.battery <= kLow ? notice_color(NoticeKind::Alert) : t.text;
    c.fill({x + 1, y, 20, 2}, t.text), c.fill({x + 1, y + 10, 20, 2}, t.text);
    c.fill({x, y + 1, 2, 10}, t.text), c.fill({x + 20, y + 1, 2, 10}, t.text), c.fill({x + 22, y + 4, 2, 4}, t.text);
    c.fill({x + 3, y + 3, std::max(2, (d.battery * kFull + 50) / 100), 6}, ink);
    if (!d.charging) return;
    // outline, so the bolt is visible over the charge
    for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) c.mask(mask::bolt, 8, x + 8 + dx, y + 2 + dy, t.panel);
    c.mask(mask::bolt, 8, x + 8, y + 2, t.text);
}
// returns its width with the gap after it
static int draw_device(App& app, Canvas& c, int x, int cy, bool narrow) {
    constexpr int kGap = 9, kTall = 12;
    const DeviceStatus d = app.device();
    if (d.battery < 0) return 0;
    const Theme& t = app.theme();
    const int from = x, y = cy - kTall / 2;
    if (d.bluetooth != DeviceStatus::Bluetooth::Off && !narrow) {
        c.mask(mask::bluetooth, 12, x, y, d.bluetooth == DeviceStatus::Bluetooth::Connected ? app.look.accent : t.text);
        x += 8 + kGap;
    }
    if (d.wifi >= 0) {
        const Color off = mix(t.panel, t.dim, 0.5f);
        for (int i = 0; i < 3; ++i) c.mask(mask::wifi[i], 11, x, y, i < d.wifi ? t.text : off);
        if (!d.wifi)
            for (int i = 0; i < 11; ++i) c.fill({x + 2 + i, y + i, 2, 1}, t.text);
        x += 15 + kGap;
    }
    draw_battery(app, c, x, y, d);
    return x + 24 + 12 - from;
}
static bool is_narrow(int right) { return right < 440; }
Rect clock_rect(App& app, int right) {
    const int w = draw_device(app, nowhere(), 0, 0, is_narrow(right)) + Canvas::text_width(now(app), Font::Big) + 24;
    return {right - w, 12, w, 31};
}
void draw_clock(App& app, Canvas& c, int right) {
    const Rect r = clock_rect(app, right);
    draw_panel(app, c, r);
    const int x = r.x + 12 + draw_device(app, c, r.x + 12, r.y + r.h / 2 + 1, is_narrow(right));
    c.text(x, r.y + 11, now(app), app.theme().text, Font::Big);
}
Color player_color(int seat) {
    static const Color all[] = {rgb(0x4f8cff), rgb(0xff5d73), rgb(0x48d17e), rgb(0xffc14d)};
    return all[size_t(std::clamp(seat, 0, 3))];
}

void draw_seat(Canvas& c, int x, int y, int side, int seat, bool taken, Color back, Color ink) {
    // The digits of the fonts have different widths, so they can't be centered.
    static const char* const kDigits[4][5] = {{".#.", "##.", ".#.", ".#.", "###"}, {"##.", "..#", ".#.", "#..", "###"}, {"##.", "..#", ".#.", "..#", "##."}, {"#.#", "#.#", "###", "..#", "..#"}};
    const int n = std::clamp(seat, 0, 3);
    c.fill_round({x, y, side, side}, taken ? player_color(n) : back, 2);
    c.mask(kDigits[n], 5, x + (side - 3) / 2, y + (side - 5) / 2, taken ? brand::ink : ink);
}

static int hint_key_width(App& app, const Hint& h) {
    if (app.input.touching()) return kTouchMark;
    return h.key && !app.input.using_gamepad() ? draw_prompt(app, nowhere(), h.key, 0, 0) : key_width(app, h.act);
}
static int draw_hint_key(App& app, Canvas& c, const Hint& h, int x, int y) {
    if (app.input.touching()) return draw_touch_mark(app, c, h.act, x, y), kTouchMark;
    return h.key && !app.input.using_gamepad() ? draw_prompt(app, c, h.key, x, y, app.input.since(h.act) < 0.14f) : draw_key(app, c, h.act, x, y);
}

constexpr int kBackApart = 10;  // Between Back and the other hints.
static bool is_back(const Hint& h) { return h.act == Act::Back; }

int hints_width(App& app, const std::vector<Hint>& hints) {
    int width = 4 + (hints.size() > 1 && std::any_of(hints.begin(), hints.end(), is_back) ? kBackApart : 0);
    for (const Hint& h : hints) width += (h.act == Act::Left ? sides_width(app) : hint_key_width(app, h)) + 5 + Canvas::text_width(h.text) + 12;
    return width;
}

void fit_hints(App& app, std::vector<Hint>& hints, int room) {
    while (hints.size() > 1 && hints_width(app, hints) > room) hints.erase(std::find_if_not(hints.begin(), hints.end(), is_back));
}

Rect hints_place(App& app, const Canvas& c, std::vector<Hint>& hints, int right, int bottom, int width) {
    fit_hints(app, hints, c.w() - 2);
    width = std::max(width, hints_width(app, hints));
    const int high = hints_height(app);
    return {std::max(right - width, std::min(1, c.w() - 1 - width)), bottom - high, width, high};
}

void draw_hints(App& app, Canvas& c, std::vector<Hint> hints, int right, int bottom, int width) {
    const Rect r = hints_place(app, c, hints, right, bottom, width);
    draw_panel(app, c, r);
    draw_hint_row(app, c, hints, r.right() - hints_width(app, hints), r.y, r.h);
}

void draw_hint_row(App& app, Canvas& c, const std::vector<Hint>& hints, int x, int y, int high) {
    x += 8;
    std::vector<Hint> all = hints;
    std::stable_partition(all.begin(), all.end(), [](const Hint& h) { return !is_back(h); });
    for (const Hint& h : all) {
        if (is_back(h) && all.size() > 1) x += kBackApart;
        const int key = h.act == Act::Left ? sides_width(app) : hint_key_width(app, h);
        const Rect r{x - 5, y + (high - 19) / 2, key + 5 + Canvas::text_width(h.text) + 10, 19};
        const bool under = h.act != Act::Left && app.spots.button(c, r, h.act);
        if (under) c.fill_round(r, see_through(app.theme().text, 0.1f), app.look.key());
        if (h.act == Act::Left) draw_sides(app, c, x, y + high / 2), x += key + 5;
        else {
            const size_t spots = app.spots.count();
            draw_hint_key(app, c, h, x, y + (high - 13) / 2), x += key + 5;
            app.spots.drop(spots);
        }
        c.text(x, y + (high - 5) / 2, h.text, app.theme().text);
        x += Canvas::text_width(h.text) + 12;
    }
}

static const std::vector<Hint>& menu_hint() {
    static const std::vector<Hint> only{{Act::Menu, "menu"}};
    return only;
}
int menu_width(App& app) { return hints_width(app, menu_hint()); }

void draw_foot(App& app, Canvas& c, std::vector<Hint> hints, const Rect& r, bool menu) {
    const int room = r.w - (menu ? menu_width(app) : 0);
    if (menu) draw_hint_row(app, c, menu_hint(), r.x, r.y, r.h);
    fit_hints(app, hints, room);
    if (const int w = hints_width(app, hints); !hints.empty() && w <= room) draw_hint_row(app, c, hints, r.right() - w, r.y, r.h);
}

static int step_x(Act a) { return a == Act::Right ? 1 : a == Act::Left ? -1 : 0; }
static int step_y(Act a) { return a == Act::Down ? 1 : a == Act::Up ? -1 : 0; }

void Menu::act(App& app, Act a) {
    if (items.empty()) return;
    const Item item = items[size_t(index_)];  // Copy it, since running it may replace the menu.
    const int dx = step_x(a), dy = step_y(a);
    if (sizing_ && (dx || dy)) {
        for (std::array<int, 2> to = item.sizes->now();;) {
            to[0] += dx, to[1] += dy;
            if (to[0] < 1 || to[1] < 1 || to[0] > item.sizes->columns || to[1] > item.sizes->rows) return;
            if (item.sizes->state(to) == Sizes::Free) return item.sizes->set(to);
        }
    }
    if (dx || dy) {
        if (const int to = blocks::step(index_, int(items.size()), a); to != index_) index_ = to, app.mixer.sfx("nav");
    } else if (a == Act::Ok) {
        app.mixer.sfx("ok");
        if (item.sizes) sizing_ = !sizing_;
        else if (item.run) item.run();
    }
}

void Menu::update(double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.3f : -0.2f), 0.f, 1.f);
    alive_ = out_ > 0 ? alive_ + float(dt) : 0;
}

static constexpr int kBesideGap = 19;
static constexpr int kBlockW = 58, kBlockPad = 8;

namespace blocks {

std::array<int, 2> size(int count) { return {2 * kBlockW + kGap + 2 * kBlockPad, (count + 1) / 2 * (kHigh + kGap) - kGap + 2 * kBlockPad}; }

Rect place(const Rect& panel, int i, int count) {
    const bool whole = i == count - 1 && count % 2;
    return {panel.x + kBlockPad + i % 2 * (kBlockW + kGap), panel.y + kBlockPad + i / 2 * (kHigh + kGap), whole ? 2 * kBlockW + kGap : kBlockW, kHigh};
}

int step(int at, int count, Act a) {
    if (const int dx = step_x(a)) return at % 2 + dx < 0 || at % 2 + dx > 1 || at + dx >= count ? at : at + dx;
    const int rows = (count + 1) / 2, row = (at / 2 + step_y(a) + rows) % rows;
    return std::min(row * 2 + at % 2, count - 1);
}

void draw(App& app, Canvas& c, const Rect& r, const Menu::Item& item, bool on) {
    const Theme& t = app.theme();
    const Color danger = notice_color(NoticeKind::Alert);
    const std::string value = item.value ? item.value() : "";
    const bool asks = item.danger && !value.empty(), corner = !item.danger && !value.empty();
    const Color ink = on || asks ? brand::ink : item.danger ? danger : t.text;
    c.fill_round(r, asks ? danger : on ? app.look.accent : item.danger ? see_through(danger, 0.16f) : t.panel_light, app.look.key());
    if (on) draw_focus(app, c, r.grown(2), app.look.key() + 2);
    const std::string& text = asks ? value : item.text;
    // A long word goes in the thin font, which is narrower, instead of being cut.
    std::istringstream words(text);
    const bool wide = std::any_of(std::istream_iterator<std::string>(words), {}, [&](const std::string& word) { return Canvas::text_width(word) > r.w - 3; });
    const Font font = wide ? Font::Thin : Font::Small;
    const std::vector<std::string> lines = wrap(text, r.w - 3, font);
    const bool two = lines.size() > 1;
    if (item.icon) draw_mask(c, item.icon, r.cx(), r.cy() - (two ? 9 : 6), 2, ink);
    for (int i = 0; i <= two; ++i) c.text_center(r.cx(), r.bottom() - (two ? 16 - i * 8 : 11), lines[size_t(i)], ink, font);
    if (corner) c.text(r.right() - 5 - Canvas::text_width(value), r.y + 5, value, on ? brand::ink : t.dim);
}

}  // namespace blocks

void Menu::aim(const Rect& what, int width, int height, double dt, int top) {
    const auto [w, h] = blocks::size(int(items.size()));
    const bool fits_right = what.right() + kBesideGap + w <= width - 4, fits_left = what.x - kBesideGap - w >= 4;
    if (!placed_) right_ = fits_right || !fits_left;
    else if (right_ ? !fits_right && fits_left : !fits_left && fits_right) right_ = !right_;
    const bool no_side = !fits_right && !fits_left;
    const float x = float(std::clamp(no_side ? what.cx() - w / 2 : right_ ? what.right() + kBesideGap : what.x - kBesideGap - w, 4, std::max(4, width - w - 4)));
    const int above = what.y - kBesideGap - h, below = what.bottom() + kBesideGap;
    under_ = no_side && (below + h <= height - 6 || what.y - top < height - what.bottom()), over_ = no_side && !under_;
    const float y = float(std::clamp(under_ ? below : over_ ? above : what.cy() - h / 2, no_side ? top : 4, std::max(no_side ? top : 4, height - h - 6)));
    if (!placed_ || !open_) {
        if (!placed_) x_ = x, y_ = y, placed_ = true;
        return;
    }
    x_ = follow(x_, x, dt, 16), y_ = follow(y_, y, dt, 16);
}

void Menu::draw_beside(App& app, Canvas& c, const Rect& what) {
    if (out_ <= 0 || !placed_) return;
    const Theme& t = app.theme();
    const auto [w, h] = blocks::size(int(items.size()));
    const bool right = right_, upright = over_ || under_;
    auto bob = [&](float phase) { return int(std::lround(std::sin(alive_ * 2.2f + phase) * 1.2f)); };
    const Rect r{int(std::lround(x_)), int(std::lround(y_)) + bob(0), w, h};
    const int edge = under_ ? what.bottom() : over_ ? what.y : right ? what.right() : what.x, side = under_ || (right && !over_) ? 1 : -1;
    const int across = upright ? std::clamp(what.cx(), r.x + 14, r.right() - 14) : std::clamp(what.cy(), r.y + 14, r.bottom() - 14);
    auto dot = [&](int along, int size, float there, float phase) {
        const float s = ease_out(std::clamp(there, 0.f, 1.f));
        const int d = int(std::lround(float(size) * s));
        if (d < 2) return;
        const int out = edge + side * along - d / 2, off = across + bob(phase) - d / 2;
        const Rect at{upright ? off : out, upright ? out : off, d, d};
        c.fill_round(at, t.edge, d / 2);
        c.fill_round(at.grown(-1), t.panel, d / 2 - 1);
    };
    dot(5, 5, out_ * 3, 1.3f);
    dot(12, 8, out_ * 3 - 0.6f, 0.7f);
    // Scale it only during the animation, so the text stays sharp.
    const float there = std::clamp((out_ - 0.25f) / 0.75f, 0.f, 1.f), k = ease_out(there), size = 0.9f + 0.1f * k, wide = size, tall = size;
    if (there <= 0) return;
    if (there >= 1 && open_) return draw_inside(app, c, r);
    const Rect room = r.grown(14);
    layer_.layer_of(c, room);
    draw_inside(app, layer_, r);
    const int fw = int(float(r.w) * wide), fh = int(float(r.h) * tall);
    c.frost({r.cx() - fw / 2, r.cy() - fh / 2, fw, fh}, int(float(app.look.panel()) * size), k);
    c.stretch(layer_, room, wide, tall, 0, k);
}

void Menu::draw_inside(App& app, Canvas& c, const Rect& r) {
    if (open_) app.spots.over(c, r);
    const size_t spots = app.spots.count();
    draw_panel(app, c, r, true);
    if (sizing_) draw_sizes(app, c, r.grown(-kBlockPad), *items[size_t(index_)].sizes);
    else for (int i = 0, n = int(items.size()); i < n; ++i) {
        const Rect b = blocks::place(r, i, n);
        blocks::draw(app, c, b, items[size_t(i)], i == index_);
        app.spots.pick(c, b.grown(2), index_, i);
    }
    if (!open_) app.spots.drop(spots);
}

void Menu::draw_sizes(App& app, Canvas& c, const Rect& r, const Sizes& sizes) {
    const Theme& t = app.theme();
    const auto [w, h] = sizes.now();
    const int gap = 4, cw = (r.w - (sizes.columns - 1) * gap) / sizes.columns, ch = (r.h - (sizes.rows - 1) * gap) / sizes.rows;
    for (int y = 1; y <= sizes.rows; ++y)
        for (int x = 1; x <= sizes.columns; ++x) {
            const Rect b{r.x + (x - 1) * (cw + gap), r.y + (y - 1) * (ch + gap), cw, ch};
            const bool here = x == w && y == h, in = sizes.counted ? y < h || (y == h && x <= w) : x <= w && y <= h;
            const Sizes::State state = sizes.state({x, y});
            c.fill_round(b, in ? see_through(app.look.accent, here ? 1 : 0.55f) : see_through(t.panel_light, state == Sizes::Free ? 1 : 0.3f), app.look.key());
            if (here) draw_focus(app, c, b.grown(2), app.look.key() + 2);
            if (here || (!in && state == Sizes::Free)) c.text_center(b.cx(), b.cy() - 2, sizes.counted ? std::to_string((y - 1) * sizes.columns + x) : std::to_string(x) + "x" + std::to_string(y), here ? brand::ink : t.dim);
            app.spots.add(c, b.grown(gap / 2), nullptr, [set = sizes.set, state, here, x, y](App& app) {
                if (here || state == Sizes::None) return;
                if (state == Sizes::NoRoom) return app.mixer.sfx("back"), app.alert(tr("não há espaço", "there is no room"));
                set({x, y});
            });
        }
}

const Image& flag(std::string_view code) {
    static const char* const brazil[] = {"ggggggggggggg", "gggggyyyggggg", "gggyybbbyyggg", "gyybbbbbbbyyg", "yybbbwwwbbbyy",
                                         "gyybbbbbbbyyg", "gggyybbbyyggg", "gggggyyyggggg", "ggggggggggggg"};
    static const char* const usa[] = {"nwnwnwrrrrrrr", "nnwnwnwwwwwww", "nwnwnwrrrrrrr", "nnwnwnwwwwwww", "nwnwnwrrrrrrr",
                                      "wwwwwwwwwwwww", "rrrrrrrrrrrrr", "wwwwwwwwwwwww", "rrrrrrrrrrrrr"};
    static const char* const china[] = {"rrrrrryrrrrrr", "rryrrrryrrrrr", "ryyyrrrrrrrrr", "rryrrrryrrrrr", "ryryrryrrrrrr",
                                        "rrrrrrrrrrrrr", "rrrrrrrrrrrrr", "rrrrrrrrrrrrr", "rrrrrrrrrrrrr"};
    static const char* const japan[] = {"wwwwwwwwwwwww", "wwwwwwwwwwwww", "wwwwwrrrwwwww", "wwwwrrrrrwwww", "wwwwrrrrrwwww",
                                        "wwwwrrrrrwwww", "wwwwwrrrwwwww", "wwwwwwwwwwwww", "wwwwwwwwwwwww"};
    static const char* const russia[] = {"wwwwwwwwwwwww", "wwwwwwwwwwwww", "wwwwwwwwwwwww", "sssssssssssss", "sssssssssssss",
                                         "sssssssssssss", "rrrrrrrrrrrrr", "rrrrrrrrrrrrr", "rrrrrrrrrrrrr"};
    static const char* const ukraine[] = {"uuuuuuuuuuuuu", "uuuuuuuuuuuuu", "uuuuuuuuuuuuu", "uuuuuuuuuuuuu", "kkkkkkkkkkkkk",
                                          "kkkkkkkkkkkkk", "kkkkkkkkkkkkk", "kkkkkkkkkkkkk", "kkkkkkkkkkkkk"};
    auto make = [](const char* const* rows) {
        Image out(13, 9);
        for (int y = 0; y < 9; ++y)
            for (int x = 0; x < 13; ++x) {
                const bool corner = (x == 0 || x == 12) && (y == 0 || y == 8);
                switch (rows[y][x]) {
                    case 'g': out.at(x, y) = rgb(0x009c3b); break;
                    case 'y': out.at(x, y) = rgb(0xffdf00); break;
                    case 'b': out.at(x, y) = rgb(0x002776); break;
                    case 'n': out.at(x, y) = rgb(0x012169); break;
                    case 'r': out.at(x, y) = rgb(0xc8102e); break;
                    case 's': out.at(x, y) = rgb(0x0039a6); break;
                    case 'u': out.at(x, y) = rgb(0x0057b7); break;
                    case 'k': out.at(x, y) = rgb(0xffd700); break;
                    default: out.at(x, y) = rgb(0xffffff);
                }
                if (corner) out.at(x, y) = 0;
            }
        return out;
    };
    static const Image pt = make(brazil), en = make(usa), zh = make(china), ja = make(japan), ru = make(russia), uk = make(ukraine);
    if (code == "pt") return pt;
    if (code == "zh") return zh;
    if (code == "ja") return ja;
    if (code == "ru") return ru;
    if (code == "uk") return uk;
    return en;
}

static const Glyph* pad_cross(App& app, bool upright) {
    std::string pad = app.input.prompt(upright ? Act::Up : Act::Left);
    const char* side = upright ? "dpad_up" : "dpad_left";
    const size_t at = pad.rfind(side);
    return at == std::string::npos ? nullptr : app.prompts.glyph(pad.replace(at, std::string_view(side).size(), upright ? "dpad_vertical" : "dpad_horizontal"));
}
int sides_width(App& app, bool upright) {
    const Glyph* cross = pad_cross(app, upright);
    return cross ? cross->w() : upright ? key_width(app, Act::Up) + 2 + key_width(app, Act::Down) : key_width(app, Act::Left) + 2 + key_width(app, Act::Right);
}
void draw_sides(App& app, Canvas& c, int x, int cy, bool upright) {
    if (const Glyph* cross = pad_cross(app, upright)) {
        const Rect half = upright ? Rect{x, cy - cross->h() / 2, cross->w(), cross->h() / 2} : Rect{x, cy - cross->h() / 2, cross->w() / 2, cross->h()};
        app.spots.button(c, half, upright ? Act::Up : Act::Left), app.spots.button(c, upright ? half.moved(0, half.h) : half.moved(half.w, 0), upright ? Act::Down : Act::Right);
        return draw_glyph(c, *cross, x, cy - cross->h() / 2);
    }
    x += draw_key(app, c, upright ? Act::Up : Act::Left, x, cy - 6, upright) + 2;
    draw_key(app, c, upright ? Act::Down : Act::Right, x, cy - 6, upright);
}

}  // namespace catui

namespace catui {

int popup_foot(App& app) { return hints_height(app) - 4; }
Rect popup_body(App& app, const Rect& r) { return {r.x, r.y, r.w, r.h - popup_foot(app)}; }

void draw_popup(App& app, Canvas& c, Canvas& layer, const Rect& r, float out, bool open, std::vector<Hint> hints,
                const std::function<void(Canvas&, const Rect&)>& inside, int behind, int widest, float firm) {
    // Blurring the background is expensive, so cache the result while the popup is open. Updated
    // when its position, the look or `behind` change.
    struct Under {
        std::vector<int> key;
        Canvas::Kept kept;
    };
    static std::map<const Canvas*, Under> unders;
    if (out <= 0 || !open) unders.erase(&layer);
    if (out <= 0) return;
    const float k = ease_out(out);
    auto glass = [&](Canvas& on) {
        draw_growing_panel(app, on, r, std::max(widest, r.w), true);
        if (firm > 0 && app.look.material >= 0.5f) on.fill_round(r.grown(-1), see_through(app.theme().panel, firm), std::max(0, app.look.panel() - 1));
    };
    const bool foot = !hints.empty();
    fit_hints(app, hints, r.w - 12);
    auto whole = [&](Canvas& on) {
        const Rect body = foot ? popup_body(app, r) : r;
        const size_t before = app.spots.count();
        if (open) app.spots.over(on, r);
        inside(on, body);
        if (foot) {
            on.fill({r.x + 10, body.bottom(), r.w - 20, 1}, app.theme().panel_light);
            draw_hint_row(app, on, hints, r.right() - 6 - hints_width(app, hints), body.bottom() + 1, r.bottom() - body.bottom() - 1);
        }
        if (!open) app.spots.drop(before);
    };
    if (out >= 1 && open) {
        const std::vector<int> key{c.w(), c.h(), r.x, r.y, r.w, r.h, app.look.version, app.settings.dark, int(std::hash<std::string>{}(app.settings.tint)), behind,
                                   behind ? int(app.art.arrived()) : 0};  // Images may finish loading later.
        Under& under = unders[&layer];
        if (under.key == key && under.kept.image.w == c.w() && under.kept.image.h == c.h()) c.restore(under.kept);
        else c.dim(brand::black, 0.5f), glass(c), under = {key, c.keep()};
        return whole(c);
    }
    c.dim(brand::black, 0.5f * k);
    const float size = 0.97f + 0.03f * k;
    const Rect room = r.grown(16);
    layer.layer_of(c, room);
    // Use the final glass, so it doesn't change when the animation ends.
    glass(layer), whole(layer);
    const int fw = int(float(r.w) * size), fh = int(float(r.h) * size);
    c.frost({r.cx() - fw / 2, r.cy() - fh / 2 + int(std::lround((1 - k) * 3)), fw, fh}, int(float(app.look.panel()) * size), k);
    c.stretch(layer, room, size, size, (1 - k) * 3, k);
}

void draw_veil(Canvas& c, Image& kept, const Rect& r, Color color) {
    if (kept.w != r.w || kept.h != r.h || (kept.at(0, 0) & 0xffffff) != (color & 0xffffff)) {
        kept = Image(r.w, r.h);
        for (int x = 0; x < r.w; ++x) {
            const float k = 1 - (float(x) + 0.5f) / float(r.w);
            for (int y = 0; y < r.h; ++y) kept.at(x, y) = see_through(color, k * k * (3 - 2 * k));
        }
    }
    c.blend(kept, r.x, r.y);
}

void draw_focus_gliding(App& app, Canvas& c, Canvas& layer, const Rect& now, const Rect& to, int radius, float alpha) {
    if (now.w == to.w && now.h == to.h) return draw_focus(app, c, now, radius, alpha);
    const Rect at{now.cx() - to.w / 2, now.cy() - to.h / 2, to.w, to.h}, room = at.grown(16);
    layer.layer_of(c, room);
    draw_focus(app, layer, at, radius, alpha);
    c.stretch(layer, room, float(now.w) / float(to.w), float(now.h) / float(to.h), 0, 1);
}

Color trophy_color(const App& app) { return app.settings.dark ? rgb(0xffc61a) : rgb(0xb06a00); }

void draw_bar(App& app, Canvas& c, const Rect& r, float full, Color ink) {
    c.fill_round(r, mix(app.theme().panel, app.theme().text, 0.16f), r.h / 2);
    if (full <= 0) return;
    const int w = std::clamp(int(std::lround(float(r.w) * full)), r.h, r.w);
    c.fill_round({r.x, r.y, w, r.h}, ink, r.h / 2);
    if (w > 2) c.fill({r.x + 1, r.y, w - 2, 1}, mix(ink, brand::cream, 0.45f));
}

void draw_badge(App& app, Canvas& c, const Rect& r, const Achievement& what) {
    constexpr int kLongest = 96;
    constexpr size_t kKept = 800;
    const bool dark = app.settings.dark;
    const int round = std::max(2, r.w / 9);
    const Rect in = r.grown(-1);
    c.fill_round(r, what.hardcore ? rgb(0xffc61a) : what.won ? rgb(0xc9d2e0) : mix(app.theme().panel, app.theme().text, dark ? 0.2f : 0.35f), round);
    static std::map<std::tuple<std::string, int, bool, bool>, Image> kept;
    const std::tuple<std::string, int, bool, bool> key{what.badge, in.w, what.won, dark};
    auto it = kept.find(key);
    if (it == kept.end()) {
        const fs::path file = app.achievements.badge(what.badge);
        const auto whole = file.empty() ? nullptr : app.art.image(file, kLongest);
        if (!whole) return c.fill_round(in, mix(app.theme().panel, app.theme().text, 0.08f), round - 1);
        if (kept.size() >= kKept) kept.clear();
        Image small = cover_fit(*whole, in.w, in.h);
        if (!what.won)
            for (Color& p : small.px) {
                const int grey = int((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) / 10, v = dark ? 14 + grey * 46 / 100 : 120 + grey * 42 / 100;
                p = (p & 0xff000000u) | (uint32_t(v) | uint32_t(v + 2) << 8 | uint32_t(v + 6) << 16);
            }
        it = kept.emplace(key, std::move(small)).first;
    }
    c.picture(it->second, in, round - 1, 1, 0, 0, 1);
}

int tag_width(std::string_view text) { return Canvas::text_width(text) + 9; }

int draw_tag(Canvas& c, int x, int y, std::string_view text, Color color) {
    const Rect r{x, y, tag_width(text), 9};
    c.fill_round(r, mix(color, brand::cream, 0.35f), 4);
    c.fill_round(r.grown(-1), color, 3);
    c.fill({r.x + 3, r.y + 1, r.w - 6, 1}, mix(color, brand::cream, 0.25f));
    c.text(r.x + 5, r.y + 3, text, mix(color, brand::ink, 0.55f));
    c.text(r.x + 5, r.y + 2, text, brand::cream);
    return r.w;
}

constexpr int kStatText = 12;
int stat_width(std::string_view label, std::string_view value) { return kStatText + std::max(Canvas::text_width(label), Canvas::text_width(value)); }
void draw_stat(App& app, Canvas& c, int x, int y, const char* const* icon, std::string_view label, std::string_view value, Color ink) {
    draw_mask(c, icon, x + 3, y + 7, 1, ink);
    c.text(x + kStatText, y, label, app.theme().dim);
    c.text(x + kStatText, y + 9, value, app.theme().text);
}

void draw_cloud(Canvas& c, int x, int y, CloudSave state) {
    static const char* const puff[kCloudH] = {".....####....", "....######...", ".##.######...", "###########..", "############.", "#############", "#############", ".###########."};
    static const char* const check[] = {"....#", "...#.", "#.#..", ".#..."};
    static const char* const arrow[] = {".#.", "###", ".#.", ".#."};
    const Color body = state == CloudSave::Saved ? rgb(0x61de68) : state == CloudSave::Sending ? rgb(0x96a6a4) : rgb(0xe24848);
    for (int j = 0; j < kCloudH; ++j)
        for (int i = 0; i < kCloudW; ++i) {
            if (puff[j][i] != '#') continue;
            const bool top = j == 0 || puff[j - 1][i] != '#';
            c.fill({x + i, y + j, 1, 1}, top ? mix(body, brand::cream, 0.4f) : j == kCloudH - 1 ? mix(body, brand::ink, 0.28f) : body);
        }
    if (state == CloudSave::Saved) return c.mask(check, 4, x + 4, y + 2, brand::ink);
    if (state == CloudSave::Sending) return c.mask(arrow, 4, x + 5, y + 2, brand::ink);
    // crossed out, with a dark edge so the line is visible over the cloud
    for (int j = -1; j <= kCloudH; ++j)
        for (const int side : {-1, 1, 0}) {
            const int i = j + 2 + side;
            if (side && (j < 0 || j >= kCloudH || i < 0 || puff[j][i] != '#')) continue;
            c.fill({x + i, y + j, 1, 1}, side ? brand::ink : rgb(0xffd6ce));
        }
}

std::string search_key(const std::string& s) {
    static const char kFold[] = "aaaaaaaceeeeiiiidnooooo.ouuuuy.saaaaaaaceeeeiiiidnooooo.ouuuuy.y";
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto ch = static_cast<unsigned char>(s[i]);
        if (ch == 0xc3 && i + 1 < s.size()) {
            const char f = kFold[static_cast<unsigned char>(s[++i]) - 0x80];
            if (f != '.') out += f;
        } else if (std::isalnum(ch)) out += char(std::tolower(ch));
    }
    return out;
}

void SearchField::focus(App& app) {
    focused = true, since_ = 0, entry_.start(query, 40), app.input.typed.clear();
    app.mixer.sfx("open");
}

bool SearchField::act(App& app, Act a) {
    const TextEntry::Went went = entry_.act(app, a);
    if (went != TextEntry::Went::Stay) focused = false, app.mixer.sfx(went == TextEntry::Went::Done ? "ok" : "back");
    if (entry_.text == query) return false;
    query = entry_.text;
    return true;
}

bool SearchField::update(App& app, double dt) {
    since_ += float(dt);
    if (!focused) return false;
    entry_.update(app, dt);
    if (entry_.text == query) return false;
    query = entry_.text;
    return true;
}

bool SearchField::pick(App& app, const Canvas& c, const Rect& r, int& at, int i, Spots::Do changed) {
    if (!focused) return app.spots.pick(c, r, at, i, std::move(changed));
    return app.spots.add(c, r, nullptr, [this, &at, i, changed](App& app) {
        focused = false, at = i;
        if (changed) changed(app);
        Spots::press(app, Act::Ok);
    });
}

void SearchField::draw_typing(App& app, Canvas& c, const Rect& r, const char* hint) {
    entry_.draw(app, c, r, tr("pesquisar", "search"), hint ? hint : tr("digite o nome do jogo", "type the name of the game"), since_);
}


int letters(const std::string& s) {
    int n = 0;
    for (unsigned char ch : s) n += (ch & 0xc0) != 0x80;
    return n;
}
std::string upper(std::string s) {
    for (char& ch : s) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}
std::string first_letters(const std::string& s, int n) {
    size_t i = 0;
    for (int k = 0; i < s.size() && k < n; ++k)
        do ++i;
        while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80);
    return s.substr(0, i);
}

static constexpr int kKeyRows = 5;
static constexpr float kKeyUnits = 10;
static const char* const kShift[] = {"...#...", "..#.#..", ".#...#.", "###.###", "..#.#..", "..#.#..", "..###.."};
static const char* const kShiftOn[] = {"...#...", "..###..", ".#####.", "#######", "..###..", "..###..", "..###.."};
static const char* const kShiftLock[] = {"...#...", "..###..", ".#####.", "#######", "..###..", ".......", "..###.."};
static const char* const kErase[] = {"..#######", ".##.###.#", "####.#.##", "#####.###", "####.#.##", ".##.###.#", "..#######"};
static const char* const kCheck[] = {".......", "......#", ".....##", "#...##.", "##.##..", ".###...", "..#...."};

static std::string capital(std::string letter) {
    if (letter.size() == 1) return upper(letter);
    // Latin letters with accents: the capital is 0x20 before.
    const auto last = static_cast<unsigned char>(letter.back());
    if (letter.size() == 2 && letter[0] == '\xc3' && last >= 0xa0 && last <= 0xbe && last != 0xb7) letter.back() = char(last - 0x20);
    return letter;
}

bool TextEntry::on_screen(const App& app) const { return app.settings.screen_keyboard && (!quick_ || app.input.without_keys()); }

void TextEntry::start(std::string now, int longest, bool spaces, bool quick) {
    text = std::move(now), longest_ = longest, spaces_ = spaces, quick_ = quick, capital_ = spaces && !quick, secret = seen = handle_ = touched_ = false, erases_ = Act::None;
    page_ = Letters, shift_ = Off, pressed_ = typed_ = refused_ = 1, point(keys(), 1, 0), emptied();
}

TextEntry::Keys TextEntry::keys() const {
    Keys all;
    float x = 0;
    auto add = [&](Does does, float wide, std::string letter = "") { all.back().push_back({does, std::move(letter), x, wide}), x += wide; };
    auto row = [&](std::string_view some) {
        for (size_t i = 0; i < some.size();) {
            const size_t from = i;
            do ++i;
            while (i < some.size() && (static_cast<unsigned char>(some[i]) & 0xc0) == 0x80);
            const std::string one(some.substr(from, i - from));
            add(Does::Type, 1, shift_ == Off || page_ == Signs ? one : capital(one));
        }
    };
    static const char* const kLetters[] = {"1234567890", "qwertyuiop", "asdfghjklç", "zxcvbnm"};
    static const char* const kSigns[] = {"!@#$%&*()?", "-_=+/\\|~^`", "[]{}<>'\":;", ",ºª°€£§¿"};
    static const char* const kAccents[] = {"áàâãéêíóôõ", "úüçñäëïöèì", "òùîûåæøðýþ", "ßÿ¡¿«»´"};
    const char* const* const page = page_ == Letters ? kLetters : page_ == Signs ? kSigns : kAccents;
    for (int i = 0; i < kKeyRows - 1; ++i) {
        all.emplace_back(), x = 0;
        const bool last = i == kKeyRows - 2;
        if (last && page_ != Signs) add(Does::Shift, 1.5f);
        row(page_ == Letters && i == 2 ? tr("asdfghjklç", "asdfghjkl'") : page[i]);
        if (last) add(Does::Erase, kKeyUnits - x);
    }
    all.emplace_back(), x = 0;
    add(Does::Signs, 1.5f), add(Does::Accents, 1.5f), add(Does::Paste, 1), add(Does::Middle, 3), add(Does::Type, 1, "."), add(Does::Ready, 2);
    return all;
}

void TextEntry::point(const Keys& all, int row, int column) {
    row_ = row, column_ = std::clamp(column, 0, int(all[size_t(row)].size()) - 1);
    const Key& k = all[size_t(row_)][size_t(column_)];
    aim_ = k.at + k.wide / 2;
}
void TextEntry::to_ready() { point(keys(), kKeyRows - 1, 99); }
bool TextEntry::on_ready() const { return keys()[size_t(row_)][size_t(column_)].does == Does::Ready; }

// Gamepad layout based on console keyboards: the focus wraps around, the shoulder buttons go to the
// ends of the row, the triggers are shift and signs, X erases, Y is the middle key, and Start moves
// to Done or confirms if it's already there.
TextEntry::Went TextEntry::act(App& app, Act a) {
    if (!on_screen(app)) {
        if (a == Act::Ok || a == Act::Start || a == Act::Down) return Went::Done;
        if (a == Act::Menu || (a == Act::Back && (app.input.using_gamepad() || app.input.escape()))) return Went::Back;
        if (a == Act::Back) hold_erase(app, a);
        return Went::Stay;
    }
    const Keys all = keys();
    const int columns = int(all[size_t(row_)].size());
    if (a == Act::Up || a == Act::Down) {
        row_ = (row_ + (a == Act::Down ? 1 : -1) + kKeyRows) % kKeyRows, column_ = 0;
        const std::vector<Key>& to = all[size_t(row_)];
        while (column_ + 1 < int(to.size()) && to[size_t(column_) + 1].at <= aim_) ++column_;
        app.mixer.sfx("nav");
    } else if (a == Act::Left || a == Act::Right) {
        point(all, row_, (column_ + (a == Act::Right ? 1 : -1) + columns) % columns), app.mixer.sfx("nav");
    } else if (a == Act::PrevPage || a == Act::NextPage) {
        const int to = a == Act::PrevPage ? 0 : columns - 1;
        if (to != column_) point(all, row_, to), app.mixer.sfx("nav");
    } else if (a == Act::Ok) {
        if (on_ready()) return pressed_ = 0, Went::Done;
        press_key(app);
    } else if (a == Act::PrevArea) {
        turn_shift(app);
    } else if (a == Act::NextArea) {
        turn_page(app, Signs);
    } else if (a == Act::Edit) {
        press_middle(app);
    } else if (a == Act::Back) {
        // Backspace only erases, it never leaves the field.
        if (app.input.using_gamepad() || app.input.escape()) return Went::Back;
        hold_erase(app, a);
    } else if (a == Act::Notices && app.input.using_gamepad()) {
        hold_erase(app, a);
    } else if (a == Act::Start) {
        if (on_ready()) return Went::Done;
        to_ready(), app.mixer.sfx("nav");
    } else if (a == Act::Menu) {
        return Went::Back;
    }
    return Went::Stay;
}

void TextEntry::press_key(App& app) {
    pressed_ = 0;
    const Key key = keys()[size_t(row_)][size_t(column_)];
    switch (key.does) {
        case Does::Type: {
            const bool typed = type(key.letter);
            app.mixer.sfx(typed ? "nav" : "back");
            if (typed && page_ == Accents) page_ = Letters;
            return;
        }
        case Does::Shift: return turn_shift(app);
        case Does::Erase: return hold_erase(app, Act::Ok);
        case Does::Signs: return turn_page(app, Signs);
        case Does::Accents: return turn_page(app, Accents);
        case Does::Paste:
            if (!app.input.paste()) app.mixer.sfx("back"), app.alert(tr("nada copiado pra colar", "nothing copied to paste"));
            return;
        case Does::Middle: return press_middle(app);
        case Does::Ready: return;
    }
}

void TextEntry::turn_shift(App& app) {
    if (page_ != Signs) shift_ = (shift_ + 1) % 3, app.mixer.sfx("page");
}

void TextEntry::turn_page(App& app, int to) {
    page_ = page_ == to ? int(Letters) : to, app.mixer.sfx("page");
    point(keys(), row_, column_);
}

void TextEntry::press_middle(App& app) {
    if (secret) seen = !seen, app.mixer.sfx("page");
    else if (spaces_) pressed_ = 0, app.mixer.sfx(type(" ") ? "nav" : "back");
    else clear(app);
}

void TextEntry::emptied() {
    if (capital_ && text.empty()) shift_ = Once;
}

bool TextEntry::type(const std::string& letter) {
    if (handle_ && letter == "@") return text.empty();
    if (letters(text) >= longest_ || (letter == " " && (!spaces_ || text.empty() || text.back() == ' '))) return false;
    text += letter, typed_ = 0;
    if (shift_ == Once) shift_ = Off;
    return true;
}

void TextEntry::clear(App& app) {
    if (!text.empty()) gone_ = text, erased_ = 0, text.clear(), typed_ = 1, app.mixer.sfx("back"), emptied();
}

void TextEntry::erase(App& app, bool quiet) {
    if (text.empty()) return;
    const std::string was = text;
    drop_last_letter(text), gone_ = was.substr(text.size()), erased_ = 0, typed_ = 1, emptied();
    if (!quiet) app.mixer.sfx("back");
}

void TextEntry::hold_erase(App& app, Act by) {
    erase(app);
    erases_ = by, erase_in_ = 0.4f, erased_letters_ = 0, touched_ = false;
}

void TextEntry::update(App& app, double dt) {
    pressed_ += float(dt), typed_ += float(dt), refused_ += float(dt), erased_ += float(dt);
    if (erases_ != Act::None && (text.empty() || !(touched_ ? app.input.mouse.down : app.input.holding(erases_)))) erases_ = Act::None;
    if (erases_ != Act::None) {
        constexpr int kSlow = 12;  // Letters erased before it gets faster.
        for (erase_in_ -= float(dt); erase_in_ <= 0; erase_in_ += erased_letters_ < kSlow ? 0.06f : 0.03f) erase(app, ++erased_letters_ % 3);
        pressed_ = 0;
    }
    if (app.input.typed.empty()) return;
    bool any = false;
    for (size_t i = 0; i < app.input.typed.size();) {  // Process pasted text one letter at a time.
        size_t n = 1;
        while (i + n < app.input.typed.size() && (static_cast<unsigned char>(app.input.typed[i + n]) & 0xc0) == 0x80) ++n;
        const std::string one = app.input.typed.substr(i, n);
        if (static_cast<unsigned char>(one[0]) >= 32 && one[0] != 127) any |= type(one);
        i += n;
    }
    app.input.typed.clear();
    app.mixer.sfx(any ? "nav" : "back");
    to_ready();
}

std::vector<Hint> TextEntry::hints(const App& app, const char* back) const {
    if (!on_screen(app)) return {{Act::Ok, tr("pronto", "done")}, {app.input.using_gamepad() ? Act::Back : Act::Menu, back}};
    return {{Act::Ok, tr("escolher", "choose")}, {app.input.using_gamepad() ? Act::Back : Act::Menu, back}};
}

int draw_password(App& app, Canvas& c, int x, int y, int room, const std::string& text, bool seen, const TextEntry* entry, Color ink, Color back) {
    // Fixed width for each character, so nothing moves when the password is shown.
    constexpr int kStep = 8;
    std::string shown = text;
    while (letters(shown) * kStep > room) drop_first_letter(shown);
    if (seen) return entry ? draw_typed(app, c, x, y, shown, entry->typed(), entry->gone(), entry->erased(), ink, back, Font::Cased) : (c.text(x, y, shown, ink, Font::Cased), x + letters(shown) * kStep);
    const int n = letters(shown);
    for (int i = 0; i < n; ++i) {
        const int grown = entry && i + 1 == n && entry->typed() < 0.1f ? 1 : 0;
        c.fill_round({x + i * kStep + 1 - grown, y + 1 - grown, 5 + 2 * grown, 5 + 2 * grown}, grown ? app.look.accent : ink, 2);
    }
    return x + n * kStep;
}

void TextEntry::draw(App& app, Canvas& c, const Rect& r, const char* title, const char* empty, float since) {
    const Theme& t = app.theme();
    const bool fits = Canvas::text_width(title, Font::Big) <= r.w;
    c.text(r.x, r.y + (fits ? 0 : 3), title, t.text, fits ? Font::Big : Font::Small);
    const int shake = refused_ < 0.3f ? int(std::lround(std::sin(refused_ * 50) * (1 - refused_ / 0.3f) * 4)) : 0;
    const Rect field = Rect{r.x, r.y + 18, r.w, 30}.moved(shake, 0);
    const Color inside = quick_ ? mix(t.panel, t.text, 0.1f) : mix(t.back, t.panel, 0.5f);
    if (quick_) c.fill_round(field.grown(1), mix(t.panel, t.text, 0.26f), app.look.key() + 1);
    c.fill_round(field, inside, app.look.key());
    const std::string count = quick_ && letters(text) < longest_ * 3 / 4 ? "" : std::to_string(letters(text)) + "/" + std::to_string(longest_);
    const int beside = field.w - 24 - Canvas::text_width(count) - 16;
    // Large only when the longest text fits, so the size never changes while typing.
    const Font font = !secret && !quick_ && (longest_ + handle_) * 16 + 8 <= beside ? Font::CasedBig : Font::Cased;
    const int tall = font == Font::CasedBig ? 14 : 7, y = field.y + (field.h - tall) / 2;
    const int lead = handle_ ? Canvas::text_width("@", font) + (tall == 14 ? 8 : 4) : 0, room = beside - lead;
    std::string shown = text;
    bool cut = false;
    while (!secret && !shown.empty() && Canvas::text_width(shown, font) > room) drop_first_letter(shown), cut = true;
    int x = field.x + 12 + lead;
    if (handle_) c.text(field.x + 12, y, "@", app.look.accent, font);
    if (shown.empty()) c.text(x + 8, field.cy() - 2, ellipsis(empty, room), mix(t.dim, t.back, 0.3f));
    else if (cut && !handle_) c.text(field.x + 4, y + 2, "...", t.dim);
    x = secret ? draw_password(app, c, x, y, room, text, seen, this, t.text, inside) : draw_typed(app, c, x, y, shown, typed_, gone_, erased_, t.text, inside, font);
    if (int(app.time * 2.2) % 2 == 0) c.fill({x + 2, y - 2, 2, tall + 4}, app.look.accent);
    c.text(field.right() - 10 - Canvas::text_width(count), field.cy() - 2 - (typed_ < 0.09f ? 2 : 0), count, typed_ < 0.16f ? app.look.accent : t.dim);

    if (!on_screen(app)) {
        if (quick_) return;
        return c.text(r.x, field.bottom() + 10, ellipsis(tr("digite no teclado // enter: pronto", "type on the keyboard // enter: done"), r.w), t.dim);
    }
    constexpr int kWidest = 60;  // Of a key.
    const int wide = std::min(r.w, int(kKeyUnits) * kWidest), gap = wide < 200 ? 2 : 3, top = field.bottom() + 8, x0 = r.x + (r.w - wide) / 2;
    const float unit = float(wide + gap) / kKeyUnits;
    const int kh = std::clamp((r.bottom() - top - gap * (kKeyRows - 1)) / kKeyRows, 14, std::clamp(int(unit), 26, 40));
    const bool pad = app.input.using_gamepad(), large = kh >= 22 && unit >= 24;
    const Keys all = keys();
    for (int row = 0; row < kKeyRows; ++row)
        for (int column = 0; column < int(all[size_t(row)].size()); ++column) {
            const Key& key = all[size_t(row)][size_t(column)];
            const int left = x0 + int(std::lround(key.at * unit)), right = x0 + int(std::lround((key.at + key.wide) * unit)) - gap;
            Rect k{left, top + row * (kh + gap), right - left, kh};
            const bool on = row_ == row && column_ == column, strong = key.does == Does::Ready && !text.empty();
            const float own = std::clamp((since - 0.02f - float(k.x - x0) / 4000.f - float(k.y - top) / 1800.f) / 0.1f, 0.f, 1.f);
            if (own <= 0) continue;
            k = k.moved(0, -int(std::lround((1 - ease_out(own)) * 6)));
            const Rect at = k.moved(0, on && pressed_ < 0.12f ? 1 : 0);
            c.fill_round(at, strong ? app.look.accent : mix(t.panel_light, t.panel, key.does == Does::Type ? 0.4f : 0.75f), app.look.key());

            const char* const* icon = nullptr;
            std::string label = key.letter;
            Font face = large ? Font::CasedBig : Font::Cased;
            Act button = Act::None;
            bool lit = false;
            switch (key.does) {
                case Does::Type: break;
                case Does::Shift: icon = shift_ == Off ? kShift : shift_ == Once ? kShiftOn : kShiftLock, lit = shift_ != Off, button = Act::PrevArea; break;
                case Does::Erase: icon = kErase, button = Act::Notices; break;
                case Does::Signs: label = page_ == Signs ? "abc" : "#+=", face = Font::Cased, button = Act::NextArea;
                    if (Canvas::text_width(label, face) > at.w - 2) label = label.substr(0, 1);
                    break;
                case Does::Accents: label = page_ == Accents ? "abc" : "áé", face = Font::Cased; break;
                case Does::Paste: icon = mask::paste; break;
                case Does::Middle: label = secret ? (seen ? tr("ocultar", "hide") : tr("ver", "show")) : spaces_ ? tr("espaço", "space") : tr("limpar", "clear"), face = Font::Small, button = Act::Edit; break;
                case Does::Ready:
                    label = tr("pronto", "done"), face = Font::Small, button = Act::Start;
                    if (Canvas::text_width(label, face) > at.w - 4) icon = kCheck;
                    break;
            }
            const Color ink = strong ? brand::ink : lit ? app.look.accent : t.text;
            const int times = icon && large ? 2 : 1, w = icon ? int(std::strlen(icon[0])) * times : Canvas::text_width(label, face);
            const int bw = pad && button != Act::None ? key_width(app, button) : 0;
            const bool both = bw && bw + 4 + w <= at.w - 6, alone = bw && !both && !icon && w > at.w - 2;
            const int cx = at.cx() + (both ? (bw + 4) / 2 : 0);
            if (both || alone) draw_key(app, c, button, both ? cx - w / 2 - 4 - bw : at.cx() - bw / 2, at.y + (at.h - 13) / 2);
            if (icon) draw_mask(c, icon, cx, at.cy(), times, ink);
            else if (!alone) c.text_center(cx, at.y + (at.h - (face == Font::CasedBig ? 14 : face == Font::Cased ? 7 : 5)) / 2, letters(label) <= 2 ? label : ellipsis(label, at.w - 2, face), ink, face);
            if (on) draw_focus(app, c, k, app.look.key());
            // Uses the key directly instead of Ok, which confirms the text when typing on a real
            // keyboard.
            app.spots.add(c, k.grown(1), [this, row, column](App&) { point(keys(), row, column); }, key.does == Does::Ready ? Spots::Do() : [this](App& app) { press_key(app), touched_ = true; });
        }
}

std::vector<Hint> SearchField::hints(App& app) const { return entry_.hints(app, tr("voltar", "back")); }

int draw_typed(App& app, Canvas& c, int x, int y, const std::string& text, float typed, const std::string& gone, float erased, Color ink, Color back,
               Font font) {
    const int lift = font == Font::Big || font == Font::CasedBig ? 6 : 4;
    const std::string most = text.empty() ? "" : first_letters(text, letters(text) - 1), last = text.substr(most.size());
    c.text(x, y, most, ink, font);
    x += Canvas::text_width(most, font);
    const float land = std::min(1.f, typed / 0.16f);
    c.text(x, y - int(std::lround((1 - ease_out(land)) * float(lift))), last, mix(app.look.accent, ink, land), font);
    x += Canvas::text_width(last, font);
    if (const float k = std::min(1.f, erased / 0.22f); k < 1 && !gone.empty())
        c.text(x, y - int(std::lround(ease_out(k) * float(lift + 2))), gone, mix(app.look.accent, back, k), font);
    return x;
}

void draw_written(App& app, Canvas& c, int x, int y, int pitch, const std::vector<std::string>& lines, const TextEntry& entry, Color ink, Color back) {
    int end = x;
    for (size_t k = 0; k < lines.size(); ++k)
        if (k + 1 < lines.size()) c.text(x, y + int(k) * pitch, lines[k], ink, Font::Cased);
        else end = draw_typed(app, c, x, y + int(k) * pitch, lines[k], entry.typed(), entry.gone(), entry.erased(), ink, back, Font::Cased);
    if (!entry.text.empty() && entry.text.back() == ' ') end += 8;
    if (int(app.time * 2.2) % 2 == 0) c.fill({end + 1, y + pitch * std::max(0, int(lines.size()) - 1) - 1, 1, 9}, app.look.accent);
}

void SearchField::draw(App& app, Canvas& c, const Rect& button, const Rect& f, size_t found, Act key) {
    static const char* const kGlass[] = {".###...", "#...#..", "#...#..", "#...#..", ".###...", "....##.", ".....##"};
    const Theme& t = app.theme();
    const Color inside = mix(t.panel, t.back, 0.45f);
    const bool here = focused && !app.settings.screen_keyboard;
    const bool under = !focused && app.spots.add(c, f, nullptr, [this](App& app) { focus(app); });
    const bool lit = !query.empty() || here || under;
    c.fill_round(f, inside, std::max(2, app.look.key()));
    if (lit) c.fill_round(f, t.panel_light, std::max(2, app.look.key())), c.fill_round(f.grown(-1), inside, std::max(1, app.look.key() - 1));
    c.mask(kGlass, 7, f.x + 7, f.y + 6, lit ? app.look.accent : t.dim);
    const std::string count = std::to_string(found);
    const int cw = Canvas::text_width(count), room = f.w - 20 - cw - 14;
    draw_key(app, c, key, button.x, button.y + (button.h - 13) / 2);
    std::string shown = query;
    while (Canvas::text_width(shown) > room - 4 && !shown.empty()) shown.erase(0, 1);
    int end = f.x + 19;
    if (here) end = draw_typed(app, c, end, f.y + 7, shown, entry_.typed(), entry_.gone(), entry_.erased(), t.text, inside);
    else c.text(end, f.y + 7, shown, t.text), end += Canvas::text_width(shown);
    if (query.empty()) c.text(f.x + 19 + (here ? 4 : 0), f.y + 7, ellipsis(tr("pesquisar", "search"), room), mix(t.dim, inside, here ? 0.35f : 0));
    if (here && int(app.time * 2.2) % 2 == 0) c.fill({end + (query.empty() ? -1 : 1), f.y + 5, 1, 9}, app.look.accent);
    const bool hop = here && entry_.typed() < 0.09f;
    c.text(f.right() - 8 - cw, f.y + 7 - (hop ? 2 : 0), count, here && entry_.typed() < 0.16f ? app.look.accent : t.dim);
    if (here) draw_focus(app, c, f, std::max(2, app.look.key()), std::min(1.f, since_ / 0.14f));
}

void draw_small_wall(App& app, Canvas& c, const Rect& r, const Theme& th) {
    static Image waves;
    WaveLight light;
    light.color = app.look.accent, light.x = float(r.w) * 0.3f, light.y = float(r.h) * 0.5f, light.amount = 0.5f * app.look.room;
    draw_waves(waves, r.w, r.h, 1, std::max(0.25f, float(r.w) / 640), th, 0, light);
    c.picture(waves, r, app.look.tile(), 1, 0, 0);
}

void draw_small_home(App& app, Canvas& c, const Rect& r, const Theme& th, const int colors[7]) {
    const int key = app.look.key();
    if (!draw_wallpaper(app, c, r, app.look.tile(), th)) draw_small_wall(app, c, r, th);
    const int pad = std::max(8, r.w / 22);
    const Profile* me = app.settings.inside ? app.profiles.active() : nullptr;
    const int side = me ? 19 : 13;  // Minimum size for a face to be recognizable.
    const Rect who{r.x + pad, r.y + pad - (side - 13) / 2, side, side};
    if (me) {
        draw_avatar(c, who, *me, 3);
        c.text(who.right() + 6, who.cy() - 2, ellipsis(me->name, r.w / 2 - side - 6 - pad), th.text);
    } else {
        static constexpr Color kTints[] = {rgb(0xffb320), rgb(0x86d11f), rgb(0x5fc2f0), rgb(0xf27ab0), rgb(0xb89cf0), rgb(0xffb38a)};
        c.fill_round(who, kTints[colors[0] % 6], 3);
        const Color figure = see_through(brand::cream, 0.85f);
        c.fill_round({who.cx() - 2, who.y + 3, 5, 4}, figure, 2), c.fill_round({who.cx() - 4, who.y + 8, 9, 5}, figure, 2);
        c.fill_round({who.right() + 6, who.cy() - 2, 34, 4}, th.dim, 2);
    }
    const Rect clock{r.right() - pad - 32, r.y + pad, 32, 13};
    c.fill_round(clock, th.panel, key);
    c.text_center(clock.cx(), clock.cy() - 2, "12:00", th.text);
    const int room_w = r.w - 2 * pad - 12, room_h = r.h - 2 * pad - 13 - 8 - 22 - 12, gap = 5;
    const int cw = std::max(6, std::min((room_w - 3 * gap) / 4, (room_h - 2 * gap) / 3)), rh = cw;
    const int gw = 4 * cw + 3 * gap, gh = 3 * rh + 2 * gap;
    const Rect panel{r.cx() - gw / 2 - 6, who.bottom() + 8 + (room_h - gh) / 2, gw + 12, gh + 12};
    c.fill_round(panel, see_through(th.panel, 0.9f), key + 2);
    struct Cell { int col, row, w, h; };
    static constexpr Cell kCells[] = {{0, 0, 2, 2}, {2, 0, 1, 1}, {3, 0, 1, 1}, {2, 1, 2, 1}, {0, 2, 1, 1}, {1, 2, 2, 1}, {3, 2, 1, 1}};
    static constexpr const char* kPadArt[] = {".#########.", "##.#####.##", "#...###.#.#", "##.#####.##", "###########", ".###...###."};
    for (int k = 0; k < 7; ++k) {
        const Cell& cell = kCells[k];
        const Rect tile{panel.x + 6 + cell.col * (cw + gap), panel.y + 6 + cell.row * (rh + gap), cell.w * cw + (cell.w - 1) * gap, cell.h * rh + (cell.h - 1) * gap};
        if (k == 0) c.fill_round(tile.grown(2), app.look.accent, key + 2);
        static constexpr Color kTints[] = {rgb(0xffb320), rgb(0x86d11f), rgb(0x5fc2f0), rgb(0xf27ab0), rgb(0xb89cf0), rgb(0xffb38a), rgb(0x6fd6a0), rgb(0xe0504a)};
        const Color tint = kTints[colors[k] % 8];
        c.fill_round(tile, mix(tint, th.panel, 0.15f), key);
        const int z = k == 0 ? 3 : 2, w = 11 * z, h = 6 * z, ox = tile.cx() - w / 2, oy = tile.cy() - h / 2;
        const Color ink = see_through(brand::ink, 0.3f);
        for (int py = 0; py < 6; ++py)
            for (int px = 0; px < 11; ++px)
                if (kPadArt[py][px] == '#') c.blend(Image(z, z, ink), ox + px * z, oy + py * z);
    }
    const int by = r.bottom() - pad - 13;
    c.fill_round({r.x + pad, by, 26, 13}, th.panel, key);
    c.fill({r.x + pad + 7, by + 4, 12, 1}, th.dim), c.fill({r.x + pad + 7, by + 6, 12, 1}, th.dim), c.fill({r.x + pad + 7, by + 8, 12, 1}, th.dim);
    const Rect pages{r.cx() - 22, by, 44, 13};
    c.fill_round(pages, th.panel, key);
    for (int k = 0; k < 4; ++k) c.fill_round({pages.x + 7 + k * 8, pages.cy() - 2, 5, 5}, k == 0 ? app.look.accent : th.panel_light, 2);
}

}  // namespace catui
