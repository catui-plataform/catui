#include "ui/game_settings.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "gfx/frame_gen.hpp"
#include "library/emulators.hpp"
#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

const char* const kMonitor[] = {".............", ".###########.", "#############", "##.........##", "##.........##", "##.........##", "##.........##",
                                "##.........##", "#############", ".###########.", ".....###.....", "...#######...", "............."};
const char* const kPad[] = {".............", ".............", ".............", "..#########..", ".###########.", "###.#####.###", "##...###.#.##",
                            "###.#####.###", "#############", "####.....####", ".##.......##.", ".............", "............."};
const char* const kForward[] = {".............", ".............", "##.....##....", "####...####..", "#####..#####.", "######.######", "#############",
                                "######.######", "#####..#####.", "####...####..", "##.....##....", ".............", "............."};
const char* const kGauge[] = {".............", "....#####....", "..##.....##..", ".#.........#.", ".#......##.#.", "#......##...#", "#.....##....#",
                              "#.....##....#", "#...........#", ".#.........#.", ".#.........#.", "..#########..", "............."};
const char* const kPeople[] = {".............", "...###.......", "..#####..##..", "..#####.####.", "..#####.####.", "...###...##..", ".............",
                               "..#####.####.", ".#######.####", "#########.###", "#########.###", "#########.###", "............."};
const char* const kGear[] = {".....###.....", "..#.#####.#..", ".###########.", "..#########..", ".####...####.", "####.....####", "####.....####",
                             "####.....####", ".####...####.", "..#########..", ".###########.", "..#.#####.#..", ".....###....."};
const char* const kFinger[] = {".....##......", "....#..#.....", "....#..#.....", "....#..#.....", "....#..###...", "....#..#..##.", ".##.#..#..#.#",
                               "#..##.......#", "#...#.......#", ".#..........#", "..#.........#", "...#.......#.", "...#########."};
struct TabLook {
    const char *pt, *en;
    const char* const* icon;
    Color color;
};
const TabLook kTabLooks[] = {
    {"toque", "touch", kFinger, rgb(0xec5f9b)},
    {"tela", "screen", kMonitor, rgb(0x3b82f6)},    {"opções", "options", kPad, rgb(0x8b5cf6)}, {"lossless", "lossless", kForward, rgb(0xf59e0b)},
    {"medidor", "stats", kGauge, rgb(0x22a55a)}, {"party", "party", kPeople, rgb(0xec5f9b)}, {"painel", "panel", kGear, rgb(0x14a89a)},
};
constexpr int kWidth = 212;
constexpr float kTall = 0.86f;  // Maximum height, relative to the screen.
constexpr int kMargin = 12, kSide = 10, kTrack = 22, kCell = 18, kHeader = 52, kHelpLine = 9;

float glide(float from, float to, double dt, float speed) { return from + (to - from) * (1 - std::exp(-speed * float(dt))); }

std::string number(int n) { return std::to_string(n); }
std::string percent(float amount) { return number(int(std::lround(amount * 100))); }

// Options of the DS and 3DS cores that place the two screens, listed in the screen tab with our own names.
struct ScreensOption {
    struct Value {
        const char *id, *pt, *en;
    };
    const char *key, *pt, *en, *info_pt, *info_en;
    std::vector<Value> values;
};
const ScreensOption* screens_option(const GameOption& o) {
    static const std::vector<ScreensOption> all = {
        {"melonds_screen_layout1", "formato", "layout", "como as duas telas do ds aparecem", "how the two screens of the ds are placed",
         {{"top-bottom", "uma sobre a outra", "one over the other"},
          {"bottom-top", "a de toque em cima", "touch screen on top"},
          {"left-right", "lado a lado", "side by side"},
          {"right-left", "lado a lado, toque à esquerda", "side by side, touch on the left"},
          {"top", "só a de cima", "top screen only"},
          {"bottom", "só a de toque", "touch screen only"},
          {"largescreen-top", "a de cima maior", "large top screen"},
          {"largescreen-bottom", "a de toque maior", "large touch screen"},
          {"flipped-largescreen-top", "a de cima maior, à direita", "large top screen, on the right"},
          {"flipped-largescreen-bottom", "a de toque maior, à direita", "large touch screen, on the right"},
          {"hybrid-top", "a de cima maior e as duas", "large top screen and both"},
          {"hybrid-bottom", "a de toque maior e as duas", "large touch screen and both"},
          {"flipped-hybrid-top", "as duas e a de cima maior", "both and a large top screen"},
          {"flipped-hybrid-bottom", "as duas e a de toque maior", "both and a large touch screen"},
          {"rotate-left", "deitadas para a esquerda", "turned left"},
          {"rotate-right", "deitadas para a direita", "turned right"},
          {"rotate-180", "de cabeça para baixo", "upside down"}}},
        {"citra_layout_option", "formato", "layout", "como as duas telas do 3ds aparecem", "how the two screens of the 3ds are placed",
         {{"Default Top-Bottom Screen", "uma sobre a outra", "one over the other"},
          {"Single Screen Only", "só a principal", "main screen only"},
          {"Large Screen, Small Screen", "a principal maior", "large main screen"},
          {"Side by Side", "lado a lado", "side by side"}}},
        {"citra_swap_screen", "tela principal", "main screen", "a que fica primeiro, maior ou sozinha", "the one that is first, larger or alone",
         {{"Top", "a de cima", "the top one"}, {"Bottom", "a de toque", "the touch one"}}},
    };
    const auto it = std::find_if(all.begin(), all.end(), [&](const ScreensOption& s) { return o.key == s.key; });
    return it == all.end() ? nullptr : &*it;
}

}  // namespace

