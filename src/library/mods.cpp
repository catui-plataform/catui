#include "library/mods.hpp"

#include <algorithm>
#include <cctype>

#include "core/json.hpp"
#include "core/profiles.hpp"

namespace catui {
namespace {

const char* folder_name(Mod kind) { return kind == Mod::Buttons ? "inputs" : "sounds"; }

std::vector<std::string> kinds_of(Mod kind) {
    if (kind == Mod::Buttons) return {".png", ".jpg", ".jpeg", ".bmp"};
    return {".wav", ".ogg", ".mp3"};
}

std::string small(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// Imports a pack. Arguments: kind, source (zip or folder), destination and name. Exit codes: 0
// done, 2 can't be read, 4 nothing recognized. If several files match, prefers plain over outlined,
// light over dark, bigger ones and newer consoles. Packs made for CATui (pack.json) are copied as
// they are. Names from the package are never used as paths.
constexpr const char* kBring = R"PY(
import json, os, re, shutil, sys, zipfile
kind, source, to, title = sys.argv[1:5]
ENDS = (".png", ".jpg", ".jpeg", ".bmp") if kind == "inputs" else (".wav", ".ogg", ".mp3")
LARGEST = (8 if kind == "inputs" else 64) << 20
files = {}  # path: (size, reader)
try:
    if zipfile.is_zipfile(source):
        z = zipfile.ZipFile(source)
        for i in z.infolist():
            if not i.is_dir() and "__MACOSX" not in i.filename: files[i.filename.replace('\\', '/')] = (i.file_size, i)
        def read(p):
            with z.open(files[p][1]) as f: return f.read()
    elif os.path.isdir(source):
        for base, folders, names in os.walk(source):
            folders[:] = [f for f in folders if not f.startswith(".")]
            for n in names:
                p = os.path.join(base, n)
                files[os.path.relpath(p, source).replace(os.sep, "/")] = (os.path.getsize(p), p)
            if len(files) > 20000: sys.exit(4)  # too many files for a pack
        def read(p):
            with open(files[p][1], "rb") as f: return f.read()
    else: sys.exit(2)
except (OSError, zipfile.BadZipFile): sys.exit(2)

def table(text):  # each line: our name, then the known aliases by priority
    out = {}
    for line in filter(str.strip, text.splitlines()):
        ours, *theirs = line.split()
        for n, word in enumerate([ours] + theirs): out.setdefault(word.replace("-", "_"), []).append((n, ours))
    return out

ARROWS = "".join(f"dpad_{d} {d} d_pad_{d} dpad{d}\n" for d in ("up", "down", "left", "right")) + \
    "dpad_horizontal dpad_left_right dpad_all dpad\ndpad_vertical dpad_up_down dpad_all dpad\nblank\n"
PIECES = {
    "key": table("".join(c + "\n" for c in "abcdefghijklmnopqrstuvwxyz0123456789") + "".join(f"f{n}\n" for n in range(1, 13)) + """
up arrow_up up_arrow
down arrow_down down_arrow
left arrow_left left_arrow
right arrow_right right_arrow
return enter
keypad_enter numpad_enter enter_tall
escape esc
backspace
delete del
insert ins
pageup page_up pgup
pagedown page_down pgdn pgdown
home
end
tab
space spacebar space_bar
left_shift shift shift_left lshift
left_ctrl ctrl control ctrl_left lctrl
left_alt alt alt_left lalt
blank
"""),
    "xbox": table("a\nb\nx\ny\n" + """
lb left_bumper bumper_left l1
rb right_bumper bumper_right r1
lt left_trigger trigger_left l2
rt right_trigger trigger_right r2
menu start
view back select windows
xbox guide home logo
ls left_stick_click stick_l_press l3 left_stick stick_l
rs right_stick_click stick_r_press r3 right_stick stick_r
""" + ARROWS),
    "playstation": table("""
cross x
circle o
square
triangle
l1 trigger_l1 left_bumper
r1 trigger_r1 right_bumper
l2 trigger_l2 left_trigger
r2 trigger_r2 right_trigger
options start
share create select
ps home guide logo
l3 left_stick_click stick_l_press left_stick stick_l
r3 right_stick_click stick_r_press right_stick stick_r
""" + ARROWS),
    "nintendo": table("a\nb\nx\ny\n" + """
l lb
r rb
zl lt
zr rt
plus start
minus select
home
ls left_stick_click stick_l_press left_stick stick_l
rs right_stick_click stick_r_press right_stick stick_r
""" + ARROWS),
    "sound": table("""
nav navigate navigation move cursor hover tick scroll focus
ok confirm confirmation accept enter select click
back cancel return close minimize
open menu_open maximize popup
page switch tab swipe toggle
launch start_game game_start play start
notice notification notify message
friend invite chat
alert error warning denied
achievement trophy unlock
mastery victory fanfare complete
levelup level_up
profile login welcome
flash camera shutter
home bgm music menu_music theme main_theme background
"""),
}
OTHERS = re.compile(r"wii|gamecube|vita|steam|luna|stadia|ouya|move|oculus|vive|index|quest|playdate|touch|vector|gesture|flair|generic|joycon|mouse$")
OLDER = re.compile(r"360|xbox ?one|xboxone|(ps|playstation ?)[1-4]")
DEVICES = (("xbox", re.compile(r"xbox|^360$")), ("playstation", re.compile(r"^ps\d?$|playstation")), ("nintendo", re.compile(r"switch|nintendo")),
           ("key", re.compile(r"^keys?$|keyboard")))
PLAIN = {"button", "btn", "key", "color", "colour", "dark", "light", "black", "white", "icon"}

def words(s): return [w for w in re.split(r"[^a-z0-9]+", s.lower()) if w]

def known(path):  # (score, our name) for each item it matches
    folder, _, file = path.rpartition("/")
    stem = file.rsplit(".", 1)[0]
    if kind == "sounds":
        w = [x for x in words(stem) if x not in ("ui", "sfx", "sound", "snd", "se", "fx", "audio", "interface")]
        number = int(w.pop()) if len(w) > 1 and w[-1].isdigit() else 0
        whole = PIECES["sound"].get("_".join(w), [])
        if whole: return [((n, number), ours) for n, ours in whole]
        return [((n + 50, number), ours) for x in w for n, ours in PIECES["sound"].get(x, [])]
    stem = re.sub(r"xbox[ _-]?series[ _-]?[xs]?(?![a-z])", "xbox", stem.lower())
    name, places = words(stem), words(folder)
    if any(OTHERS.search(x) for x in name) or any(OTHERS.search(x) for x in places if x != "mouse"): return []
    device = next((d for d, r in DEVICES if any(r.search(x) for x in name[:1])), None) or \
        next((d for d, r in DEVICES if any(r.search(x) for x in name + places)), None)
    if not device: return []
    rule = dict(DEVICES)[device]
    rest = [x for x in name if x not in PLAIN]
    if len(rest) > 1 and rule.search(rest[0]): rest = rest[1:]
    worse = 100 * bool(OLDER.search(folder.lower() + "/" + stem)) + 10 * ("icon" in name) + 5 * bool({"dark", "black"} & set(name + places)) \
        - 2 * bool({"color", "colour"} & set(name)) - ("double" in places)
    return [((n * 20 + worse, len(path)), f"{device}_{ours}") for n, ours in PIECES[device].get("_".join(rest), [])]

best, about = {}, {"name": title}
own = min((p for p in files if p.rsplit("/", 1)[-1] == "pack.json"), key=len, default=None)
sheet = None
if own:
    try:
        said = json.loads(read(own))
        about = {k: said[k] for k in ("name", "by", "license") if isinstance(said.get(k), str)} | {}
        about.setdefault("name", title)
        if kind == "inputs" and isinstance(said.get("glyphs"), dict):
            sheet = os.path.dirname(own) + "/" * bool(os.path.dirname(own)) + str(said.get("image", "tilemap.png"))
            if sheet not in files or not sheet.lower().endswith(ENDS): sys.exit(4)
            about = dict(said, image="sheet" + os.path.splitext(sheet)[1].lower())
    except (ValueError, TypeError): sys.exit(2)
for path, (size, _) in files.items():
    if not path.lower().endswith(ENDS) or not 0 < size <= LARGEST or path == sheet: continue
    for good, piece in known(path):
        if piece not in best or good < best[piece][0]: best[piece] = (good, path)
if not best and not sheet: sys.exit(4)
staging, old = to + ".new", to + ".old"
shutil.rmtree(staging, ignore_errors=True)
os.makedirs(staging)
try:
    for piece, (_, path) in best.items():
        with open(os.path.join(staging, piece + os.path.splitext(path)[1].lower()), "wb") as out: out.write(read(path))
    if sheet:
        with open(os.path.join(staging, about["image"]), "wb") as out: out.write(read(sheet))
    with open(os.path.join(staging, "pack.json"), "w") as out: json.dump(about, out, indent=2)
    terms = min((p for p in files if re.search(r"(^|/)(license|licence|credits)[^/]*\.(txt|md)$", p.lower()) and files[p][0] < 1 << 18), key=len, default=None)
    if terms:  # keep the license of the pack
        with open(os.path.join(staging, "license.txt"), "wb") as out: out.write(read(terms))
    shutil.rmtree(old, ignore_errors=True)
    if os.path.isdir(to): os.replace(to, old)
    os.replace(staging, to)
    shutil.rmtree(old, ignore_errors=True)
except (OSError, zipfile.BadZipFile, RuntimeError): sys.exit(2)
finally: shutil.rmtree(staging, ignore_errors=True)
)PY";

}  // namespace

const std::vector<SoundName>& sound_names() {
    using S = SoundName;
    static const std::vector<SoundName> all{
        {"nav", "andar", "move", "o foco vai de um lugar a outro", "the focus goes from place to place", S::Buttons},
        {"ok", "confirmar", "confirm", "o botão de escolher", "the button that chooses", S::Buttons},
        {"back", "voltar", "back", "voltar, e o que não dá para fazer", "going back, and what cannot be done", S::Buttons},
        {"open", "abrir", "open", "um menu ou uma janela que abre", "a menu or a window that opens", S::Buttons},
        {"page", "trocar de página", "turn the page", "as páginas e as abas", "the pages and the tabs", S::Buttons},
        {"notice", "notificação", "notification", "uma novidade do catui", "news of catui", S::News},
        {"friend", "amigo", "friend", "uma mensagem ou um convite", "a message or an invite", S::News},
        {"alert", "aviso", "warning", "algo que precisa de atenção", "something that needs attention", S::News},
        {"achievement", "conquista", "achievement", "uma conquista de um jogo", "an achievement of a game", S::News},
        {"mastery", "jogo completo", "game complete", "todas as conquistas de um jogo", "every achievement of a game", S::News},
        {"levelup", "novo nível", "level up", "o anel do perfil dá a volta", "the ring of the profile goes round", S::News},
        {"profile", "entrar no perfil", "profile in", "ao escolher quem joga", "as who plays is chosen", S::Moments},
        {"launch", "abrir um jogo", "game opening", "o jogo vai para o meio da tela", "the game goes to the middle of the screen", S::Moments},
        {"flash", "foto", "photo", "um enquadramento guardado", "a framing kept", S::Moments},
        {"home", "música da home", "music of the home", "na home, na biblioteca e nos ajustes", "in the home, the library and the settings", S::Music}};
    return all;
}

std::string piece_file(const std::string& piece) {
    std::string out = piece;
    std::replace(out.begin(), out.end(), ':', '_');
    return out;
}

fs::path mod_folder(Mod kind, const std::string& id) { return data_dir() / folder_name(kind) / id; }
fs::path own_mods(Mod kind) { return profile_data_dir() / "mods" / folder_name(kind); }

fs::path piece_in(const fs::path& folder, Mod kind, const std::string& piece) {
    std::error_code ec;
    if (folder.empty()) return {};
    for (const std::string& end : kinds_of(kind))
        if (const fs::path file = folder / (piece_file(piece) + end); fs::is_regular_file(file, ec)) return file;
    return {};
}

std::map<std::string, fs::path> pieces_in(const fs::path& folder, Mod kind) {
    std::map<std::string, fs::path> out;
    const std::vector<std::string> ends = kinds_of(kind);
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (std::find(ends.begin(), ends.end(), small(it->path().extension().string())) != ends.end()) out.emplace(it->path().stem().string(), it->path());
    return out;
}

bool Mods::Seen::changed(const fs::path& now) {
    std::error_code ec;
    fs::file_time_type time = fs::last_write_time(now, ec);
    if (ec) time = {};
    if (known && folder == now && when == time) return false;
    return folder = now, when = time, known = true;
}

const std::vector<ModPack>& Mods::packs(Mod kind) {
    const size_t k = size_t(kind);
    const fs::path all = data_dir() / folder_name(kind);
    if (!packs_seen_[k].changed(all)) return packs_[k];
    packs_[k].clear();
    for (const bool ours : {true, false}) read_packs(kind, ours ? asset_path(folder_name(kind)) : all, ours);
    std::sort(packs_[k].begin(), packs_[k].end(), [](const ModPack& a, const ModPack& b) {
        return a.ours != b.ours ? a.ours : small(a.name) < small(b.name);
    });
    return packs_[k];
}

void Mods::read_packs(Mod kind, const fs::path& folder, bool ours) {
    const size_t k = size_t(kind);
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string id = it->path().filename().string(), last = it->path().extension().string();
        std::error_code no;
        if (!it->is_directory(no) || last == ".new" || last == ".old") continue;
        ModPack p{id, id, "", int(pieces_in(it->path(), kind).size()), ours};
        if (const std::string text = read_text(it->path() / "pack.json"); !text.empty()) try {
                const Json j = Json::parse(text);
                p.name = j["name"].str_or(id), p.by = j["by"].str_or("");
                // Don't count the sprite sheet.
                if (kind == Mod::Buttons && j["glyphs"].is_object()) p.pieces += int(j["glyphs"].size()) - 1;
            } catch (const std::exception& e) {
                log("%s: %s", id.c_str(), e.what());
            }
        if (p.pieces > 0) packs_[k].push_back(p);
    }
}

