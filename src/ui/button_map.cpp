#include "ui/button_map.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "library/library.hpp"
#include "ui/app.hpp"
#include "ui/pad_preview.hpp"

namespace catui {
namespace {

using Row = ButtonMap::Row;
constexpr int kPitch = 20, kGroupGap = 5, kHead = 13, kCell = 50;
constexpr float kWait = 5;

int row_y(const std::vector<Row>& rows, int row) {
    int y = 0;
    for (int i = 0; i < row; ++i) {
        const bool last = i + 1 == int(rows.size());
        y += kPitch + (last || (i + 1 < int(rows.size()) && rows[size_t(i + 1)].group != rows[size_t(i)].group) ? kGroupGap : 0);
    }
    return y;
}

const std::vector<Row>& every() {
    static const std::vector<Row> all = {
        {Pad::Up, "cima", "up", 0}, {Pad::Down, "baixo", "down", 0}, {Pad::Left, "esquerda", "left", 0}, {Pad::Right, "direita", "right", 0},
        {Pad::B, "b", "b", 1}, {Pad::A, "a", "a", 1}, {Pad::Y, "y", "y", 1}, {Pad::X, "x", "x", 1},
        {Pad::L, "l", "l", 2}, {Pad::R, "r", "r", 2}, {Pad::L2, "l2", "l2", 2}, {Pad::R2, "r2", "r2", 2},
        {Pad::L3, "l3", "l3", 3}, {Pad::R3, "r3", "r3", 3}, {Pad::Select, "select", "select", 4}, {Pad::Start, "start", "start", 4},
    };
    return all;
}

// Button names of each console. Pad uses the SNES layout, so B is the bottom button and A the right
// one.
std::vector<Row> rows_of(const std::string& console) {
    struct Named {
        Pad pad;
        const char *pt, *en;
    };
    static const std::map<std::string, std::vector<Named>> consoles = {
        {"snes", {{Pad::B, "b", "b"}, {Pad::A, "a", "a"}, {Pad::Y, "y", "y"}, {Pad::X, "x", "x"}, {Pad::L, "l", "l"}, {Pad::R, "r", "r"},
                  {Pad::Select, "select", "select"}, {Pad::Start, "start", "start"}}},
        {"nes", {{Pad::B, "b", "b"}, {Pad::A, "a", "a"}, {Pad::Select, "select", "select"}, {Pad::Start, "start", "start"}}},
        {"gba", {{Pad::B, "b", "b"}, {Pad::A, "a", "a"}, {Pad::L, "l", "l"}, {Pad::R, "r", "r"},
                 {Pad::Select, "select", "select"}, {Pad::Start, "start", "start"}}},
        // Genesis Plus GX maps the bottom row to Y, B and A, and the top row to L, X and R.
        {"megadrive", {{Pad::Y, "a", "a"}, {Pad::B, "b", "b"}, {Pad::A, "c", "c"}, {Pad::L, "x", "x"}, {Pad::X, "y", "y"}, {Pad::R, "z", "z"},
                       {Pad::Select, "mode", "mode"}, {Pad::Start, "start", "start"}}},
        {"3ds", {{Pad::B, "b", "b"}, {Pad::A, "a", "a"}, {Pad::Y, "y", "y"}, {Pad::X, "x", "x"}, {Pad::L, "l", "l"}, {Pad::R, "r", "r"},
                 {Pad::L2, "zl", "zl"}, {Pad::R2, "zr", "zr"}, {Pad::Select, "select", "select"}, {Pad::Start, "start", "start"}}},
        {"ps2", {{Pad::B, "cruz", "cross"}, {Pad::A, "círculo", "circle"}, {Pad::Y, "quadrado", "square"}, {Pad::X, "triângulo", "triangle"},
                 {Pad::L, "l1", "l1"}, {Pad::R, "r1", "r1"}, {Pad::L2, "l2", "l2"}, {Pad::R2, "r2", "r2"},
                 {Pad::L3, "l3", "l3"}, {Pad::R3, "r3", "r3"}, {Pad::Select, "select", "select"}, {Pad::Start, "start", "start"}}},
        {"ps4", {{Pad::B, "cruz", "cross"}, {Pad::A, "círculo", "circle"}, {Pad::Y, "quadrado", "square"}, {Pad::X, "triângulo", "triangle"},
                 {Pad::L, "l1", "l1"}, {Pad::R, "r1", "r1"}, {Pad::L2, "l2", "l2"}, {Pad::R2, "r2", "r2"},
                 {Pad::L3, "l3", "l3"}, {Pad::R3, "r3", "r3"}, {Pad::Select, "share", "share"}, {Pad::Start, "options", "options"}}},
        {"switch", {{Pad::B, "b", "b"}, {Pad::A, "a", "a"}, {Pad::Y, "y", "y"}, {Pad::X, "x", "x"}, {Pad::L, "l", "l"}, {Pad::R, "r", "r"},
                    {Pad::L2, "zl", "zl"}, {Pad::R2, "zr", "zr"}, {Pad::L3, "l3", "l3"}, {Pad::R3, "r3", "r3"},
                    {Pad::Select, "menos", "minus"}, {Pad::Start, "mais", "plus"}}},
    };
    const auto found = consoles.find(console == "ps3" || console == "ps1" || console == "psp" ? "ps2" : console == "nds" ? "snes" : console);
    if (found == consoles.end()) return every();
    std::vector<Row> out;
    for (const Row& d : every()) {  // Keep the order of every(), so groups stay together.
        if (d.group == 0) {
            out.push_back(d);
            continue;
        }
        for (const Named& n : found->second)
            if (n.pad == d.pad) out.push_back({d.pad, n.pt, n.en, d.group});
    }
    return out;
}

// Uses the first console the runner supports. Empty if unknown.
std::string console_of(App& app, const std::string& runner) {
    // Not listed in the app yet, but the store has a core for it.
    std::string system = runner == "citra" ? "3ds" : "";
    for (const Core& core : app.library.cores())
        if (core.id == runner && !core.systems.empty()) system = core.systems.front()->id;
    for (const System& s : systems())
        for (const char* e : s.emulators)
            if (runner == e) system = s.id;
    return system == "switch2" ? "switch" : system;
}

float glide(float from, float to, double dt, float speed) {
    const float next = to + (from - to) * std::exp(-speed * float(dt));
    return std::fabs(next - to) < 0.2f ? to : next;
}

bool changed(const Mapping& m, int b, int column) {
    const Mapping& standard = Mapping::standard();
    return column == 0 ? m.pad[size_t(b)] != standard.pad[size_t(b)] : m.key[size_t(b)] != standard.key[size_t(b)];
}

}  // namespace

void ButtonMap::start(App& app) {
    rows_ = rows_of(console_of(app, runner_));
    row_ = 0, column_ = 0, waiting_ = false, scroll_ = 0, focus_row_ = 0, focus_column_ = 0, done_row_ = -1;
}

OwnPage::Went ButtonMap::act(App& app, Act a) {
    if (waiting_) {  // The next press is handled in update(). Clicking cancels.
        if (app.input.from_mouse()) waiting_ = false, app.mixer.sfx("back");
        return Went::Stay;
    }
    const bool reset = row_ == int(rows_.size());
    switch (a) {
        case Act::Back: return app.mixer.sfx("back"), Went::Back;
        case Act::Up:
        case Act::Down: {
            const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, last_row());
            if (to != row_) row_ = to, app.mixer.sfx("nav");
            return Went::Stay;
        }
        case Act::Left:
        case Act::Right: {
            const int to = a == Act::Right ? 1 : 0;
            if (!guide_ && !reset && to != column_) column_ = to, app.mixer.sfx("nav");
            return Went::Stay;
        }
        case Act::Ok:
            if (guide_) return Went::Stay;
            if (reset) {
                app.settings.mappings.erase(runner_), app.settings.save();
                app.alert(tr("botões no padrão", "buttons at their default"));
                done_row_ = -2, done_ = 0;
                return app.mixer.sfx("ok"), Went::Stay;
            }
            waiting_ = true, wait_ = 0, app.input.press.reset();
            return app.mixer.sfx("open"), Went::Stay;
        default: return Went::Stay;
    }
}