GameSettings::Layout GameSettings::layout(const Row& r) const {
    Layout l;
    const int inner = list_w_ - 2 * kPad;
    if (r.kind == Row::Note) return l.name = wrap(r.label, inner, Font::Thin), l.h = 2 * kPad + int(l.name.size()) * kLine - 4, l;
    if (r.kind == Row::Switch) l.control = 22;
    if (r.kind == Row::Slider) l.control = 108;
    if (r.kind == Row::Choice) {
        l.control = std::clamp(Canvas::text_width(r.value) + 2 * kArrow, inner / 3, inner * 3 / 5);
        l.value = wrap(r.value, l.control - 2 * kArrow);
    }
    const int room = inner - l.control - 6;
    l.name = wrap(r.label, room, Font::Thin);
    auto most = [](std::vector<std::string>& lines, int width, Font font) {
        if (lines.size() <= 3) return;
        std::string rest;
        for (size_t i = 2; i < lines.size(); ++i) rest += (rest.empty() ? "" : " ") + lines[i];
        lines.resize(2), lines.push_back(ellipsis(rest, width, font));
    };
    most(l.name, room, Font::Thin), most(l.value, l.control - 2 * kArrow, Font::Small);
    l.h = 2 * kPad + std::max<int>(1, int(std::max(l.name.size(), l.value.size()))) * kLine - 4;
    return l;
}
std::vector<GameSettings::Place> GameSettings::places(const std::vector<Row>& all) const {
    std::vector<Place> out;
    int y = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        const bool header = all[i].kind == Row::Header;
        if (header && i) y += kApart;
        const int h = header ? kHeaderPitch : layout(all[i]).h;
        out.push_back({y, h}), y += h;
    }
    return out;
}

bool GameSettings::blurs(const App& app) const { return app.settings.game_panel.blur; }

void GameSettings::open(App& app) {
    open_ = true, row_ = 0, page_t_ = 0, since_ = 1e9f, scroll_ = 0, focus_ = 0, mark_ = float(tab_);
    if (in_ <= 0) {
        const auto& p = app.settings.game_panel;
        side_ = p.left ? 0.f : 1.f, alpha_ = p.opacity, w_ = 0, h_ = 0;
    }
    move(app, 0, 0);
    app.mixer.sfx("open");
}

GameSettings::Row GameSettings::option_row(App&, const GameOption& o) const {
    int at = 0;
    for (size_t i = 0; i < o.values.size(); ++i)
        if (o.values[i].first == o.value) at = int(i);
    Row r{is_switch(o) ? Row::Switch : Row::Choice, o.label};
    r.info = o.info, r.on = says_yes(o.value);
    r.value = o.values.empty() ? o.value : o.values[size_t(at)].second;
    r.change = [key = o.key, values = o.values, at](App& app, int way) {
        const int n = int(values.size());
        if (n == 0) return;
        if (Screen* game = app.open_game()) game->set_game_option(app, key, values[size_t((at + (way ? way : 1) + n) % n)].first);
    };
    return r;
}

const Emulator* GameSettings::own_emulator(App& app) const {
    const Screen* game = app.open_game();
    const Game* g = game ? game->open_game() : nullptr;
    return g && !g->emulator.empty() ? emulator(g->emulator_id) : nullptr;
}

int GameSettings::first_tab(const App& app) {
    const Screen* game = const_cast<App&>(app).open_game();
    const Game* g = game ? game->open_game() : nullptr;
    return app.input.touch_screen && g && TouchPad::plays(g->system) ? kTouch : kScreen;
}

void GameSettings::touch_rows(App& app, const Game& g, std::vector<Row>& out) const {
    auto change = [](auto set) {
        return [set](App& app, int way) { set(app.settings.touch, way), app.settings.save(); };
    };
    const TouchLook& look = app.settings.touch;
    const bool can = TouchPad::has_body(g.system), body = can && app.settings.console_body(g);
    if (can) {
        Row on{Row::Switch, tr("corpo do console", "console body"), "", body ? tr("a tela vira o console. vale só para este jogo", "the screen becomes the console. for this game alone") : tr("só os botões, sobre o jogo. vale só para este jogo", "the buttons alone, over the game. for this game alone")};
        on.on = body, on.change = [g = &g, body](App& app, int) { app.settings.set_console_body(*g, !body); };
        out.push_back(std::move(on));
    }
    if (body) return;
    Row opacity{Row::Slider, tr("opacidade", "opacity"), number(look.opacity), tr("dos botões, em todos os jogos sem corpo", "of the buttons, in every game without a body")};
    opacity.amount = float(look.opacity - TouchLook::kFaintest) / float(100 - TouchLook::kFaintest);
    opacity.change = change([](TouchLook& l, int way) { l.opacity = std::clamp(l.opacity + way * TouchLook::kStep, TouchLook::kFaintest, 100); });
    Row size{Row::Slider, tr("tamanho", "size"), number(look.size), tr("dos botões, em todos os jogos sem corpo", "of the buttons, in every game without a body")};
    size.amount = float(look.size - TouchLook::kSmallest) / float(TouchLook::kLargest - TouchLook::kSmallest);
    size.change = change([](TouchLook& l, int way) { l.size = std::clamp(l.size + way * TouchLook::kStep, TouchLook::kSmallest, TouchLook::kLargest); });
    out.push_back(std::move(opacity)), out.push_back(std::move(size));
}

