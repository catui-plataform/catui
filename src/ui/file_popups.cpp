#include "ui/file_popups.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include "library/art.hpp"

namespace catui {
namespace {

constexpr int kAction = 25, kActionHead = 62, kButton = 22, kFile = 13, kLine = 12;
constexpr size_t kShown = 3, kTextMost = 256 * 1024;

bool one_of(const fs::path& file, std::initializer_list<const char*> extensions) {
    const std::string e = lower(file.extension().string());
    return std::any_of(extensions.begin(), extensions.end(), [&](const char* one) { return e == one; });
}

}  // namespace

bool is_text(const fs::path& file) { return one_of(file, {".txt", ".md", ".log", ".ini", ".cfg", ".conf", ".json", ".xml", ".yml", ".yaml", ".toml", ".nfo", ".csv", ".cue", ".m3u"}); }

void FileActions::open(App& app) { at_ = 0, scroll_ = 0, roll_.reset(), open_ = true, app.mixer.sfx("open"); }

std::vector<FileActions::Cell> FileActions::cells() const {
    std::vector<Cell> all;
    int row = 0, column = 0;
    for (const Item& item : items) {
        if (item.danger && column) ++row, column = 0;
        all.push_back({row, item.danger || columns_ == 1 ? -1 : column});
        if (item.danger || ++column >= columns_) ++row, column = 0;
    }
    return all;
}

void FileActions::act(App& app, Act a) {
    if (a == Act::Back || a == Act::Notices || a == Act::Menu) return open_ = false, app.mixer.sfx("back");
    if (items.empty()) return;
    const std::vector<Cell> all = cells();
    const Cell now = all[size_t(at_)];
    const int n = int(all.size()), last = all.back().row;
    int to = at_;
    if (a == Act::Up || a == Act::Down) {
        const int row = (now.row + (a == Act::Down ? 1 : last)) % (last + 1);
        for (int i = 0; i < n; ++i)
            if (all[size_t(i)].row == row && (all[size_t(i)].column <= std::max(0, now.column) || to == at_)) to = i;
    } else if ((a == Act::Left || a == Act::Right) && now.column >= 0) {
        const int beside = at_ + (a == Act::Right ? 1 : -1);
        if (beside >= 0 && beside < n && all[size_t(beside)].row == now.row) to = beside;
    } else if (a == Act::Ok) {
        const Item item = items[size_t(at_)];  // A copy: running it may change them.
        if (!item.value) open_ = false;
        app.mixer.sfx("ok");
        return item.run();
    }
    if (to != at_) at_ = to, app.mixer.sfx("nav");
}

void FileActions::update(double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.22f : -0.16f), 0.f, 1.f);
    if (items.empty()) return;
    const float row = float(cells()[size_t(std::min(at_, int(items.size()) - 1))].row);
    scroll_ = follow(scroll_, roll_.to(at_, std::clamp(scroll_, row - float(seen_ - 1), row)), dt, 18);
}

void FileActions::draw(App& app, Canvas& c) {
    if (out_ <= 0 || items.empty()) return;
    const Theme& t = app.theme();
    const int w = std::min(400, c.w() - 16);
    columns_ = w >= 300 ? 2 : 1;
    const std::vector<Cell> all = cells();
    const int rows = all.back().row + 1, foot = popup_foot(app), h = std::min(kActionHead + rows * kAction + 8 + foot, c.h() - 12);
    draw_popup(app, c, layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, out_, open_, {{Act::Ok, tr("escolher", "choose")}, {Act::Back, tr("fechar", "close")}}, [&](Canvas& on, const Rect& r) {
        if (picture) picture(on, {r.x + 12, r.y + 10, 44, 44});
        const int x = r.x + 66, room = r.right() - 12 - x;
        on.text(x, r.y + 21, ellipsis(name, room, Font::Cased), t.text, Font::Cased);
        on.text(x, r.y + 36, ellipsis(about, room), t.dim);
        const Rect list{r.x + 8, r.y + kActionHead, r.w - 16, r.h - kActionHead - 4};
        seen_ = std::max(1, list.h / kAction);
        const int above = int(std::lround(scroll_ * kAction)), below = std::max(0, rows * kAction - list.h - above);
        roll_.area(app, on, list, kAction, float(rows * kAction - list.h) / kAction, scroll_);
        melt_.keep(on, list);
        const Rect was = on.clip();
        on.set_clip(intersect(was, list));
        const Color danger = notice_color(NoticeKind::Alert);
        for (int i = 0; i < int(items.size()); ++i) {
            const Item& item = items[size_t(i)];
            const Cell at = all[size_t(i)];
            const int cw = at.column < 0 ? list.w : (list.w - (columns_ - 1) * 4) / columns_;
            const Rect cell{list.x + std::max(0, at.column) * (cw + 4), list.y + at.row * kAction - above, cw, kAction - 3};
            if (cell.bottom() < list.y || cell.y > list.bottom()) continue;
            const bool lit = i == at_;
            app.spots.pick(on, cell, at_, i);
            on.fill_round(cell, mix(t.panel, t.panel_light, lit ? 1.f : 0.45f), app.look.key());
            const Rect box{cell.x + 4, cell.y + 3, 18, 16};
            on.fill_round(box, item.danger ? see_through(danger, 0.18f) : mix(t.panel, t.text, 0.1f), 4);
            on.mask(item.icon, 7, box.x + 5, box.y + 5, item.danger ? danger : lit ? app.look.accent : t.dim);
            int right = cell.right() - 8;
            if (item.value) {
                const std::string value = item.value();
                right -= Canvas::text_width(value), on.text(right, cell.y + 9, value, app.look.accent), right -= 6;
            }
            on.text(box.right() + 7, cell.y + 9, ellipsis(item.text, right - box.right() - 7), item.danger ? danger : t.text);
            if (lit) draw_focus(app, on, cell, app.look.key());
        }
        on.set_clip(was);
        melt_.draw(on, above, below);
    });
}