void ButtonMap::update(App& app, double dt) {
    time_ += float(dt), done_ += float(dt);
    const int last = last_row();
    const int most = most_ = std::max(0, row_y(rows_, last) + kPitch - rows_h_);
    const int y = row_y(rows_, row_), to = app.spots.leads() ? std::clamp(int(std::lround(scroll_)), y + kPitch - rows_h_, y) : y - (rows_h_ - kPitch) / 2;
    scroll_ = glide(scroll_, roll_.to(row_, float(std::clamp(to, 0, most))), dt, 16);
    focus_row_ = glide(focus_row_, float(row_y(rows_, row_)), dt, 22);
    focus_column_ = glide(focus_column_, row_ == last ? 2.f : float(column_), dt, 22);
    if (!waiting_) return;
    if (!app.input.press) {
        if ((wait_ += float(dt)) > kWait) waiting_ = false, app.mixer.sfx("back");
        return;
    }
    const Press press = *std::exchange(app.input.press, std::nullopt);
    if (press.key != (column_ == 1)) return waiting_ = false, app.mixer.sfx("back");
    if (row_ >= int(rows_.size())) return void(waiting_ = false);
    const int b = int(rows_[size_t(row_)].pad);
    Mapping m = app.settings.mapping(runner_);
    auto& codes = press.key ? m.key : m.pad;
    const int was = codes[size_t(b)];
    for (int& code : codes)
        if (code == press.code) code = was;  // Swap with the button that was using it.
    codes[size_t(b)] = press.code;
    if (m == Mapping::standard()) app.settings.mappings.erase(runner_);
    else app.settings.mappings[runner_] = m;
    app.settings.save();
    waiting_ = false, done_row_ = row_, done_ = 0;
    app.mixer.sfx("ok");
}