void GameSettings::screen_rows(App& app, Screen* game, const Game* g, std::vector<Row>& out) const {
    const bool own = game->own_program();
    const GameShape shape = game->shape();
    const GameView view = app.settings.view(*g, shape);
    const std::vector<FitName>& ways = fit_names();
    int at = 0;
    for (size_t i = 0; i < ways.size(); ++i)
        if (ways[i].fit == view.fit) at = int(i);
    Row fit{Row::Choice, tr("imagem", "picture"), tr(ways[size_t(at)].pt, ways[size_t(at)].en)};
    fit.change = [g, shape, at](App& app, int way) {
        const int n = int(fit_names().size());
        GameView v = app.settings.view(*g, shape);
        v.fit = fit_names()[size_t((at + (way ? way : 1) + n) % n)].fit;
        app.settings.set_view(*g, v);
    };
    fit.info = tr("a imagem inteira, ou esticada até encher a tela", "the whole picture, or stretched to fill the screen");
    if (!game->in_body()) out.push_back(std::move(fit));
    if (!game->in_body() && view.fit == Fit::Adjust && !own) {
        Row size{Row::Slider, tr("tamanho", "size"), std::to_string(view.size)};
        size.amount = float(view.size - kFitSizes.least) / float(kFitSizes.most - kFitSizes.least);
        size.change = [g, shape](App& app, int way) {
            if (!way) return;
            GameView v = app.settings.view(*g, shape);
            v.size += kFitSizes.step * way;
            app.settings.set_view(*g, v);
        };
        size.info = tr("quanto da tela o jogo ocupa. em 100 ele vai até a borda", "how much of the screen the game takes. at 100 it reaches the edge");
        out.push_back(std::move(size));
    }
    if (own) {  // CATui draws the cursor of the game, so it can always be hidden.
        Row mouse{Row::Switch, tr("ocultar o mouse", "hide the mouse")};
        mouse.info = tr("a seta nunca aparece sobre este jogo", "the pointer is never seen over this game");
        mouse.on = app.settings.hides_mouse(*g);
        mouse.change = [g](App& app, int) { app.settings.set_hide_mouse(*g, !app.settings.hides_mouse(*g)); };
        out.push_back(std::move(mouse));
    }
    if (const GameOptions* options = game->game_options()) {
        bool any = false;
        for (GameOption o : options->all) {
            const ScreensOption* const s = o.shown ? screens_option(o) : nullptr;
            if (!s) continue;
            if (!std::exchange(any, true)) out.push_back({Row::Header, tr("telas", "screens")});
            o.label = tr(s->pt, s->en), o.info = tr(s->info_pt, s->info_en);
            for (auto& [id, name] : o.values)
                for (const ScreensOption::Value& v : s->values)
                    if (id == v.id) name = tr(v.pt, v.en);
            out.push_back(option_row(app, o));
        }
    }
    out.push_back({Row::Header, tr("filtro", "filter")});
    const GameFilter worn = app.settings.filter(*g);
    const std::vector<ScreenFilter>& all = screen_filters();
    int wears = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].id == worn.id) wears = int(i) + 1;
    Row filter{Row::Choice, tr("efeito", "effect"),
                    wears ? tr(all[size_t(wears - 1)].pt.c_str(), all[size_t(wears - 1)].en.c_str()) : tr("nenhum", "none")};
    filter.change = [g, wears](App& app, int way) {
        const std::vector<ScreenFilter>& all = screen_filters();
        const int n = int(all.size()) + 1, to = (wears + (way ? way : 1) + n) % n;
        GameFilter f = app.settings.filter(*g);
        f.id = to ? all[size_t(to - 1)].id : "";
        app.settings.set_filter(*g, f);
    };
    filter.info = tr("um efeito sobre a imagem. o fsr deixa a imagem maior e nítida", "an effect over the picture. fsr makes it larger and sharp");
    out.push_back(std::move(filter));
    if (wears) {
        Row strength{Row::Slider, tr("intensidade", "strength"), std::to_string(int(std::lround(worn.strength * 100)))};
        strength.amount = worn.strength;
        strength.change = [g](App& app, int way) {
            if (!way) return;
            GameFilter f = app.settings.filter(*g);
            f.strength = std::clamp(std::round((f.strength + 0.1f * float(way)) * 10) / 10, 0.1f, 1.f);
            app.settings.set_filter(*g, f);
        };
        strength.info = tr("o quanto do filtro aparece", "how much of the filter is seen");
        out.push_back(std::move(strength));
    }
}

void GameSettings::runner_rows(App& app, Screen* game, const Game* g, std::vector<Row>& out) const {
    GameOptions declared;
    const Emulator* e = own_emulator(app);
    if (e) {
        declared = emulator_options(*e);
        for (GameOption& o : declared.all) o.value = app.settings.option(*g, e->id, o);
    } else if (const GameOptions* options = game->game_options()) declared = *options;
    auto groups = by_group(declared);
    std::stable_partition(groups.begin(), groups.end(), [](const auto& group) { return !group.second.empty() && group.second.front()->group == "video"; });
    for (const auto& [name, in] : groups) {
        bool any = false;
        for (const GameOption* o : in) {
            if (!o->shown || o->group == kLosslessGroup || screens_option(*o)) continue;
            if (!any) out.push_back({Row::Header, !name.empty() && name != "?" ? name : groups.size() < 2 ? tr("opções", "options") : name.empty() ? tr("gerais", "general") : tr("outras", "others")});
            any = true;
            Row r = option_row(app, *o);
            if (e) {
                int at = 0;
                for (size_t i = 0; i < o->values.size(); ++i)
                    if (o->values[i].first == o->value) at = int(i);
                r.change = [g, id = std::string(e->id), o = *o, at](App& app, int way) {
                    const int n = int(o.values.size());
                    if (n) app.settings.choose_option(*g, id, o, o.values[size_t((at + (way ? way : 1) + n) % n)].first);
                };
            }
            out.push_back(std::move(r));
        }
    }
    if (out.empty()) out.push_back({Row::Note, tr("o que roda este jogo não tem opções", "what runs this game has no options")});
}