void FileAsk::open(App& app, std::string ask, std::string about, std::vector<Button> buttons, int at) {
    title = std::move(ask), text = std::move(about), buttons_ = std::move(buttons), at_ = at, open_ = true;
    app.mixer.sfx("open");
}

void FileAsk::act(App& app, Act a) {
    const int n = int(buttons_.size());
    if (a == Act::Back || a == Act::Menu) return open_ = false, app.mixer.sfx("back");
    if (a == Act::Up || a == Act::Down) return at_ = (at_ + (a == Act::Down ? 1 : n - 1)) % n, app.mixer.sfx("nav");
    if (a != Act::Ok) return;
    open_ = false, app.mixer.sfx("ok");
    if (const auto run = buttons_[size_t(at_)].run) run();
}

void FileAsk::update(double dt) { out_ = std::clamp(out_ + float(dt) / (open_ ? 0.22f : -0.16f), 0.f, 1.f); }

void FileAsk::draw(App& app, Canvas& c) {
    if (out_ <= 0) return;
    const Theme& t = app.theme();
    const int w = std::min(330, c.w() - 16), room = w - 28;
    const std::vector<std::string> said = text.empty() ? std::vector<std::string>{} : wrap(text, room, Font::Thin);
    const size_t shown = std::min(files.size(), kShown);
    const int rows = int(shown + (files.size() > shown)) * kFile, all = 34 + int(said.size()) * 9 + (said.empty() ? 0 : 6) + (rows ? rows + 5 : 0) + std::max(int(facts.size()) * kFile, picture && !facts.empty() ? 60 : 0) + (facts.empty() ? 0 : 5) + int(buttons_.size()) * kButton + 6;
    const int h = std::min(all + popup_foot(app), c.h() - 8);
    draw_popup(app, c, layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, out_, open_, {{Act::Ok, tr("escolher", "choose")}, {Act::Back, tr("fechar", "close")}}, [&](Canvas& on, const Rect& r) {
        const int x = r.x + 14;
        const bool big = Canvas::text_width(title, Font::Big) <= room;
        on.text(x, r.y + (big ? 13 : 16), big ? title : ellipsis(title, room), t.text, big ? Font::Big : Font::Small);
        int y = r.y + 32;
        for (const std::string& line : said) on.text(x, y, line, t.dim, Font::Thin), y += 9;
        if (!said.empty()) y += 6;
        for (size_t i = 0; i < shown; ++i) on.text(x, y, ellipsis(files[i], room, Font::Cased), t.text, Font::Cased), y += kFile;
        if (files.size() > shown) on.text(x, y, tr("e mais ", "and ") + std::to_string(files.size() - shown) + tr("", " more"), t.dim, Font::Thin), y += kFile;
        if (rows) y += 5;
        const int beside = picture && !facts.empty() ? 68 : 0;
        if (beside) picture(on, {x, y, 56, 56});
        for (const auto& [name, value] : facts) {
            on.text(x + beside, y, name, t.dim, Font::Thin);
            const std::string v = ellipsis(value, room - beside - Canvas::text_width(name, Font::Thin) - 12);
            on.text(r.right() - 14 - Canvas::text_width(v), y, v, t.text), y += kFile;
        }
        y = r.bottom() - 6 - int(buttons_.size()) * kButton;
        for (int i = 0; i < int(buttons_.size()); ++i, y += kButton) {
            const Rect b{r.x + 10, y, r.w - 20, kButton - 3};
            const Button& one = buttons_[size_t(i)];
            app.spots.pick(on, b, at_, i);
            on.fill_round(b, mix(t.panel, t.panel_light, i == at_ ? 1.f : 0.5f), app.look.key());
            on.text_center(b.cx(), b.y + 7, one.text, one.danger ? notice_color(NoticeKind::Alert) : t.text);
            if (i == at_) draw_focus(app, on, b, app.look.key());
        }
    });
}

bool FileView::opens(const fs::path& file) { return is_picture(file) || is_text(file); }