void ButtonMap::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Mapping& m = app.settings.mapping(runner_);
    const int list_w = std::clamp(r.w * 2 / 5, 168, 200);
    Rect list{r.x + 6, r.y + 6, list_w - 6, r.h - 10};
    Rect stage{r.x + list_w + 10, r.y + 6, r.w - list_w - 16, r.h - 10};
    const bool stacked = stage.w < 160;
    if (stacked) {
        const int height = std::clamp(r.h - 78, 60, 154);
        stage = {r.x - 10, r.y, r.w + 20, height};
        list = {r.x - 6, stage.bottom() + 6, r.w + 12, r.h - height - 6};
    }
    const int pad_x = list.right() - 2 * kCell - 6, key_x = list.right() - kCell - 2;

    if (guide_) {
        c.text(list.x + 7, list.y + 2, tr("configure no RPCS3", "configure in RPCS3"), t.dim, Font::Thin);
    } else {
        c.text(list.x + 7, list.y + 2, tr("jogo", "game"), t.dim, Font::Thin);
        c.text_center(pad_x + kCell / 2, list.y + 2, tr("controle", "controller"), column_ == 0 && row_ < int(rows_.size()) ? app.look.accent : t.dim, Font::Thin);
        c.text_center(key_x + kCell / 2, list.y + 2, tr("teclado", "keyboard"), column_ == 1 && row_ < int(rows_.size()) ? app.look.accent : t.dim, Font::Thin);
    }

    const Rect rows{list.x, list.y + kHead, list.w, list.h - kHead};
    rows_h_ = rows.h;
    const int top = rows.y - int(std::lround(scroll_));
    const Rect was = c.clip();
    c.set_clip(intersect(Rect{rows.x - 4, rows.y, rows.w + 8, rows.h}, was));
    if (!waiting_) roll_.area(app, c, rows, 1, float(most_), scroll_);
    static Canvas nowhere;
    auto glyph = [&](int code, bool key, int cx, int cy, bool down) {
        const std::string name = code < 0 ? "" : key ? Input::key_prompt(code) : app.input.pad_prompt(code);
        if (name.empty()) return c.text_center(cx, cy - 2, "-", t.dim);
        const int w = draw_prompt(app, nowhere, name, 0, 0);
        if (w <= kCell - 6) return void(draw_prompt(app, c, name, cx - w / 2, cy - 7, down));
        // Too long for the key image, so draw a wider key with the short name.
        std::string label = name.substr(name.find(':') + 1);
        for (const auto& [from, to] : {std::pair<std::string, std::string>{"left_", "l"}, {"right_", "r"}, {"_", ""}})
            for (size_t at; (at = label.find(from)) != std::string::npos;) label.replace(at, from.size(), to);
        label = ellipsis(label, kCell - 12);
        const int lw = Canvas::text_width(label) + 8;
        const Rect cap{cx - lw / 2, cy - 6, lw, 12};
        c.fill_round(cap, mix(t.text, t.panel, 0.15f), 2);
        c.fill({cap.x + 2, cap.bottom() - 1, cap.w - 4, 1}, mix(t.text, t.back, 0.5f));
        c.text_center(cx, cy - 3, label, t.panel);
    };
    const int count = last_row() + 1;
    for (int i = 0; i < count; ++i) {
        const Rect row{rows.x, top + row_y(rows_, i), rows.w, kPitch - 2};
        if (row.bottom() < rows.y - 4 || row.y > rows.bottom() + 4) continue;
        if (!waiting_) app.spots.pick(c, {row.x, row.y, row.w, kPitch}, row_, i);
        const bool blink = done_ < 0.6f && (done_row_ == i || (done_row_ == -2 && i < count - 1)) && int(done_ * 10) % 2 == 0;
        if (i == int(rows_.size())) {
            const Rect b{row.x, row.y + 2, row.w, row.h};
            c.fill_round(b, mix(t.panel, t.back, 0.3f), app.look.key());
            c.text_center(b.cx(), b.y + (b.h - 5) / 2, tr("voltar todos ao padrão", "all back to the default"), row_ == i ? t.text : t.dim);
            continue;
        }
        const Row& btn = rows_[size_t(i)];
        const int b = int(btn.pad), mid = row.y + row.h / 2;
        c.fill_round(row, mix(t.panel, t.back, row_ == i ? 0.1f : 0.35f), app.look.key());
        c.text(row.x + 7, mid - 2, ellipsis(tr(btn.pt, btn.en), (guide_ ? row.w : pad_x - row.x) - 11), row_ == i ? t.text : t.dim);
        if (guide_) continue;
        for (int col = 0; col < 2; ++col) {
            const Rect cell{col == 0 ? pad_x : key_x, row.y + 1, kCell, row.h - 2};
            const bool asking = waiting_ && row_ == i && column_ == col;
            if (!waiting_)
                app.spots.add(c, {cell.x - 1, row.y, cell.w + 2, kPitch}, [this, i, col](App& app) {
                    if (row_ != i || column_ != col) row_ = i, column_ = col, app.mixer.sfx("nav");
                });
            c.fill_round(cell, asking ? see_through(app.look.accent, 0.25f + 0.2f * std::sin(time_ * 8)) : blink ? see_through(app.look.accent, 0.35f) : t.panel, app.look.key());
            if (asking) c.text_center(cell.cx(), mid - 2, "...", app.look.accent);
            else glyph(col == 0 ? m.pad[size_t(b)] : m.key[size_t(b)], col == 1, cell.cx(), mid, false);
            if (changed(m, b, col)) c.fill({cell.right() - 4, cell.y + 2, 2, 2}, app.look.accent);
        }
    }
    c.set_clip(was);
    {
        const float k = guide_ ? 1.f : std::clamp(focus_column_ - 1, 0.f, 1.f), col = std::min(focus_column_, 1.f);
        const float x = float(pad_x) + col * float(key_x - pad_x), y = float(top) + focus_row_;
        const float left = x + (float(rows.x) - x) * k, width = float(kCell) + float(rows.w - kCell) * k;
        const Rect lit{int(std::lround(left)), int(std::lround(y + 1 + k)), int(std::lround(width)), kPitch - 4};
        c.set_clip(intersect(Rect{rows.x - 4, rows.y, rows.w + 8, rows.h}, was));
        draw_focus(app, c, lit, app.look.key());
        c.set_clip(was);
    }

    if (waiting_) app.spots.button(c, c.bounds(), Act::Back);

    draw_panel(app, c, stage);
    const Rect inner = stage.grown(stacked ? -3 : -8);
    const bool reset = row_ >= int(rows_.size());
    const Row& btn = rows_[size_t(std::min(row_, int(rows_.size()) - 1))];
    const int b = int(btn.pad);
    const std::string name = tr(btn.pt, btn.en);
    if (!reset) c.text_center(inner.cx(), inner.y + 2, name, t.text, Font::Big);
    const Rect art{inner.x, inner.y + 16, inner.w, inner.h - 16 - (waiting_ ? 14 : 0)};
    const float beat = waiting_ ? 0.55f + 0.45f * std::sin(time_ * 8) : 1;
    const int width = stage.w - 8 >= 216 && art.h >= 120 ? 216 : 96;
    const Image& still = pad_still(app, app.input.pad_kind(), width);
    const std::vector<int> codes = reset || m.pad[size_t(b)] < 0 ? std::vector<int>{} : std::vector<int>{m.pad[size_t(b)]};
    draw_pad_marked(app, c, app.input.pad_kind(), width, art.cx() - still.w / 2, art.cy() - still.h / 2, codes, beat);
    if (waiting_) {
        const std::string line = (column_ == 0 ? std::string(tr("aperte o botão para ", "press the button for ")) : std::string(tr("aperte a tecla para ", "press the key for "))) +
                                 name + "... " + std::to_string(int(std::ceil(kWait - wait_)));
        c.text_center(inner.cx(), inner.bottom() - 6, ellipsis(line, inner.w), mix(t.text, app.look.accent, beat));
    }
}

std::vector<Hint> ButtonMap::hints(App&) const {
    if (guide_) return {{Act::Back, tr("voltar", "back")}};
    if (waiting_) return {};
    if (row_ >= int(rows_.size())) return {{Act::Ok, tr("voltar ao padrão", "back to the default")}, {Act::Back, tr("voltar", "back")}};
    return {{Act::Ok, tr("trocar", "change")}, {Act::Back, tr("voltar", "back")}};
}

}  // namespace catui