void GameSettings::lossless_rows(App& app, Screen* game, const Game& g, std::vector<Row>& out) const {
    if (app.lossless_dll.empty())
        return out.push_back({Row::Note, launcher::kBuilt ? tr("escolha a sua Lossless.dll em ajustes, sistema, integrações", "choose your Lossless.dll in settings, system, integrations")
                                                          : tr("precisa do lossless scaling da steam. se já tem, escolha a dll em ajustes, sistema, integrações",
                                            "needs lossless scaling of steam. if you have it, choose its dll in settings, system, integrations")});
    if (!lossless_has_shaders(app.lossless_dll))
        return out.push_back({Row::Note, launcher::kBuilt ? tr("essa Lossless.dll não tem os shaders que o catui usa", "that Lossless.dll has no shaders catui can use")
                                                          : tr("esta versão não tem os shaders do vulkan. na steam: lossless scaling, propriedades, betas, lsfg-vk",
                                            "this version has no shaders for vulkan. on steam: lossless scaling, properties, betas, lsfg-vk")});
    FrameGenLook now = app.settings.lossless(g);
    now.dll = app.lossless_dll;
    // A core that generates the frames itself has the same rows, with only the values it knows.
    const GameOptions* const options = game->game_options();
    const bool core = core_generates(options, now);
    auto change = [one = &g](auto set) {
        return [one, set](App& app, int way) {
            FrameGenLook look = app.settings.lossless(*one);
            set(look, way ? way : 1);
            app.settings.set_lossless(*one, look);
        };
    };
    Row on{Row::Switch, tr("gerar quadros", "frame generation")};
    on.on = now.on, on.change = change([](FrameGenLook& l, int) { l.on = !l.on; });
    on.info = tr("mais quadros entre os do jogo: ele parece mais fluido", "more frames between those of the game: it looks smoother");
    out.push_back(std::move(on));
    if (!now.on) return;
    out.push_back({Row::Header, tr("quantos", "how many")});
    Row mode{Row::Choice, tr("modo", "mode"), now.adaptive ? tr("adaptativo", "adaptive") : tr("fixo", "fixed")};
    mode.change = change([](FrameGenLook& l, int) { l.adaptive = !l.adaptive; });
    mode.info = tr("fixo: sempre a mesma conta. adaptativo: os que faltam para o fps desejado", "fixed: always as many. adaptive: those missing for the target fps");
    out.push_back(std::move(mode));
    const int hz = int(std::lround(app.refresh));
    const std::string top = tr("sua tela mostra até ", "your screen shows up to ") + number(hz);
    if (now.adaptive) {
        std::vector<int> targets{0, 48, 60, 72, 90, 120, 144, 165, 180, 240};
        int wanted = now.target;
        if (const GameOption* const o = core ? lossless_option(options, "_frame_gen_target") : nullptr) {
            targets = {0};
            for (const auto& [value, _] : o->values)
                if (const int fps = option_number(value)) targets.push_back(fps);
            for (const auto& [key, value] : core_lossless(*options, now, app.refresh))
                if (wanted && key == o->key) wanted = option_number(value);
        }
        Row target{Row::Choice, tr("fps desejado", "target fps"), wanted ? std::to_string(wanted) : tr("o da tela, ", "the screen's, ") + std::to_string(hz)};
        target.change = change([targets, wanted](FrameGenLook& l, int way) {
            const auto it = std::find(targets.begin(), targets.end(), wanted);
            const int n = int(targets.size()), at = it == targets.end() ? 0 : int(it - targets.begin());
            l.target = targets[size_t((at + way + n) % n)];
        });
        target.info = top + tr(" por segundo", " a second");
        out.push_back(std::move(target));
    } else {
        int most = FrameGenLook::kMost;
        if (core) {
            most = 2;
            for (const auto& [value, _] : lossless_option(options, "_frame_gen")->values) most = std::max(most, option_number(value));
        }
        const int shown = std::min(now.multiplier, most);
        Row times{Row::Choice, tr("multiplicador", "multiplier"), std::to_string(shown) + "x"};
        times.change = change([most, shown](FrameGenLook& l, int way) { l.multiplier = 2 + (shown - 2 + way + most - 1) % (most - 1); });
        times.info = top + tr(": com ", ": with ") + number(shown) + tr("x, o ideal é o jogo a ", "x, best with the game at ") + number(hz / shown);
        out.push_back(std::move(times));
    }
    out.push_back({Row::Header, tr("qualidade", "quality")});
    const int model = lossless_model(app.lossless_dll, now.model);
    Row which{Row::Choice, tr("modelo", "model"), model == 4 ? "lsfg 4" : "lsfg 3.1"};
    which.change = change([model](FrameGenLook& l, int) { l.model = model == 4 ? 3 : 4; });
    which.info = lossless_option(options, "_frame_gen") ? tr("o 4 é melhor em movimento rápido, mas pesa bem mais: aqui o 3.1 é feito dentro do core", "4 is better in fast movement, but much heavier: here 3.1 is made inside the core")
                        : tr("o 4 é melhor em movimento rápido; o 3.1 é mais leve", "4 is better in fast movement; 3.1 is lighter");
    if (lossless_has(app.lossless_dll, 3) && lossless_has(app.lossless_dll, 4)) out.push_back(std::move(which));
    Row flow{Row::Slider, tr("escala do fluxo", "flow scale"), std::to_string(now.flow)};
    flow.amount = float(now.flow - FrameGenLook::kFlowLeast) / float(100 - FrameGenLook::kFlowLeast);
    flow.change = change([](FrameGenLook& l, int way) { l.flow = std::clamp(l.flow + FrameGenLook::kFlowStep * way, FrameGenLook::kFlowLeast, 100); });
    flow.info = tr("o tamanho em que o movimento é procurado: menor é mais leve", "the size the movement is looked for at: smaller is lighter");
    out.push_back(std::move(flow));
    Row light{Row::Switch, tr("modo desempenho", "performance mode")};
    light.on = now.performance, light.change = change([](FrameGenLook& l, int) { l.performance = !l.performance; });
    light.info = model == 4 ? tr("mais leve: usa metade da escala do fluxo", "lighter: it uses half the flow scale") : tr("mais leve, com um pouco menos de qualidade", "lighter, with a little less quality");
    // LSFG 3.1 is always the lighter one in the cores.
    if (!core) out.push_back(std::move(light));
    if (core)
        for (const GameOption& o : options->all) {
            const auto ours = core_lossless(*options, now, app.refresh);
            if (o.group == kLosslessGroup && o.shown && std::none_of(ours.begin(), ours.end(), [&](const auto& one) { return one.first == o.key; })) out.push_back(option_row(app, o));
        }
#ifndef _WIN32  // Held by DXVK and VKD3D (seamless_linux.cpp), which only Proton has.
    if (g.system && std::string_view(g.system->id) == "windows") {
        static const std::vector<int> limits{0, 24, 30, 36, 40, 45, 48, 60, 72, 80};
        Row limit{Row::Choice, tr("limite do jogo", "limit of the game"), now.limit ? std::to_string(now.limit) + " fps" : std::string(tr("nenhum", "none"))};
        limit.change = change([](FrameGenLook& l, int way) {
            const auto it = std::find(limits.begin(), limits.end(), l.limit);
            const int n = int(limits.size()), at = it == limits.end() ? 0 : int(it - limits.begin());
            l.limit = limits[size_t((at + way + n) % n)];
        });
        limit.info = tr("segura o fps do próprio jogo. vale ao reabrir", "holds the fps of the game itself. applies when it opens again");
        out.push_back(std::move(limit));
    }
#endif
    if (app.frame_gen.kind == FrameGenState::Enough)
        out.push_back({Row::Note, tr("o jogo já tem os ", "the game already has the ") + number(hz) + tr(" fps da sua tela: não falta nenhum quadro", " fps of your screen: no frame is missing")});
    if (app.frame_gen.kind == FrameGenState::Failed) out.push_back({Row::Note, app.frame_gen.error});
}