bool Mods::has_own(Mod kind, const std::string& piece) {
    const size_t k = size_t(kind);
    if (const fs::path folder = own_mods(kind); own_seen_[k].changed(folder)) own_[k] = pieces_in(folder, kind);
    return own_[k].count(piece_file(piece));
}

bool Mods::keep_own(Mod kind, const std::string& piece, const fs::path& file) {
    const auto data = read_file(file);
    if (!data || data->empty()) return false;
    const fs::path to = own_mods(kind) / (piece_file(piece) + small(file.extension().string()));
    if (!write_file(to, data->data(), data->size())) return false;
    std::error_code ec;
    // Remove the old file, it may have another extension.
    for (const std::string& end : kinds_of(kind))
        if (const fs::path other = own_mods(kind) / (piece_file(piece) + end); other != to) fs::remove(other, ec);
    own_seen_[size_t(kind)].known = false;
    return true;
}

void Mods::drop_own(Mod kind, const std::string& piece) {
    std::error_code ec;
    for (const std::string& end : kinds_of(kind)) fs::remove(own_mods(kind) / (piece_file(piece) + end), ec);
    own_seen_[size_t(kind)].known = false;
}

void Mods::remove(Mod kind, const std::string& id) {
    // Make sure we only delete a folder of ours.
    if (id.empty() || fs::path(id).filename() != id || id == "." || id == "..") return;
    std::error_code ec;
    fs::remove_all(mod_folder(kind, id), ec);
    packs_seen_[size_t(kind)].known = false;
}