void FileView::open(App& app, std::vector<fs::path> all, const fs::path& file) {
    all_ = std::move(all), at_ = int(std::find(all_.begin(), all_.end(), file) - all_.begin());
    if (at_ >= int(all_.size())) all_ = {file}, at_ = 0;
    open_ = true, app.mixer.sfx("open"), read(app);
}

void FileView::read(App& app) {
    picture_ = is_picture(file()), line_ = 0, scroll_ = 0, wrapped_ = 0, text_.clear(), lines_.clear(), small_of_ = nullptr;
    if (picture_) {
        for (const int side : {at_ - 1, at_ + 1})
            if (side >= 0 && side < int(all_.size())) app.art.ahead(all_[size_t(side)]);
        return;
    }
    std::ifstream in(file(), std::ios::binary);
    text_.resize(kTextMost), in.read(text_.data(), std::streamsize(text_.size())), text_.resize(size_t(in.gcount()));
    std::erase(text_, '\r'), std::replace(text_.begin(), text_.end(), '\t', ' ');
}

void FileView::wrap_lines(int width) {
    if (wrapped_ == width) return;
    wrapped_ = width, lines_.clear();
    for (size_t from = 0; from <= text_.size();) {
        const size_t to = std::min(text_.find('\n', from), text_.size());
        const std::string line = text_.substr(from, to - from);
        from = to + 1;
        if (line.empty()) lines_.push_back("");
        else
            for (std::string& part : wrap(line, width, Font::Cased)) lines_.push_back(std::move(part));
    }
}

void FileView::act(App& app, Act a) {
    const int side = a == Act::Left || a == Act::PrevPage ? -1 : a == Act::Right || a == Act::NextPage ? 1 : 0;
    if (a == Act::Back || a == Act::Ok || a == Act::Menu) return open_ = false, app.mixer.sfx("back");
    if (side && at_ + side >= 0 && at_ + side < int(all_.size())) return at_ += side, read(app), app.mixer.sfx("page");
    if ((a == Act::Up || a == Act::Down) && !picture_)
        if (const int to = std::clamp(line_ + (a == Act::Down ? 3 : -3), 0, most_); to != line_) line_ = to, app.mixer.sfx("nav");
}

void FileView::update(double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.22f : -0.16f), 0.f, 1.f);
    scroll_ = follow(scroll_, float(line_), dt, 18);
}

void FileView::draw(App& app, Canvas& c) {
    if (out_ <= 0 || all_.empty()) return;
    const Theme& t = app.theme();
    const Rect r{12, 10, c.w() - 24, c.h() - 20};
    std::vector<Hint> hints;
    if (all_.size() > 1) hints.push_back({Act::Left, tr("passar", "next")});
    hints.push_back({Act::Back, tr("fechar", "close")});
    draw_popup(app, c, layer_, r, out_, open_, hints, [&](Canvas& on, const Rect& body) {
        const std::string where = std::to_string(at_ + 1) + "/" + std::to_string(all_.size());
        const int ww = all_.size() > 1 ? Canvas::text_width(where) + 12 : 0;
        on.text(body.x + 12, body.y + 10, ellipsis(file().filename().string(), body.w - 24 - ww, Font::Cased), t.text, Font::Cased);
        if (ww) on.text(body.right() - 12 - Canvas::text_width(where), body.y + 11, where, t.dim);
        const Rect in{body.x + 12, body.y + 28, body.w - 24, body.h - 36};
        if (picture_) {
            const auto image = app.art.image(file(), kScreenPicture);
            if (!image || image->empty()) {
                if (app.art.awaits(file())) draw_loading(app, on, in.cx(), in.cy(), 9);
                else on.text_center(in.cx(), in.cy(), tr("não deu pra abrir essa imagem", "this picture could not be opened"), t.dim);
                return;
            }
            const float k = std::min({float(in.w) / float(image->w), float(in.h) / float(image->h), 4.f});
            const int w = std::max(1, int(float(image->w) * k)), h = std::max(1, int(float(image->h) * k));
            if (small_of_ != image || small_.w != w || small_.h != h) small_of_ = image, small_ = cover_fit(*image, w, h);
            on.fine_clear(image, small_, {in.cx() - w / 2, in.cy() - h / 2, w, h});
            app.spots.turns(on, in);
            return;
        }
        wrap_lines(in.w);
        most_ = std::max(0, int(lines_.size()) - in.h / kLine), line_ = std::min(line_, most_);
        if (text_.empty()) on.text(in.x, in.y, tr("vazio", "empty"), t.dim);
        const Rect was = on.clip();
        on.set_clip(intersect(was, in));
        for (int i = std::max(0, int(scroll_)); i < int(lines_.size()); ++i) {
            const int y = in.y + int(std::lround((float(i) - scroll_) * kLine));
            if (y > in.bottom()) break;
            on.text(in.x, y, lines_[size_t(i)], t.text, Font::Cased);
        }
        on.set_clip(was);
        app.spots.wheel(on, in, Act::Up, Act::Down);
        if (most_) draw_more_beside(app, on, in.right() - 4, body.right(), in, int(scroll_ * kLine), int((float(most_) - scroll_) * kLine));
    });
}

}  // namespace catui