void GameSettings::stats_rows(App& app, std::vector<Row>& out) const {
    const Stats& stats = app.settings.stats;
    auto change = [](auto set) {
        return [set](App& app, int way) { set(app.settings.stats, way ? way : 1), app.settings.save(); };
    };
    Row on{Row::Switch, tr("mostrar", "show"), "", tr("fps, gpu, cpu e memória sobre o jogo", "fps, gpu, cpu and memory over the game")};
    on.on = stats.on, on.change = change([](Stats& s, int) { s.on = !s.on; });
    out.push_back(std::move(on));
    out.push_back({Row::Header, tr("aparência", "looks")});
    Row place{Row::Choice, tr("posição", "position"), stats_place_name(stats.place), tr("o lugar da tela", "the place of the screen")};
    place.change = change([](Stats& s, int way) { s.place = (s.place + way + Stats::kPlaces) % Stats::kPlaces; });
    Row shape{Row::Choice, tr("formato", "shape"), stats.bar ? tr("barra", "bar") : tr("painel", "panel"), tr("um painel, ou uma barra fina", "a panel, or a thin bar")};
    shape.change = change([](Stats& s, int) { s.bar = !s.bar; });
    Row level{Row::Choice, tr("detalhe", "detail"), stats_level_name(stats.level()), tr("um a um, em ajustes, interface", "one by one, in settings, interface")};
    level.change = change([](Stats& s, int way) {
        const int now = s.level(), n = Stats::kLevels;
        s.shown = Stats::level(now == n ? (way < 0 ? n - 1 : 0) : (now + way + n) % n);
    });
    Row back{Row::Slider, tr("fundo", "background"), percent(stats.back), tr("em 0, só as letras e uma sombra", "at 0, the letters and a shade alone")};
    back.amount = stats.back, back.change = change([](Stats& s, int way) { s.back = std::clamp(std::round(s.back * 10 + float(way)) / 10, 0.f, 1.f); });
    for (Row* r : {&place, &shape, &level, &back}) out.push_back(std::move(*r));
}

void GameSettings::party_rows(App& app, std::vector<Row>& out) const {
    const PartyLook& look = app.settings.party_look;
    auto change = [](auto set) {
        return [set](App& app, int way) { set(app.settings.party_look, way ? way : 1), app.settings.save(); };
    };
    if (app.party_grid.on(app)) {
        Row grid{Row::Choice, "grid", look.equal ? tr("iguais", "equal") : tr("minha maior", "mine larger"), look.equal ? tr("todas as telas do mesmo tamanho", "every screen of the same size") : tr("a sua tela em destaque, as outras ao lado", "your screen larger, the others beside it")};
        grid.change = change([](PartyLook& l, int) { l.equal = !l.equal; });
        out.push_back(std::move(grid));
    }
    Row on{Row::Switch, tr("mostrar", "show"), "", app.in_party() ? tr("quem está na party, sobre o jogo", "who is in the party, over the game") : tr("quem está na party, sobre o jogo. você não está em uma agora", "who is in the party, over the game. you are not in one now")};
    on.on = look.on, on.change = change([](PartyLook& l, int) { l.on = !l.on; });
    out.push_back(std::move(on));
    if (!look.on) return;
    out.push_back({Row::Header, tr("aparência", "looks")});
    Row place{Row::Choice, tr("posição", "position"), stats_place_name(look.place), tr("o lado da tela", "the side of the screen")};
    place.change = change([](PartyLook& l, int way) { l.place = next_side(l.place, way); });
    Row signal{Row::Switch, tr("conexão", "connection"), "", tr("o sinal de cada um no jogo da party. com o mouse na foto, o ping", "the signal of each one in the game of the party. with the mouse on the photo, the ping")};
    signal.on = look.signal, signal.change = change([](PartyLook& l, int) { l.signal = !l.signal; });
    for (Row* r : {&place, &signal}) out.push_back(std::move(*r));
    out.push_back({Row::Header, tr("conversa", "chat")});
    Row balloons{Row::Switch, tr("balões", "balloons"), "", tr("o que falam na party sai da foto de quem falou", "what is said in the party comes out of the photo of who said it")};
    balloons.on = look.balloons, balloons.change = change([](PartyLook& l, int) { l.balloons = !l.balloons; });
    out.push_back(std::move(balloons));
    const std::vector<int> keys = chat_keys(app);
    if (keys.empty()) return out.push_back({Row::Note, tr("neste jogo o teclado é todo dele: pra falar, abra a dock", "this game takes the whole keyboard: to talk, open the dock")});
    const int now = chat_key(app);
    Row key{Row::Choice, tr("tecla pra falar", "key to talk"), Input::key_prompt(now).substr(4), tr("escreve pra party sem sair do jogo. só as teclas que o jogo não usa", "writes to the party without leaving the game. only the keys the game does not use")};
    key.change = change([keys, now](PartyLook& l, int way) {
        const int n = int(keys.size()), at = int(std::find(keys.begin(), keys.end(), now) - keys.begin());
        l.key = keys[size_t((at + way + n) % n)];
    });
    out.push_back(std::move(key));
}