void Mods::bring(Mod kind, const fs::path& source) {
    if (job_.busy()) return void(trouble = tr("espere o pacote que já está vindo", "wait for the pack on its way"));
    std::error_code ec;
    const fs::path from = source.has_filename() ? source : source.parent_path();
    std::string name = fs::is_directory(from, ec) ? from.filename().string() : from.stem().string();
    std::string id;
    for (char c : small(name))
        if (std::isalnum(static_cast<unsigned char>(c))) id += c;
        else if (!id.empty() && id.back() != '-') id += '-';
    id = id.substr(0, 48);
    while (!id.empty() && id.back() == '-') id.pop_back();
    if (id.empty()) id = "pack";
    // Don't reuse the id of an included pack.
    if (fs::exists(asset_path(std::string(folder_name(kind)) + "/" + id), ec)) id += "-mod";
    std::replace(name.begin(), name.end(), '_', ' ');
    fs::create_directories(mod_folder(kind, id).parent_path(), ec);
    kind_ = kind, id_ = id;
    if (!job_.start({"python3", "-I", "-c", kBring, folder_name(kind), from.string(), mod_folder(kind, id).string(), name}))
        trouble = tr("não deu pra abrir o python3", "python3 could not be started");
}

void Mods::update() {
    int code = 0;
    if (!job_.busy() || !job_.ended(code)) return;
    packs_seen_[size_t(kind_)].known = false;
    if (code == 0) brought = id_;
    else if (code == 4) trouble = kind_ == Mod::Buttons ? tr("não achei botões conhecidos nele", "no known buttons in it") : tr("não achei sons conhecidos nele", "no known sounds in it");
    else trouble = tr("não deu pra ler esse pacote", "that pack could not be read");
}

}  // namespace catui