void GameSettings::panel_rows(App& app, std::vector<Row>& out) const {
auto& p = app.settings.game_panel;
Row side{Row::Choice, tr("lado", "side"),
              p.left ? tr("esquerda", "left") : tr("direita", "right")};
side.change = [](App& app, int) { app.settings.game_panel.left = !app.settings.game_panel.left, app.settings.save(); };
Row seen{Row::Slider, tr("opacidade", "opacity"),
              std::to_string(int(std::lround(p.opacity * 100)))};
seen.amount = (p.opacity - 0.4f) / 0.6f;
seen.change = [](App& app, int way) {
    if (!way) return;
    float& o = app.settings.game_panel.opacity;
    o = std::clamp(std::round((o + 0.1f * float(way)) * 10) / 10, 0.4f, 1.f);
    app.settings.save();
};
Row blur{Row::Switch, tr("desfoque atrás", "blur behind")};
blur.on = p.blur;
blur.change = [](App& app, int) { app.settings.game_panel.blur = !app.settings.game_panel.blur, app.settings.save(); };
    side.info = tr("de que lado este painel abre", "the side this panel opens at"), seen.info = tr("o quanto ele cobre o jogo", "how much of the game it covers");
    blur.info = tr("o que está atrás fica fora de foco", "what is behind goes out of focus");
    for (Row* r : {&side, &seen, &blur}) out.push_back(std::move(*r));
}

std::vector<GameSettings::Row> GameSettings::rows(App& app) const {
    std::vector<Row> out;
    Screen* game = app.open_game();
    const Game* g = game ? game->open_game() : nullptr;
    if (!g) return out;
    switch (tab_) {
        case kTouch: touch_rows(app, *g, out); break;
        case kScreen: screen_rows(app, game, g, out); break;
        case kRunner: runner_rows(app, game, g, out); break;
        case kLossless: lossless_rows(app, game, *g, out); break;
        case kStats: stats_rows(app, out); break;
        case kParty: party_rows(app, out); break;
        default: panel_rows(app, out); break;
    }
    return out;
}

void GameSettings::defaults(App& app) {
    Screen* game = app.open_game();
    const Game* g = game ? game->open_game() : nullptr;
    if (!g) return;
    if (tab_ == kScreen) {
        app.settings.set_view(*g, std::nullopt), app.settings.set_hide_mouse(*g, false), app.settings.set_filter(*g, {});
        if (const GameOptions* options = game->game_options()) {
            const std::vector<GameOption> all = options->all;
            for (const GameOption& o : all)
                if (screens_option(o)) game->set_game_option(app, o.key, app.settings.option(g->core_id, o));
        }
    }
    if (tab_ == kTouch) app.settings.set_console_body(*g, app.settings.touch.body), app.settings.touch = {TouchLook::Show::Auto, app.settings.touch.body}, app.settings.save();
    if (tab_ == kRunner) {
        if (const Emulator* e = own_emulator(app))
            for (const GameOption& o : emulator_options(*e).all) app.settings.choose_option(*g, e->id, o, app.settings.option(e->id, o));
        else if (const GameOptions* options = game->game_options()) {
            // Changing an option may show or hide others.
            const std::vector<GameOption> all = options->all;
            for (const GameOption& o : all)
                if (o.group != kLosslessGroup && !screens_option(o)) game->set_game_option(app, o.key, app.settings.option(g->core_id, o));
        }
    }
    if (tab_ == kLossless) {
        app.settings.set_lossless(*g, {});
        if (const GameOptions* options = game->game_options()) {
            const std::vector<GameOption> all = options->all;
            for (const GameOption& o : all)
                if (o.group == kLosslessGroup) game->set_game_option(app, o.key, app.settings.option(g->core_id, o));
        }
    }
    if (tab_ == kStats) app.settings.stats = Stats{app.settings.stats.on}, app.settings.save();
    if (tab_ == kParty) app.settings.party_look = {}, app.settings.save();
    if (tab_ == kPanel) app.settings.game_panel = {}, app.settings.save();
    since_ = 0, way_ = 0;
    move(app, 0, 0);
    app.mixer.sfx("ok");
}

void GameSettings::move(App& app, int way, int count) {
    const std::vector<Row> list = rows(app);
    const int n = int(list.size());
    if (std::none_of(list.begin(), list.end(), [](const Row& r) { return r.chosen(); })) return void(row_ = 0);
    row_ = std::clamp(row_, 0, n - 1);
    for (int step = 0; step < count; ++step)
        do row_ = (row_ + way + n) % n;
        while (!list[size_t(row_)].chosen());
    while (!list[size_t(row_)].chosen()) row_ = (row_ + 1) % n;
}

void GameSettings::turn(App& app, int way) {
    const int first = first_tab(app), n = kTabs - first;
    tab_ = first + (tab_ - first + way + n) % n, row_ = 0, page_t_ = 0, scroll_ = 0;
    move(app, 0, 0);
    app.mixer.sfx("page");
}

void GameSettings::act(App& app, Act a) {
    std::vector<Row> list = rows(app);
    Row* row = row_ < int(list.size()) ? &list[size_t(row_)] : nullptr;
    switch (a) {
        case Act::Back:
        case Act::Menu: open_ = false, app.mixer.sfx("back"); break;
        case Act::Up:
        case Act::Down: move(app, a == Act::Up ? -1 : 1, 1), app.mixer.sfx("nav"); break;
        case Act::PrevPage:
        case Act::NextPage: turn(app, a == Act::PrevPage ? -1 : 1); break;
        case Act::Edit: defaults(app); break;
        case Act::Left:
        case Act::Right:
        case Act::Ok: {
            if (!row || !row->change) return app.mixer.sfx("back");
            const int way = a == Act::Left ? -1 : a == Act::Right ? 1 : 0;
            if (row->kind == Row::Slider && !way) break;
            row->change(app, way);
            since_ = 0, way_ = way ? way : 1;
            app.mixer.sfx("nav");
            break;
        }
        default: break;
    }
}

void GameSettings::update(App& app, double dt) {
    in_ = std::clamp(in_ + float(dt) / (open_ ? 0.32f : -0.2f), 0.f, 1.f);
    if (!is_seen()) return;
    page_t_ += float(dt), since_ += float(dt);
    const auto& p = app.settings.game_panel;
    const int cw = app.canvas.w(), ch = app.canvas.h();
    const float w = float(std::min(kWidth, cw - 2 * kMargin)), most_h = float(ch - 2 * kMargin) * kTall;
    w_ = w_ <= 0 ? w : follow(w_, w, dt, 14), list_w_ = int(std::lround(w_)) - 2 * kSide;
    side_ = glide(side_, p.left ? 0.f : 1.f, dt, 11);
    alpha_ = glide(alpha_, p.opacity, dt, 14);
    mark_ = glide(mark_, float(tab_), dt, 18);
    const std::vector<Row> list = rows(app);
    const std::vector<Place> at = places(list);
    if (at.empty()) return;
    const int total = at.back().y + at.back().h;
    const float h = std::min(most_h, float(kHeader + total + 9 + help_height(app) + hints_height(app) + 2));
    h_ = h_ <= 0 ? h : follow(h_, h, dt, 14);
    const Place on = at[size_t(std::clamp(row_, 0, int(at.size()) - 1))];
    focus_ = glide(focus_, float(on.y), dt, 20), focus_h_ = glide(focus_h_, float(on.h), dt, 20);
    const int first = int(std::find_if(list.begin(), list.end(), [](const Row& r) { return r.chosen(); }) - list.begin());
    const float most = float(std::max(0, total - list_h_));
    const float want = app.spots.leads() ? std::clamp(std::clamp(scroll_, float(on.y + on.h - list_h_), float(on.y)), 0.f, most)
                       : row_ <= first   ? 0.f : std::clamp(float(on.y) - float(list_h_ - on.h) / 2, 0.f, most);
    // The height is unknown until it has been drawn once.
    if (list_h_ > 0) scroll_ = glide(scroll_, roll_.to(row_ + 100 * tab_, want), dt, 14);
}

bool GameSettings::later(App& app) const { return tab_ == kRunner && own_emulator(app); }
int GameSettings::help_height(App& app) const { return kHelpLine * (later(app) ? 3 : 2) + 7; }

void GameSettings::draw_tabs(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int left = key_width(app, Act::PrevPage), right = key_width(app, Act::NextPage);
    draw_key(app, c, Act::PrevPage, r.x, r.y + (r.h - 13) / 2);
    draw_key(app, c, Act::NextPage, r.right() - right, r.y + (r.h - 13) / 2);
    const Rect track{r.x + left + 5, r.y, r.w - left - right - 10, r.h};
    c.fill_round(track, see_through(app.settings.dark ? brand::black : t.text, app.settings.dark ? 0.32f : 0.08f), app.look.key() + 2);
    const int first = first_tab(app), tabs = kTabs - first;
    const int small = std::min(kCell, (track.w - 4) / (tabs + 2)), wide = track.w - 4 - small * (tabs - 1);
    float x = float(track.x + 2);
    for (int i = first; i < kTabs; ++i) {
        const float much = std::clamp(1 - std::fabs(mark_ - float(i)), 0.f, 1.f);
        const float w = float(small) + float(wide - small) * much;
        const Rect cell{int(std::lround(x)), track.y + 2, int(std::lround(x + w)) - int(std::lround(x)), track.h - 4};
        const TabLook& look = kTabLooks[i];
        const bool under = i != tab_ && app.spots.add(c, cell, nullptr, [this, i](App& app) { turn(app, i - tab_); });
        if (much > 0.02f) {
            c.fill_round(cell, see_through(mix(look.color, brand::cream, 0.25f), much), app.look.key());
            c.fill_round(cell.grown(-1), see_through(look.color, much), std::max(0, app.look.key() - 1));
        }
        const std::string name = tr(look.pt, look.en);
        const int tw = Canvas::text_width(name), all = 18 + tw;
        const bool named = much > 0.6f && all <= wide - 4;
        const int at = named ? cell.cx() - all / 2 : cell.cx() - 6;
        c.mask(look.icon, 13, at, cell.y + (cell.h - 13) / 2, mix(under ? t.text : t.dim, rgb(0xffffff), much));
        if (named) c.text(at + 18, cell.y + (cell.h - 5) / 2, name, see_through(rgb(0xffffff), (much - 0.6f) / 0.4f));
        x += w;
    }
}

void GameSettings::draw_row(App& app, Canvas& c, const Row& row, const Rect& at, bool on) const {
    const Theme& t = app.theme();
    const Layout l = layout(row);
    const Color ink = row.kind == Row::Note ? t.dim : t.text;
    for (size_t k = 0; k < l.name.size(); ++k) c.text(at.x + kPad, at.y + kPad + int(k) * kLine, l.name[k], ink, Font::Thin);
    const int edge = at.right() - kPad, mid = at.y + l.h / 2;
    switch (row.kind) {
        case Row::Choice: {
            const float change = on ? ease_out(std::min(1.f, since_ / 0.16f)) : 1;
            const int slide = int(std::lround((1 - change) * 6 * float(way_)));
            for (size_t k = 0; k < l.value.size(); ++k)
                c.text(edge - kArrow - Canvas::text_width(l.value[k]) + slide, at.y + kPad + int(k) * kLine, l.value[k], on ? app.look.accent : t.dim);
            if (on) {
                const bool lit = since_ < 0.14f;
                app.spots.button(c, {edge - l.control - 5, at.y, 14, at.h}, Act::Left), app.spots.button(c, {edge - 9, at.y, 9 + kPad, at.h}, Act::Right);
                c.text(edge - l.control, mid - 2, "<", lit && way_ < 0 ? app.look.accent : t.text);
                c.text(edge - 4, mid - 2, ">", lit && way_ > 0 ? app.look.accent : t.text);
            }
            break;
        }
        case Row::Switch: draw_switch(app, c, edge, mid, row.on, on ? since_ : 1e9f); break;
        case Row::Slider: draw_slider(app, c, edge, mid, row.amount, row.value); break;
        default: break;
    }
}

void GameSettings::draw(App& app, Canvas& c) {
    if (in_ <= 0) return;
    const Theme& t = app.theme();
    const int w = int(std::lround(w_)), h = int(std::lround(h_));
    if (w <= 0 || h <= 0) return;
    const float away = open_ ? 1 - ease_back(in_, app.look.bounce) : (1 - in_) * (1 - in_);
    const int left = kMargin, right = c.w() - w - kMargin, at_x = left + int(std::lround(float(right - left) * side_));
    const int out = int(std::lround(away * float(w + kMargin + 8))) * (side_ < 0.5f ? -1 : 1);
    const Rect r{at_x + out, (c.h() - int(float(c.h() - 2 * kMargin) * kTall)) / 2, w, h};
    const float alpha = alpha_ * std::min(1.f, in_ / 0.35f);
    // Keep what's behind the panel to blend it later. Only its area, copying the whole canvas would
    // be slow.
    const Rect seen = intersect(r, c.bounds());
    Image under;
    if (alpha < 0.995f && seen.w > 0 && seen.h > 0) {
        under = Image(seen.w, seen.h);
        for (int y = 0; y < seen.h; ++y)
            for (int x = 0; x < seen.w; ++x) under.at(x, y) = c.image().at(seen.x + x, seen.y + y);
    }
    if (open_) app.spots.over(c, r), app.spots.turns(c, r);
    const size_t spots = app.spots.count();
    draw_panel(app, c, r, true);

    const Screen* game = app.open_game();
    const Game* g = game ? game->open_game() : nullptr;
    const int inner = r.w - 2 * kSide;
    int room = inner;
    if (g && g->system) {
        const int tag = tag_width(g->system->tag);
        draw_tag(c, r.right() - kSide - tag, r.y + 10, g->system->tag, rgb(g->system->color)), room -= tag + 8;
    }
    const std::string name = g ? g->name : "";
    const bool big = Canvas::text_width(name, Font::Big) <= room;
    if (big) c.text(r.x + kSide, r.y + 9, name, t.text, Font::Big);
    else draw_fitted(app, c, r.x + kSide, r.y + 12, room, name, t.text, page_t_);
    draw_tabs(app, c, {r.x + kSide, r.y + 25, inner, kTrack});

    const std::vector<Row> all = rows(app);
    const std::vector<Place> at = places(all);
    const std::vector<Hint> hints{{Act::Edit, tr("padrões", "defaults")}, {Act::Back, tr("voltar", "back")}};
    const int hh = hints_height(app), foot = r.bottom() - hh - 2, help = help_height(app);
    const Rect list{r.x + kSide, r.y + kHeader, inner, foot - help - 9 - (r.y + kHeader)};
    list_h_ = list.h, list_w_ = list.w;
    if (open_) roll_.area(app, c, list.grown(3), 1, float((at.empty() ? 0 : at.back().y + at.back().h) - list.h), scroll_);
    melt_.keep(c, list.grown(3));
    const Rect was = c.clip();
    c.set_clip(intersect(list.grown(3), was));
    const int moved = int(std::lround(scroll_)), radius = app.look.key() + 1;
    const float own = page_t_ >= 0.24f ? 1 : ease_out(page_t_ / 0.24f);
    const int top = list.y - moved + int(std::lround((1 - own) * 8));
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].kind == Row::Header) {
            c.text(list.x + 2, top + at[i].y + kHeaderPitch - 9, ellipsis(all[i].label, list.w - 4), app.look.accent);
            continue;
        }
        if (i == 0 || all[i - 1].kind == Row::Header) {
            size_t last = i;
            while (last + 1 < all.size() && all[last + 1].kind != Row::Header) ++last;
            c.fill_round({list.x, top + at[i].y, list.w, at[last].y + at[last].h - at[i].y},
                         see_through(app.settings.dark ? brand::black : rgb(0xffffff), app.settings.dark ? 0.28f : 0.4f), radius);
        } else c.fill({list.x + kPad, top + at[i].y, list.w - 2 * kPad, 1}, see_through(t.text, 0.07f));
        const Rect place{list.x, top + at[i].y, list.w, at[i].h};
        if (all[i].chosen()) app.spots.pick(c, place, row_, int(i));
        if (place.bottom() >= list.y - 4 && place.y <= list.bottom() + 4) draw_row(app, c, all[i], place, int(i) == row_);
    }
    const Row* row = row_ < int(all.size()) && all[size_t(row_)].chosen() ? &all[size_t(row_)] : nullptr;
    if (row) draw_focus(app, c, {list.x, list.y + int(std::lround(focus_ - scroll_)), list.w, int(std::lround(focus_h_))}, radius);
    c.set_clip(was);
    const int total = at.empty() ? 0 : at.back().y + at.back().h;
    melt_.draw(c, moved, total - list.h - moved);

    int y = foot - help + 1;
    c.fill({r.x + kSide, y - 4, inner, 1}, see_through(t.text, 0.1f));
    if (row) {
        std::vector<std::string> lines = wrap(row->info, inner - 4, Font::Thin);
        if (lines.size() > 2) lines.resize(2);
        for (const std::string& line : lines) c.text(r.x + kSide + 2, y + 1, line, t.dim, Font::Thin), y += kHelpLine;
        if (later(app)) c.text(r.x + kSide + 2, y + 1, tr("vale ao reiniciar o jogo", "applies when the game restarts"), brand::orange, Font::Thin);
    }
    c.fill({r.x + kSide, foot - 1, inner, 1}, see_through(t.text, 0.1f));
    draw_hint_row(app, c, hints, r.cx() - (hints_width(app, hints) - 16) / 2 - 8, foot, hh);

    if (!open_) app.spots.drop(spots);
    if (!under.empty()) c.blend(under, seen.x, seen.y, 1 - alpha);
}

}  // namespace catui
