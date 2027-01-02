# CATui architecture

This document explains how each part of CATui works and why it was designed that way. Each section can be read on its own.

Some sections mention the original version of CATui, which was made in Godot. It is the reference for how the app behaves. File names ending in `.gd` belong to that version.

**Foundations**

- [Source layout](#source-layout)
- [The frame](#the-frame)
- [Canvas](#canvas)
- [Look](#look)
- [Backdrop](#backdrop)
- [Files and folders](#files-and-folders)

**Input**

- [Typing](#typing)
- [The mouse](#the-mouse)
- [Button prompts](#button-prompts)
- [Players and controllers](#players-and-controllers)
- [Buttons on the screen](#buttons-on-the-screen)

**Screens**

- [Screen transitions](#screen-transitions)
- [Home](#home)
- [Dock](#dock)
- [Game panel](#game-panel)
- [Settings](#settings)
- [File manager](#file-manager)
- [Library](#library)
- [Profiles](#profiles)
- [Saves](#saves)

**Friends and parties**

- [Player bubble](#player-bubble)
- [Notifications](#notifications)
- [Player page](#player-page)
- [Party](#party)
- [Shared games](#shared-games)
- [Grid](#grid)
- [Party over a game](#party-over-a-game)
- [Accounts](#accounts)
- [Connection and server](#connection-and-server)

**Running games**

- [Session](#session)
- [Starting a game](#starting-a-game)
- [Game pacing](#game-pacing)
- [The game on the screen](#the-game-on-the-screen)
- [Performance stats](#performance-stats)
- [Seamless: standalone emulators](#seamless-standalone-emulators)

**Sound**

- [Game audio](#game-audio)
- [Music](#music)
- [Game sounds](#game-sounds)

**Content and services**

- [Covers](#covers)
- [Game media](#game-media)
- [Store](#store)
- [Updates](#updates)
- [Mods](#mods)
- [Discord](#discord)

**Platforms**

- [Android](#android)
- [Windows](#windows)
- [Running CATui without a window](#running-catui-without-a-window)
- [Not implemented yet](#not-implemented-yet)

## Source layout

| Folder | Contents |
|---|---|
| `src/core` | JSON, files, folders, the two languages, profiles, parties and accounts over the network (the `catui_party` program), and system-specific code (`platform`, `sensors`) |
| `src/gfx` | The canvas, which draws the interface on the CPU; the presenter, which puts the interface and the game in the window (the only OpenGL code); screen filters; frame generation (the only Vulkan code); small 3D objects |
| `src/session` | A running game, whatever runs it: `libretro` (cores inside the app), `seamless_linux` (a separate program shown inside CATui), `netplay` (a game shared by a party) |
| `src/library` | Consoles, games, covers, saves, the store, emulators and game media (the `catui_media` program) |
| `src/audio`, `src/input` | Sounds and music; keyboard and controllers |
| `src/ui` | Screens (`home`, `library`, `settings`, `store`, `saves`, `play`...) and their components (`widgets`, `menu`, `tiles`, `dock`...) |
| `src/api` | Commands that drive the app: `catui call`, `catui shot`, `catui mcp` |
| `platforms` | What each system needs to build and package CATui: Linux, Windows, Android |
| `assets`, `art` | What the app shows and plays; the source files of the artwork, which are not part of the app |

These rules keep the parts separate:

- `core` depends on nothing else. `gfx`, `audio`, `input` and `session` depend on `core`. `library` uses all of them, and `ui` uses everything.
- Screens only know `Session`, never what is running the game.
- Anything that can crash or that waits for the network runs in a separate process.
- Nothing expensive happens during a frame.

## The frame

`main.cpp` runs this loop:

1. Read events.
2. `App::tick` passes the buttons, then the elapsed time, to the current screen.
3. `App::draw` draws the screen on the canvas.
4. `Presenter::draw` draws the game image and then the canvas to the window.
5. Wait for the monitor.

Everything runs on one thread, apart from SDL's audio thread, the thread that reads game pictures (`ArtBook`, see [Pictures](#pictures)), the one that reads the game folders (`Library::scan`) and a few `Worker` queues (`core/worker`). If the desktop does not limit the window to the monitor's refresh rate, the loop waits by itself.

### The disk

A frame never waits for the disk. On a busy or failing SSD a single read takes longer than a frame, so the first use of anything stuttered. Each `Worker` runs its jobs in order on its own thread:

- `Animations` reads the next frames of what is playing.
- `Mixer` loads game sounds.
- `write_later` writes the home, the profile page and the settings, through `write_kept` (see [Files and folders](#files-and-folders)). Until a file is written, `read_file` returns its new content. Closing CATui, Android suspending it and deleting a profile wait for the writes (`finish_writes`).
- `Libretro` writes the battery memory while playing. When a game closes, or Android may end the app, it waits for the write (`flush(true)`).
- `App` reads all assets once after opening, so the system has them in memory before their first use.

Without a window, animations are read immediately, so scripts always produce the same image.

`Library::scan` waits for the game folders for up to 1.5 s (`patience`). A larger one, like a whole drive, is read in the background, and `Library::update` adds its games when it ends. Any folder can be chosen, so nothing in it may stop CATui from opening: files with names that Windows can't convert to text are skipped, broken links are ignored and each folder is read once, even through a junction. Without a window it always waits.

While CATui is open, games that other programs add or remove are found too (`Library::folders_changed`, `App::find_new_games`). Every 5 s a thread compares the time of each folder with the one it had when it was read, which is cheap and works on every system, Android included. Coming back to the window looks at once and also counts what is in each folder, because some drives don't change that time. A change only counts when what is in the folder is the same twice, so a game being copied waits for its end. Then the folders are read again in the background, and the list changes only without a popup, which would hold places in the old one. A new game is a notification. Nothing looks while a game is open.

A scan asks the disk as little as possible, since some dumped games are folders with more than a hundred thousand files:

- `list_folder` gives the names and types a folder already has, instead of asking about each file.
- Files whose extension no console uses are skipped by their name.
- A `.bin` can be a disc, so it has to be opened. The ones that aren't are remembered in `not-discs` by a hash of their path, size and date (`NotDiscs`) and are not opened again.
- When the list is made again, the covers already in memory are reused.

### Presenter on slow graphics cards

The canvas and the backdrop cover the whole window. At whole-number scales (720p, 1080p) they use the `kPlain` shader, which reads one texel per pixel. The regular `kFragment` shader would reach the same result with four reads and extra arithmetic.

The canvas and the game image are uploaded each frame to the next of three textures, never to one the graphics card may still be reading.

### Full screen

The full screen setting always matches the window, whichever of them changes first.

Some desktops, such as Hyprland, take a window out of full screen when another window opens or takes the focus. In that case the focus is lost first, so CATui keeps the setting and asks for full screen again when the focus returns. If the window leaves full screen while it still has the focus, the player did it with a desktop shortcut, so the setting changes and is saved. Entering full screen works the same way.

On Windows, full screen is always a borderless window, never exclusive. The graphics driver gives the monitor alone to an OpenGL window that covers it exactly, and an old game opened then can stay black for good. So the window has one more line, above the monitor (`share_monitor`), left out of what is drawn and of the place games are given. The taskbar is told about it, or it would come over CATui while a PC game has the focus.

## Canvas

The interface is drawn on the CPU at 640x360. That is 230 thousand pixels and takes about 2 ms. In exchange, the interface needs no shaders, texture atlas or OpenGL state, looks the same on every computer, and can be tested without a graphics card. It is placed over the game as a single texture with alpha.

What touches every pixel (`over`, blurs, `stretch`, pictures) works on four at a time, with the vector types of GCC and Clang, which exist on every system CATui runs on. The results are exactly the same as one pixel at a time, so the arithmetic must not be simplified without comparing both over every combination of colour and alpha.

The canvas has 360 lines (`Screen::lines`). The interface scale, a setting kept per device, changes that number (`App::lines`): with fewer lines everything is larger. Screens must fit in 270 lines, the largest scale. Its width follows the window, so there are never bars at the sides and the content fills the window, as Godot does when it stretches its viewport.

The scale is a whole number at common heights: 2 at 720p, 3 at 1080p and 6 at 4K. At sizes in between, such as a tiled window, the presenter keeps pixels as square blocks and blends only the edges between them, so the image neither shimmers nor turns soft.

While a game runs with nothing from the dock over it, the canvas does not change between frames (`Canvas::maybe_same`). The presenter compares its pixels, which is cheaper than uploading them, and uploads the canvas only if it changed. On other screens it changes in most frames and is always uploaded.

### Fine pictures

Game artwork, from iiDB or imported by the player, is not pixel art. Drawn at canvas resolution it looked like a mosaic, so it is handled as a fine picture (`Fine`). The canvas leaves a hole in the shape of the picture, with stepped round corners like everything else, and the presenter draws the picture under it at window resolution, as it does with the game.

- **Layering.** Anything drawn later is composed over the hole like over any other pixel. Tile frames, light, glass and dimming stay pixel art over a fine picture, in the right order.
- **Canvas copy.** The canvas also keeps the picture at canvas size, for effects that read what is below them (frost, blur and flatten) and for tests (`compose`). The dock and the screen transition use this copy, so the picture becomes pixels under their blur.
- **Movement.** A fine picture follows its canvas when the canvas is stretched (`stretch`: entrances, popups, growing tiles) or kept (`Still`, through `Canvas::Kept`). It never turns into pixels while moving.
- **Transparency.** Clear logos have alpha (`fine_clear`). The canvas keeps what is below the logo as a small picture, which the presenter draws under it. When `stretch` moves the logo, it takes what is below it in the new position. If something with alpha is drawn over a fine picture, the picture is still drawn whole and the canvas above determines how much of it is visible.
- **Edges.** At scales that are not whole numbers, the picture also extends under the window pixel at the edge of its hole, because the canvas blends that pixel with what is below. Without this, every logo had a dark outline.
- **Cost.** It costs about as much as drawing the picture at canvas size. The presenter keeps one texture for each visible picture. Pictures that were just read are sent to it one per frame before they are drawn (`ArtBook::take_fresh`, `Presenter::prepare`), and the texture of a picture nobody has any more is reused for the next one of its size, as in animations.

Pictures with a transparent background (`Image::see_through`: more than a corner is transparent, checked once) follow one rule, in `Canvas::fine`: they are drawn on the canvas with their alpha, never as a hole. In a hole, what shows through the picture (the glass of the panel, the dock's blur) would be black. Since the rule is in one place, every screen that shows a picture gets it right: orbs, the dock and the picture that flies to the loading screen. `cover_fit` keeps the alpha for it.

Covers made by CATui stay on the canvas. They are screenshots of games, so they are already pixels.

### Accessibility

These options are in settings > interface > accessibility. They belong to the profile and are off by default.

- **Adaptive text** (`Settings::adaptive_text`, `Canvas::adaptive`). Text and mask icons that are mostly over the backdrop (at least 60% of what is behind a letter) become white or black, with nothing in between, based on the average brightness behind each letter. They also get a faint one-pixel outline in the opposite colour. Text over a panel, even a glass one, or over a fine picture keeps its colour, so the text hierarchy in panels is preserved.
  - A layer created with `layer_of` knows the canvas it will be placed on (`under_`), so its text has the same tone while it moves and after it stops. A standalone layer (`resize`) never adapts.
  - While the option is on, `Still` redraws what it keeps when the backdrop changes (a video frame) or has moved 8 pixels.
- **Text and icon colour.** The colour of the theme, always white or always black (`App::theme`). Secondary text is blended slightly into the panel.
- **Reduce motion** (`Look::calmer`). Removes movement as the low-end interface does, but keeps glass and light effects.
- **Colour blindness** (`Canvas::colorblind`). A filter over the whole window, including the game. The frame is drawn to a separate picture and then to the window through a matrix (`daltonize`, Fidaner's method), which moves colours the player could not tell apart to ones they can. `compose` does the same with its own picture.
- **Stronger focus** (`draw_focus`). A two-pixel line in the accent colour around the focused item.

### Low-end interface

This option is `Settings::low_end`, in settings > interface.

Each frame, `App::wear_look` creates `App::look`, the look that is displayed. It normally comes from the player's look (`Settings::look`). With the low-end interface on, it comes from `Look::lighter`, which removes bounce, glow, zoom, float, drift, running light, glass, blur and refraction, and sets `still`.

With `still` set (`set_still`), `ease_out`, `ease_back` and `follow` finish immediately. This also applies to screen entrances and transitions, the dock (which keeps its shade but not its blur), view changes and springs in the library, and the animation of a game opening and closing.

Turning the option off restores everything, because the change is never saved. Anything that edits the look (the visuals page, F8, `catui call`) changes `Settings::look`, never `App::look`.

### Kept drawings

Soft elements (glass, shadows, faded cover edges, focus light) are pictures with alpha, created once per size and reused.

The home also keeps larger pieces: the backdrop light, the large glass panel and the tiles at rest. Only the focused tile is redrawn. The home under an open list is kept as well. Without this, a frame costs three times as much.

## Look

`Look` (`ui/app.hpp`) contains everything about the appearance that can be adjusted, such as the two accent colours and the roundness, which sets the corner radius of each type of element. `draw_panel` is the only function that draws a box.

Each value is a field plus one row in `look_settings()`. That row is enough to load it, save it and show it for editing. Kept drawings are redrawn when `Look::version` changes.

The look has three layers:

1. `Look` in the code.
2. `assets/look.json`, the defaults shipped with the app.
3. `config.json`, with only what the player changed.

The debug panel (F8, `ui/debug`) edits the shipped defaults, never the player's settings. Its "back to the original" option undoes changes made since the app opened. Tests write their defaults to another place (`CATUI_LOOK`).

The debug panel opens over any screen, works with the mouse and changes the look while the app runs. Its tabs follow the parts of the app (`LookTab`: focus, home, panel, button, dock, alert, notice, general), not types of adjustment. Anything unrelated to the look has its own tab in `Debug::tabs`.

## Backdrop

What is behind the home is not part of the canvas. It is a `Backdrop` (`gfx/canvas.hpp`): a picture that the presenter draws below the canvas. The canvas is left transparent where the backdrop shows (`draw_pattern`), and the glass over it is translucent, so the home does not have to be redrawn when the backdrop moves.

By default it is the waves (`ui/waves`): two slow sines that travel from the top left to the bottom right, in four tones of the theme, dithered with a 4x4 Bayer matrix in dots of 2 canvas pixels.

- The light of the focus is dithered together with the waves and is brighter on their crests. The screen sets it in `App::wave_light` from `light_backdrop`, called before the backdrop is made. It fades out when no screen sets it.
- Every wave is a sine of a function of x plus a function of y, so the slow part is done once per column and row. Each dot is 16-bit integer math, which the compiler vectorizes.
- The waves move 12 times a second. The picture is only made again on those steps or when the light moves.
- `Look::drift` is their speed and `Look::room` the strength of the light.
- Adaptive text checks what is behind it once a second (`Backdrop::text_serial`), not on every step.

A screen requests it with `backdrop()`. `dim` and `blur` first draw it into the canvas (`flatten`).

### Wallpaper

The player's wallpaper (`Settings::wallpaper`, `ui/wallpaper`) replaces the waves in the same `Backdrop` (`backdrop_of`). It has two versions: `picture`, at canvas size, used by glass and `flatten`; and `fine`, smooth over the whole window (`u_sharp` 4 in the presenter).

- Pictures are read at window size (`kScreenPicture`, from `ArtBook::image`).
- GIFs and videos use the same animations as media tiles (`library/animated`). They stay small (320 pixels on the longest side), and each new frame costs one pass to apply the veil.
- The veil blends the wallpaper towards the theme colour. It is applied to both versions once per wallpaper frame, never once per screen frame.
- The waves are shown until the file is ready.
- A GIF, or a video that came from another device (Account sync), shows a still image while it's converted or there is no ffmpeg here. For one that came from another device ffmpeg is installed without asking (`want_ffmpeg`), because the player already chose it there.
- The light of the focus is a smooth glow over it (`Room::draw`), since there are no waves to light.
- When the wallpaper changes, the new one opens in a circle from the centre of the screen, in 0.7 s, at canvas size. This is the only time it is recreated every frame.

The wallpaper has its own page in the settings (`OwnPage`). It accepts files chosen by the player or dropped on the window (`takes_files`), and uses Edit (`takes_edit`), which opens the language list elsewhere in the settings. Its two tabs, fixed at the top and changed with the shoulder buttons (`takes_pages`), are the grid of wallpapers, where Ok applies one immediately, and the options of the current one. They are never side by side, because left and right would then have two meanings.

### Glass panels

The panel material (`Look::material`, on the visuals page) can be solid, frosted or liquid. Glass is also drawn below the canvas. `draw_panel` makes the panel more transparent (`clear_glass`) and registers its shape and visible area with the canvas (`Canvas::glass`). `keep`, `restore` and `stretch` carry this data along with fine pictures, and `flatten` clears both.

The presenter draws the backdrop again at half the window size, blurs it with a gaussian along the rows and columns, and shows it in the shape of each panel (`kGlass`). Only the area the panels show is blurred, with what the blur and the refraction read around it, so a small panel over a game doesn't cost a whole window:

- **Frosted** glass shows the blurred backdrop as it is.
- **Liquid** glass also bends it at the rim, which is shaped like a dome: the closer to the edge, the further inside the backdrop is sampled, with the colours slightly separated. The rim is lit from the top left and shaded on the opposite side, using the panel shadow setting (`Look::shadow`) for both.

Only the backdrop is seen through the glass. Fine pictures and canvas content below a panel look the same as before. `compose_glass` does the same on the CPU, for pictures made without a window. With solid panels, none of this runs.

The references for this effect are listed in `third_party/README.md`. No code was copied.

## Files and folders

These folders are fixed. The player only chooses where the games are (`games` in `config.json`).

| Contents | Linux | Windows |
|---|---|---|
| `config.json` (game folders, cores, PC games, Proton, sound, window, iiDB key) and `profiles.json` (the profiles and the last one used) | `~/.config/catui` | `%APPDATA%\catui` |
| Per profile: `config.json` (look, language and theme), `home.json` (the home), `avatar.png` (custom picture) | `.../catui/profiles/<id>` | Same |
| Per profile: `saves`, `states`, `mods` (buttons and sounds changed individually) | `~/.local/share/catui/profiles/<id>` | `%LOCALAPPDATA%\catui\profiles\<id>` |
| Shared data (see below), and the `saves`, `states` and `mods` of a root profile | `~/.local/share/catui` | `%LOCALAPPDATA%\catui` |

The shared data folder contains:

| Folder | Contents |
|---|---|
| `covers` | One folder per system |
| `not-discs` | The `.bin` files of the game folders that are not discs, so they are only opened once |
| `media` | Media from iiDB and LaunchBox: one folder per system, with one per game |
| `art` | Pictures and sounds the player imported for a game |
| `cores` | Emulator cores |
| `system` | BIOS files |
| `roms` | Games imported while no game folder is set |
| `proton` | GE-Proton versions installed by CATui |
| `store` | The cached catalog; `installed.json`, with the installed items and their SHA-256; and `seamless`, with the standalone emulators |
| `update` | A new version of CATui, downloaded and waiting for the restart (`library/updates`) |
| `emulators` | The data folder of each standalone emulator (`library/emulators`) |
| `inputs`, `sounds` | The player's button and sound packs |
| `logs` | Logs |

Only `config_dir()` and `data_dir()` know these paths, with `profile_config_dir()` and `profile_data_dir()` for profile data. `Game` gives the folders of each game (`cover_path`, `logo_path`, `media_dir`).

In 1.0.0 both folders were called `catui2`. `move_old_folders` (`core/old_folders`) renames them at the start, along with the paths and links saved inside them. It does nothing while another CATui is open. The config folder is renamed last, so an interrupted move is finished at the next start.

If a folder called `catui` already exists beside the old one, its contents are joined (`join_old_folders`). An unused `catui` is renamed to `catui-unused1`, and whatever exists in both stays in `catui-old1`. Ignoring the old folder would look like losing everything.

Files are written under a temporary name and then renamed, so a crash never leaves a partial file.

What the player set up (`profiles.json`, `config.json`, `home.json`, `page.json`, `art.json`), and the time they played (`played.json`), goes through `core/kept`, because losing it is much worse than losing anything else:

- It is flushed to the disk before the rename. Otherwise a power cut, common on projectors and TV boxes, can leave an empty file.
- The version from the previous session is kept as `.bak`, and is used if the file is damaged. A damaged file without a backup is renamed to `.damaged`, never overwritten.
- A file that exists but cannot be read is tried again for a second. An antivirus often locks files right after an update, and treating it as missing would replace it with the defaults.
- A profile that has a folder but is not in `profiles.json` is added back (`Profiles::find_lost`).

## Typing

All text is typed in one component, `TextEntry` (`ui/widgets`): names (profiles, records in a collection), searches (`SearchField` focuses it instead of its list and searches again after each letter) and keys in the settings (`Option::Field`).

It works with both types of input:

- **Controller, mouse or touch.** An on-screen keyboard (`TextEntry::keys`): QWERTY with the digits on top, a page of signs and one of accents, which goes back to the letters after one. Shift is for one letter, and pressed again it locks. Names start with a capital. The keys fill the width and the height they are given. The middle key is space, show for a password, or clear where there are no spaces. The one beside it pastes: a phone and a controller have no Ctrl+V. On a controller, shift, signs, the middle key, erase and done have buttons: LT, RT, Y, X, and Start, which moves to done the first time and confirms the second. The directions wrap around, and the shoulder buttons go to the ends of a row. The hints at the bottom only need to show choose and back.
- **Keyboard.** Letters come from the system (`Screen::typing`, `Input::typed`), and Ctrl+V pastes.

Erasing goes on while its button is held, and gets faster (`TextEntry::hold_erase`). It looks at the button itself (`Input::holding`), because the repeats of the system are ignored: a held key must not repeat an action.

The field opens with its current text, shown as it was typed (`Font::Cased`, or `Font::CasedBig` when the longest text fits). Fields that draw their own text (the account, `Option::Field`) use it too. The other fonts have only capitals, so elsewhere a name is shown in capitals, but its case is kept.

New fields must use `TextEntry`. The first-time setup, the search and the settings once had separate fields, and each handled keys and pasting differently.

## The mouse

Everything that can be done with a controller can also be done with the mouse (`Spots`, `ui/spots`, as `app.spots`). As each element is drawn, it registers the area where it responds: a spot, valid until the next frame. There is no second list of positions to maintain, and moving elements respond where they are seen.

- **Pointing** at a spot gives it the same focus the directions use. There is no separate hover effect. Clicking is the same as pressing Ok on it, or the button it represents (a hint, a drawn key, the arrow of a value). Value bars can be dragged, in the same steps as left and right.
- **The pointer** is a hand over spots where a click does something (`Spots::hand`), so new spots get it automatically. It is an arrow everywhere else: where a click only moves the focus (`quiet`), where a click anywhere counts (outside an open element, or a spot that covers the whole screen), and in games.
- **The right button** goes back. Where there is nothing to go back to (`Screen::goes_back`), it opens the options of what is under the pointer, or the dock if there are none.
- **The middle button** opens the dock.
- **The wheel** moves up and down, or sends the buttons an area asked for (`wheel`). Over a list that asks for it (`roll`), it moves only what is seen of that list and the focus stays: in the settings, the parts and the options each scroll by themselves, whichever is under the mouse.
- **Hold actions**, such as deleting, also work by holding the mouse button.
- **Elements that open over others** call `over`. Nothing below them responds, and clicking outside closes them. `draw_popup`, menus and `HoldAsk` already do this.
- **Lists that keep the focus in the middle** stay still while the mouse is in control (`leads`), otherwise they would move away from the pointer. A row cut off at the end of the list is focused only by a click. The directions and the wheel take control back.
- **Kept drawings** (`Still`) keep their spots too (`Spots::still`).
- **In a game**, the mouse belongs to the game (`Desktop`). If the game does not use it, the right button opens the dock.
- **Dragging** a tile of the home moves it (`Spots::lift`), so a click on it only counts when the button is released. Waiting past the side of the grid takes it to the next page.

### Touch

A finger moves the same `Input::mouse`, with `Mouse::touch` set, and `Spots::touch` decides what it is doing. `Input` reads the fingers itself, because SDL only turns the first one into a mouse and two thumbs typing would lose letters: a new finger completes the tap of the previous one. The areas are the same, so screens rarely need anything for it:

- **A tap** clicks when the finger is lifted, and only if it stayed in place. There is no hovering, or everything a finger passes over would get the focus.
- **Moving** scrolls, and goes on for a moment after a flick. A list with a `roll` follows the finger. Those that also have a focus use `ListRoll`, which goes back to the focus once it moves. The others move the focus one row at a time, starting from the middle of what is visible (`Spots::aim`), because they scroll to keep the focus visible. The library moves with the finger in both directions (`pan`). Where the wheel turns pages, a swipe to the side turns one. So does a swipe over an area with `turns`, which works together with a list that scrolls (the categories of the player page).
- **Holding** does the same as the right button: it opens the options of a tile, a game, an app or a friend, and the quick menu of the game on the dock. Moving the finger without lifting it then drags the tile.
- **Moving a tile from its options** goes on until it is confirmed: a tap on a cell takes the tile there, dragging the tile moves it right away, and a tap on the tile itself, or on the hint, is done.
- **The hints** show the same mark to touch for every button, since there is no key to name (`Input::touching`, `draw_key`). What turns pages or categories shows an arrow. A key or a controller brings its own pictures back. A phone starts with the marks.
- **Buttons, and anything marked with `holds`**, are pressed after a short wait instead, for the actions that need Ok to be held.

## Button prompts

`bindings()` (in `input`) is the only table that says which keys and controller buttons trigger each `Act`. It is used to turn input into an `Act`, and by `Input::prompt` to choose what to show for one:

- With a keyboard, the first key: `key:return`, which is SDL's name for the scancode, in lowercase and with `_` instead of spaces.
- If a controller was used last, the first button, as printed on that type of controller: `xbox:a`, `playstation:cross`, `nintendo:b`. SDL gives the position of the button (south is the lowest of the four) and `printed` gives its name.

### Prompt packs

The picture for each name comes from a prompt pack (`ui/prompts`): a folder with one tiled image and a `pack.json` that names the tiles, as documented at the top of `prompts.hpp`. A pack can also have one file per button, in any style (see [Mods](#mods)).

The default is Kenney's Input Prompts Pixel 16x (CC0, credited in `third_party`). The player's choice is saved in `config.json` (`"inputs"`) and is the name of a folder, either in `inputs` in the data folder (a mod) or in the assets. Missing buttons come from the default pack. If no pack has a button, CATui draws one with its name (`Prompts::label`). If a pack has no PlayStation symbols, they are drawn on its blank button.

The Kenney pack has no complete wide Enter key: its tile is the lower half of the tall one. The last row of our `tilemap.png` adds one, made from the pack's Backspace key and Enter arrow.

### Drawing prompts

- `draw_key` is the only function that draws a key. `Prompts` creates each picture once at its final size, so prompts have the same size everywhere.
- Prompts are drawn slightly larger than in the pack (`Look::prompt_size`, 1.25, adjustable in F8). At 1 they were too small beside the text, and at 2 too large. This is the only place where the pixels of the art are not all whole, and it is a deliberate choice.
- When an `Act` has just been sent to a screen (`Input::since`, 0.14 s), its key is drawn pressed: the face moves down one pixel and the bottom edge stays in place (`Prompts::glyph` with `down`). It is generated once from each picture, so it works with any pack.
- **Back is always at the right end** of the hints, a little apart from the others, and the button of the dock alone at the left end. `draw_hint_row` puts it there wherever it is in the list, so the player finds it in the same place on every screen and popup. When there is no room the others go first.
- The hint panel is as tall as the tallest button of the current pack and device, plus 6 pixels above and below (`hints_height`). Screens use this height for their layout, so the margins stay correct with any pack or controller.

The `pad` command, and the script words `keyboard`, `xbox`, `playstation` and `nintendo`, set the type of device in use, so tests can check each one.

## Players and controllers

A game receives input for four players (`Players`, `Session::step`). `Input::players` reads each one from its source, using the `Mapping` of the core or emulator (`Settings::mapping`). Only differences from the default mapping are saved, in the profile (`"mappings"`).

The sources are the controllers and the keyboard, in one list (`Input::order`). The order is saved per computer (`Settings::pad_order`), with controllers identified by GUID and the keyboard as `keyboard`. New sources go after the known ones, with the keyboard last, so a controller that is plugged in becomes player 1 unless the player chooses otherwise.

- Libretro passes the four players to its ports.
- Standalone emulators receive only player 1, through virtual controllers created in their SDL (`sdl_pads.hpp`).
- Cemu and RPCS3 receive none (`emulator_pads`).
- Screens respond to every source at once.

`Input::nintendo` (`"face_buttons"` in the profile) swaps the south and east buttons, both for the `Act`s and in the prompts (`face`).

### Controls page

The controls page in the settings has these parts:

- **Controller preview** (`ui/pad_preview`). It never takes the focus. X starts the test: the preview grows smoothly to its large size and lights up the buttons being held. Pressing back twice leaves it.
- **Player order** (`ui/player_order`, an `OwnPage`). Each source can be moved to another position. X makes the selected one jump.
- **Face buttons.**
- **Button mapping** (`ui/button_map`, an `OwnPage` per core or emulator). It lists the buttons of the console, using their original names, with the controller button and the key assigned to each. If the console is unknown, every button is listed. The selected button lights up on the controller the player is holding, never on a drawing of the console's own controller. Ok waits for the next button of that column (`Input::press`), and input from the other type of device cancels.

RPCS3 reads controllers directly, so its page is only a guide: the selected button lights up, but mappings cannot be edited.

The controller pictures in `assets/pads` are pixel art made from the drawings used in the Godot version (credited there). Without a window, the script words `plug:xbox` and `buttons:a,lt` (`Input::plug`, SDL virtual joysticks) simulate a controller.

## Buttons on the screen

`TouchPad` (`ui/touch_pad`) is what a game is played with on a touch screen. It belongs to the `play` screen and has two modes:

- **Console body.** The whole screen looks like the console, with the game in its place. Only the SNES, the Mega Drive, the GBA, the PSP, the PS1, the PS2 and the Switch (1 and 2) have one (`TouchPad::has_body`), all in landscape, because CATui is always used that way. On a screen too narrow for a body (`kNarrowest`), the buttons alone are used. Those of the PS1 and the PS2 are the same shape (`dual_shock`) and follow the one of the game: the sides are narrower in 16:9 than in 4:3. The SNES, the PS1 and the Switch follow the theme, dark or light.
- **Buttons alone**, see-through, over the game. `kKits` says which ones each console has. PC games have none.

How it works:

- **When they are shown.** By default, while a finger was the last thing used (`Input::touching`), so a controller or a remote hides them. The setting can also show them always or never.
- **No body with a controller connected** (`Input::has_gamepad`), even if a finger was used last. It makes the game smaller for buttons nobody needs, and a handheld has a touch screen and a controller at the same time. A finger still brings the buttons alone, for a phone with its controller put aside. The grid of a party has no body either.
- **Fingers.** `Input::fingers` has all of them. One that lands on a button (`Input::pad_areas`) belongs to the pad until it is lifted, and never moves the mouse, so the touch screen of a DS game still works beside the buttons. What they hold goes to player 1 (`Input::screen_pad`), like any other source, so it works in netplay too.
- **Quick taps.** A finger lifted before any frame saw it is kept for one (`Finger::gone`), or a tap would be lost when a game is slow.
- **A finger can slide** from one button to another, and between two of them it presses both (`kNear`), which games that need A and B together rely on. One near the edge of the screen is read a little further in (`kInset`), so the corners always press the button beside them. The cross and the sticks keep the finger that started on them. Two quick taps on a stick press it (L3, R3).
- **The two buttons of CATui.** The house opens the dock when the finger lifts, so it is seen pressed first; sliding away gives up. The arrows run the game three times faster (`Play::kHurry`), with the sound of one frame in three. They are left out where it is not possible: netplay, external programs and cores with their own threads.
- **Drawing.** `Mould` (`gfx/mould`) draws the plastic and the glass from shapes, for the size of the canvas, so any screen gets whole pixels. It is slow, so everything is drawn once when the game opens or a setting changes. After that the body takes the place of the background, and only what is pressed is drawn over it.
- **Settings.** Those of all games are kept per computer (`"touch"` in `config.json`), because they depend on the size of the screen. The body can be turned on or off for one game (`GameOwn::body`), in the touch tab of the game panel.

Without a window, the script word `fingers:70,120+700,140` holds fingers on the canvas, and `fingers:` lifts them.

## Screen transitions

Screens open as in the Godot version. The panel grows from 0.94, the tiles appear one after another from the top left, and then the corners and the footer, each going slightly past its final position.

`Entrance` (`ui/entrance`) does this for every screen. Each piece is drawn on its own canvas and enlarged until it comes to rest. After that it is drawn directly, so a screen at rest has no extra cost. The animation starts after the first frame, which draws everything unseen so that the covers are ready. A late frame makes the animation longer instead of making it jump.

The whole screen also has a transition (`draw_opening`, from `_animate_show` and `_pull_focus_into_home` in `main.gd`). It starts at 1.05 of its size and in the theme colour, for 0.2 to 0.3 s, and out of focus (`Canvas::blur`, with blocks of up to 6 pixels), sharpening in 0.6 s. The home and the library use it.

When a game closes, the launch animation plays in reverse (`App::close_game_juice`). What was around the game fades in 0.25 s. The game, with its corners, shrinks in 0.42 s into its tile or orb (`Screen::landing`) and disappears.

The start screen has no transition after the boot sequence. It is already in place (`Entrance::rest`) and responds from its first frame, while the last boot image fades over it in 0.45 s (`App::uncover`).

## Home

The layout matches the Godot version, so that players who come from it find everything in the same place: 9 x 3 cells, at least five pages, the same tile sizes in the same order, the dock at the left, pages in the middle and actions at the right. Empty cells accept a game. The name of the focused item appears in a bubble at the right corner of its tile. Only the drawing style is different: pixel art with glass, and a focus with two moving colours (`Look`).

A new profile starts with an empty home, saved in `home.json` in the settings folder. The player fills it, and nothing is added automatically. Games fill the home by themselves only when `home.json` is missing (a damaged file or an old profile), until the first change.

A game whose file is missing keeps its tile, because its drive may simply be disconnected.

### Pressing outside the tiles

A press outside the tiles takes the focus away (`away_`): its light, its name and the hints of the tile. Any direction, Ok or a press on a tile brings it back, and that first button does nothing else.

An empty cell opens what can be added only if it already had the focus. With a finger that is a second tap, because there is no hover, and the empty cells are most of the screen.

### Pages side by side

The pages can be seen beside each other (`Settings::home_peek`, the last part of the visuals): the panels of the previous and the next page are cut by the edges of the screen. It is off by default, because on a 16:9 screen the tiles get smaller for it. A window narrower than 440 has no room and ignores it.

- The pages beside are drawn as the current one, with no fade and no other size (`each_page`): they are the same thing, only out of the screen. A press on one goes to it.
- With or without it, the page follows the finger and turns when it is let go more than 36 pixels away (`pull`). The focus fades while the page is moved and comes back where it lands, and when it turns the one of the page that leaves fades with it (`glow_`, `left_`).

### Name bubble

`Bubble` (`ui/bubble`) shows the name of the focused game. It appears after 0.4 s, growing out of its dot, contracts when the focus moves and leaves after `Look::bubble_time`. The player can set whether it appears, its size, how long it stays and its delay in settings > interface > focus bubble (`Settings::bubble_*`).

It is drawn as front glass: `draw_panel` with `solid` blurs what is below it (`Canvas::frost`). Menus, the dock and alerts do the same.

### Friends in a game

`FriendsPlaying` (`ui/friends_playing`) shows the pictures of the friends and party members who are playing a game, on the left corner of its tile. When they don't all fit, the last place is a count.

- They have no panel behind them, only a rim in a dark tone of their own colour. With the glass of the theme they looked heavy. Their names were tried in the name bubble, and it was too much.
- They stay clear of the name bubble: it comes out of the right corner, and they leave room for its dot (`kNameDot`). The bubble hangs between the pictures of its own row and those of the row above, so neither of them has to move.
- Friends only send the name of their game, so the same game on two consoles shows them on both.
- In a narrow window the tiles are smaller than a face, so each friend is a dot.

### Adding tiles

An empty cell opens a popup with what can go there (`AddHome`, from `add_widget_panel.gd`). Each type is a card in its own colours, in pixel art generated once: dithered bands, scattered dots and a cat head in the corner. The game card is the largest. Types that are not available yet (folder, achievements, cat) show a small clock and "coming soon".

- **Game** opens the library games in the same popup: a list with picture, name and console, under a search field (`Screen::typing`). The search compares only letters and numbers and ignores accents. The popup keeps its size and position. A game can be added any number of times, with no warning that it is already there.
- **Media and collections** are added empty, and their editor opens over them.

The popup shares its frame with the game editor (`draw_popup`). Once a popup is open and still, what is below it, including the glass of its panel, is generated once and kept until the popup closes or its position or look changes. A frame then only draws the content of the popup.

### Resizing and options

A tile that changes size (`HomeLayout::resize_to`) stays as close as possible to its position, using only free cells. It never pushes other tiles. Touching a size that does not fit tells the player "there is no room", and the arrows skip it. New collections and casinos are placed the same way, at 2x2. The tile glides to its new position and size (`Glide`): the growing tile is drawn at its final size and stretched, so no intermediate covers are created.

The options of a tile appear in a bubble beside it (`Menu::draw_beside`), which follows the tile and stays on the same side while it fits. Without room at the sides, as on an upright phone, it goes below or above. The options are large squares, easy to touch. They are one component (`blocks`, in `ui/menu.hpp`): its looks, its size and the way the focus moves are the same here, in the menu of a friend, in the quick menu of the dock and in the actions of a file. Size opens a grid in the same bubble (`Menu::Sizes`), where the last cell of the new size is chosen (for a divider, its length). Sizes that do not fit are faded. Back returns to the squares. The menu key closes the options and opens the main menu.

### Editing a game

The first option, Edit, opens the game editor (`GameEdit`, from `game_settings_panel.gd`). It is a popup over the home, which remains visible and dimmed behind it, not a separate screen.

- The tile is at the left, large and floating, in its own shape, with its labels. On narrow screens it is at the top.
- The parts are icon tabs: settings, look, achievements and about. The rows of the selected one are below them. Features that do not exist yet are shown in place and marked as coming soon.
- Everything is easy to touch: what can be pressed is around 30 canvas pixels tall, the least that is comfortable with a finger on a phone. Less room shows fewer rows, not smaller ones.
- The preview is always the tile. It only changes while a picture is chosen or framed, to that picture in the shape of its place.
- The pages of a row (pictures, framing, sounds, the game in iiDB) have a header with their name and a button to go back, in the place of the tabs, so nothing else moves. Their actions are buttons below the preview. With a finger, the hints of those pages are hidden, since they would repeat the buttons.
- In the gallery, the first touch on a picture only previews it. Touching it again, or the button, uses it. The list of sounds is the same: the first touch plays it.
- "Sync save" (`CloudSaves::sync`) looks at the account now and sends or brings the save of that game. Since the player asked, it also brings back one that was deleted here.
- The cloud save and the achievements are of the game, so they are the same from a tile and from the library.
- Icons shared with the settings are in `mask::` (widgets).
- The library opens the same editor, with the game shown as an orb.

The editor and the options bubble grow slightly as they open, without a bounce, and their glass (`Canvas::frost` with an amount) fades in. With the blur at full strength from the first frame, they seemed to appear and disappear abruptly.

### Pictures

In the look tab, "this icon" opens a gallery of the pictures the game can use (`library/art`): its cover, its iiDB media and files imported by the player, which are copied to `art/` in the data folder. The gallery shows only the pictures, and the preview at the left shows the focused one. Importing is a button in its header (Edit).

If nothing is chosen, a game uses its first picture from iiDB or LaunchBox (`Game::art`), and otherwise its cover. A PC game with none of them shows the icon of its program, read from the `.exe` itself (`program_icon`, no Windows needed; `core/windows_program` also reads the shaders of Lossless Scaling). `Game::art` is read during the scan and again when media arrives, and the screens are then redrawn. During a download (`Library::fetching`), an arc spins on the tile (`draw_loading`), and the old picture then fades into the new one (`Arrival`, which only needs the canvas of the last waiting frame).

**Framing.** The View button, from the row or the gallery, adjusts the picture. The whole picture is shown faded, with the visible part in a frame. It can be zoomed up to 4x and moved while the directions are held (`Input::holding`), smoothly and at a speed that follows the stick, instead of with repeated presses. Its zoom is also a bar, for the mouse and a finger. The result is a `Crop`: a zoom and a position from -1 to 1 of the remaining area, so any tile shape stays covered. `cover_fit` and `Canvas::fine` both accept it.

**Where the choice applies.** Each place has its own choice, and editors show only the choice of the place they were opened from:

- Each home tile has its own picture (`Tile::art` in `home.json`), so a game can be on the home twice with different pictures.
- The library has one picture per game (`art.json`, per profile: `ArtBook`, `app.art`).
- The icon of the open game on the dock is another one (`ArtPlace::Dock`, "on the dock"), and can be set from either editor. It is drawn as a fine picture over the game, because the presenter draws fine pictures after the game, as it does with the rest of the canvas.

**Loading.** Pictures are reduced to 384 pixels on the longest side, and the reduced copy is saved in `art-small` in the data folder, named after the file, its size and its date. iiDB pictures are 1024 pixels or larger, and reading them takes ten times longer.

With a window, an `ArtBook` thread reads pictures one at a time:

- Screens request in advance what they will show (`ahead`): the first page for the home, everything for the library. Anything a frame needs goes first.
- Until a picture is ready, `image` returns null. `arrived` then increases and the screens regenerate their pictures. It increases only for pictures a frame was waiting for.
- Scaling pictures to the size they are shown at is what made screens stutter as they opened. `ArtBook::fitted` keeps the results between screens (up to 8 MB). The thread also makes the ones of the library (`kOrbPicture`) for every picture it reads, and those of the pages beside the one shown on the home (`fit_ahead`, `Home::prepare`).
- What was read is taken once per frame, up to three pictures (`ArtBook::update`), not when a screen asks for a picture: a screen keeps what it drew, and would never ask again.
- While a picture is read (`ArtBook::awaits`) its game is a quiet colour, not what a game without a picture shows, and in the library it then fades in. Otherwise every game would flash on the way.
- Screens that keep things by the number of a game drop them in `reload`, since a game that arrives changes the numbers.
- The thread owns only its queue and the pictures it has read. The main thread owns the cache. Above 64 pictures, the least recently requested one that no screen is using is removed. A picture requested in this frame or the last one (`ArtBook::update`) is never removed, even above the limit. Many screens draw a copy of it, so a rescan would otherwise remove pictures that are on screen, and tiles and the wallpaper would flicker while they are read again. Media tiles also hold theirs while a popup covers them (`MediaShown::held`).
- Pictures the player has just chosen (in the editor or for the dock) are read immediately (`image_now`). Without a window, so is everything else, so scripts always produce the same image.

A game or media tile whose picture has a transparent background has no frame or panel. It shows only the picture, complete and in its own shape (`Tiles::draw_bare`). This is automatic. Tiles with a GIF are drawn every frame over the kept scene (`alive`), like media tiles. While a popup is open, what is below it is kept (`draw_popup`), so the editor signals when something behind it changes (`behind`) and the tile shows its new picture immediately.

### Media

One widget shows any visual file: pictures, GIFs, videos or a mix of them, one after another (`Media`: its files, how they fill the tile, repeat, speed and the seconds for each).

**Editor** (`MediaEdit`). Changes apply to the tile immediately, as in the game editor. The files have their own page, which uses the whole popup. It is a grid of large, numbered pictures without names. The two ways to add a file, from the games or from the computer, come first so that they are always close. The system's file window never opens by itself. The buttons at the bottom act directly on the focused file, without a menu.

Adding from the games stays in the same popup. It lists the games that have media (checked once) under a search field (`GamePicker`, the only list used to choose a game). Choosing one shows its media at a large size (`seen_of`), and files already in the sequence show their number.

Every grid used to choose pictures (here, wallpapers, game pictures, collections) is a `MediaGrid`, with the same cells, focus light, selection mark, edges and arrow.

**Detail.** Game and media tiles can show extra information (`Detail`, saved as `detail` in `home.json`; older media tiles used `caption`). Collections cannot, because their icon is only a picture.

| Level | What it shows |
|---|---|
| Off | Nothing |
| Minimal | The mark, in a square at the bottom |
| Detailed (default) | The mark and the name. Media tiles also have a progress bar per file, as in stories, which fills smoothly by partially lighting its last pixel |

- It is set in the first part of the media editor, and in the first part (settings) of the game editor when it is opened from a tile. Orbs do not have it.
- The mark is the picture the game uses in the library. For the player's own files it is a computer, and they are named "custom 1, 2...".
- Detailed needs a width of two cells, because the name does not fit in one. It is not offered on narrower tiles. A tile that is made narrow shows minimal and returns to the player's choice when it is widened.
- The mark has the same margin on every side, and its corner radius is the panel's radius minus that margin, so one fits inside the other.

**Playback.** Pictures CATui can read (`is_picture`: PNG, JPG, BMP) go through `ArtBook`, like game pictures. Everything else needs ffmpeg:

- ffmpeg is never linked. It is installed from the CATui store (`store/tools/ffmpeg`), and the system's copy is never used, so every computer has the same version. If it is missing, the player is always asked the same way (`draw_ffmpeg`).
- `catui animate`, a separate process, runs ffmpeg once per file and saves the frames in `animations/` in the data folder. The limits are 320 pixels on the longest side, 20 frames per second, 20 seconds and 128 MB. A repeated frame only extends the previous one. When the folder exceeds 768 MB, the oldest animations are deleted.
- The home reads these files as mapped memory (`MappedFile`). The first access to mapped memory reads the disk, so a thread reads the frames of the next 0.1 s before they are shown. If the disk is late, the tile keeps its previous frame. The system can free the memory when needed. A frame is copied only when it changes, in the shape of its tile (`Showing`), and is then passed to the presenter as a fine picture.
- Media tiles are drawn every frame over the kept scene (`Still`), never inside it.
- Without a window (`shot`), files are converted immediately, so scripts always produce the same image.

### Collections

A collection is a box of records (`Collection`, from `home_collection_shelf.gd`). Each record (`Disc`) has a title, a cover (a file from the computer, or the picture of its first game), a vinyl colour (`kVinyls`; the black one has a sleeve in the focus colours) and an ordered list of games. All of this is saved in `home.json`.

**On the home**, a collection is only an icon, at least 2x2, and never shows its contents. The icon is a picture chosen by the player (`Tile::art`: a file from the computer or any picture of any game in the library), or the standard collection card (`KindCards`, the same as in the add popup). `CollectionEdit::open_icon` edits it: the tile is at the left, previewing the focused picture, and the available pictures are in a grid at the right, where Ok applies one immediately. Since collections have no detail setting, the editor says so.

**The shelf** (`Shelf`) opens inside the home panel. The home gradually goes out of focus while a soft shade grows from the centre to fill the panel without a visible edge (`Canvas::glow`). The records then rise one after another as flat sleeves. The focused one is larger, with the arrow below it. The row moves on a spring: it goes slightly past its target, stretches in the direction of movement and is nudged at the ends.

- Ok on a record opens it as an album: the sleeve at the left with the record out of it, the games beside it, and the clear logo of the focused game above.
- Ok on a game slides the record firmly back into the sleeve, which shakes, and the game starts from its cover as from any tile (`Launching`). If a game cannot open, it says so immediately.
- Games missing from the library are hidden on the shelf but stay in the record, because their drive may be disconnected.
- The shelf is never a popup. On vertical screens, where the panel is short, it grows around the panel as much as its rows need.
- Its buttons are in the same place as the home's. The page indicators at the bottom move out of view while it is open, because pages cannot be changed then, and return with a slight overshoot when it closes.

**The record editor** (`CollectionEdit::open`) is only available from inside the shelf, using Edit on a record or the plus. A new collection opens directly on its empty shelf, with the plus focused. Records can only be created there, so players learn how to reach it.

The editor is drawn in the shelf's panel, as part of it. The shelf stays below it, out of focus (`Shelf::aside`), and returns to the same record when it closes. The selected record is at the left, out of its sleeve and spinning. At the right are all the records in a row, followed by the options of the selected one:

- **Title**, typed in `TextEntry`, as for a new profile.
- **Cover**, chosen in the same grid as the icon: pictures of its games, a file from the computer, or a picture of any game in the library (`GameMedia`, limited to what a game can use, so no videos).
- **Colour.**
- **Games**, in an ordered grid. The option to add one comes first and opens the library list with its search field.

**Performance.** The sleeves are generated once per size (`Sleeves`, shared by the shelf and the editor), and only the focused one is a fine picture. A spinning record moves its light, not its picture: the grooves are circular, so rotating them would cost time without a visible difference.

## Dock

The dock (`ui/dock`) belongs to the app, not to any screen. The menu button opens it (`Act::Menu`): Home on the keyboard, or the Xbox, PS or Home button on a controller, like the home button of a console. Esc is back, and Start belongs to the game. While the dock is open, it receives all input. Its hint is always at the left end of the bar at the bottom of a screen, inside it, with the other hints at the right (`draw_foot`), so the player always knows where it is. In a narrow home the other hints move, not this one.

It has the size, icons and colours of the Godot version: a glass capsule whose selected icon grows 1.3 times and rises out of the bar, with the screen behind it out of focus. It closes the way it opened, while the screen below already responds. The icons are shapes evaluated point by point, so their pixels stay sharp at every size while they grow.

The triggers (LT and RT; Page Up and Page Down on the keyboard: `Act::PrevArea`, `Act::NextArea`) go to the previous or next place on the dock without opening it. They skip places that do not exist, put the open game first and do not wrap around. They work only on a screen at rest: not in a game, where they belong to the game, nor while the screen has something open (`Screen::busy`). SDL has no button for triggers, so a press is detected when the axis passes the halfway point.

Achievements is on the dock, as in the Godot version (see [RetroAchievements](#retroachievements)).

The icon in focus grows and the others move aside for it, so the gap between them stays the same. The bar already has room for it and never changes width. Its size is a setting (interface, "dock size"), kept per device and larger on Android, where it is touched.

### Pausing a game

In a game, the dock works as the pause menu. The game stops and stays in place on the window. It is the real game, not a screenshot: for a core or a standalone program, its last frame remains below the canvas, with its screen filter, so changes made in the panel are visible immediately. The dock blurs the area around the game, opens the hole over it again (`Canvas::reopen`) and darkens it like the rest.

The picture of the open game is the first place on the dock (`Screen::open_game`). Ok returns to the game. Edit opens its quick menu above it (from `quick_menu.gd`): load, save, restart, settings and close. Left and right do not close it, only Back does. The menu is made of glass, rises 9 pixels in 0.2 s and shows its actions as squares (`blocks`). The game provides them (`Screen::game_menu`).

Going to another place keeps the game paused in the background (`App::leave_game`, `back_to_game`). Only one game can be open, so starting another closes it (`drop_kept_game`). The player is asked first (`SwitchGame`, `ui/switch_game`, by `Launching`, so from any screen). Starting the one that is open goes back to it. A game of the party doesn't ask.

## Game panel

The settings of an open game are in a panel that belongs to the dock (`ui/game_settings`). When it opens, the dock bar slides away and the panel comes in from its side. Back returns to the same row of the quick menu.

The panel has these parts, changed with the page buttons on a track of icons where the current one is wide, coloured and named:

- **Screen**: how the game is displayed, and the filter.
- **Emulator**: every option declared by the core, or the ones CATui sets for a standalone emulator, in groups, with the video ones first.
- **Lossless**: frame generation.
- **Stats.**
- **Panel**: side, opacity and blur, saved in `Settings::game_panel`.

It opens on the last part used. The rows are in groups, each in a darker box. Two lines below them describe the focused row (`GameOption::info`) and, when it applies, say that the change needs a restart.

- **Size.** The panel is as tall as its content, with a fixed top and width.
- **Text.** Each row has its name at the left and its value at the right, both wrapped in up to three lines, so nothing is cut off or has to scroll.
- **Glass.** Over a game the glass is thicker (`draw_panel`), because a game is more detailed than a wallpaper. What is blurred behind it is the game (`Presenter::draw`).
- **Preview.** Changes are visible immediately while the game is paused. `Session::preview` runs one frame from a copy of the game state and then restores it. The states of cores that draw with the graphics card are too big for that, so their game advances by that frame.

Every scrolling list fades at its ends (`EdgeMelt`). Each pixel near the end returns to what was there before the rows were drawn, including its alpha. It does not fade to the theme colour, because glass has a different colour over a game. The glass of the rows, which is drawn below the canvas, fades with them (`Glass::melt`); otherwise its edges were visibly cut. The fade is at full strength as soon as anything is hidden, because a row that is simply cut looks like a bug.

A fine picture fades by itself (`Fine::melt`), as the glass does. The canvas alone cannot hide it: it is under a panel that may be see-through, and at a scale that is not whole the picture reaches a bit past its hole, so a line of it was left at the end of the list. The presenter shows as much of it in each window pixel as the canvas pixels blended there let through.

### Core options

The options of a core are the ones it declares (`RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2`, v1 or the old variables, in the player's language if available), read in the same way as RetroArch. No list is written by hand for any core. They are stored as `GameOptions` (`session.hpp`): groups and options with their values, their default and whether they are currently visible (`SET_CORE_OPTIONS_DISPLAY`).

There are two levels, both passed to the core when it opens (`Settings::options`, `Launch::options`):

- Per core, chosen in the settings (`Settings::core_options`). Only values that differ from the core's defaults are saved.
- Per game, chosen in the game panel (`Settings::GameOwn`, by file). Only values that differ from the core's settings are saved.

In the settings, the options are on the core's page in the emulation section, with everything else about that core or emulator. Since no game is running there, `Library::core_options` gets them from a separate process (`catui core-options`), which loads the core just for this, once per scan. The page never waits for it: it says that the options are being read, or keeps the previous ones after a scan. The rows below them only appear afterwards, so the focus stays in place. A core that does not answer in 20 s is stopped. Only successful answers are kept. If it fails, because the core crashed or the program was being replaced, it tries again after 10 s, not every frame.

An option with only yes and no is shown as a switch. Text that does not fit is never cut with "...": it fades at the end (`draw_fitted`), and when focused it scrolls to show the rest, one text at a time (`fitted_turn`).

## Settings

The settings (`ui/settings`) are a separate screen, with the layout of the Godot version:

- **Top**: the title and the language. Edit opens the list of languages from anywhere (`languages()`). Languages that are not available yet are faded and skipped, with the note from the first-time setup.
- **Left**: the sections. Each is a card with a small icon, its name and a description, cut with `...` if it does not fit. The icon of the current section uses the focus colours. Sections are changed only here, not with the shoulder buttons.
- **Right**: the options of the section, under the page title and its description or path. Pages that have a card, or that draw themselves, show only the path. An option can be a switch, a value between arrows, a bar with a number, or a button that opens a subpage or performs an action. The rows of a group share a box, with the same height on every page.
- **Bottom**: the button hints.

The sections are those of the Godot version, in the same order: interface, emulation, controls, audio, saves, system (store, integrations, updates and the current profile) and about. Features that the Godot version has and this one does not yet are in their places, marked `soon`. To add an option, add one `Option` to `parts()`.

The first option of the first section is catui customs, because it is what most players look for. It has one page for each thing that can be customized (`customs()`). Its visuals page is the `LookPicker` without the language, which is already at the top. It saves each choice immediately. Up and down move through the lines of a grid and, at its end, continue to the next part. Finish leaves from any part, because going through all of them to change one took too long.

System ends with the current profile (`Option::Session`, from `settings_system_session.gd`): its cat, its name and the button to leave it. The screen then recedes into the default waves and the start screen opens, without the profile's theme. About shows the app in a card, with the computer below it (`system_info` in `core/platform`, read once).

The screen opens with the usual `Entrance`. New pages slide in from the direction of navigation: from the right for a subpage, from the left when going back, and from above or below for another section. They are drawn on a layer clipped to the panel, and their rows drop in one after another. The focus light glides between rows, and changed values move into place: switches slide, and choices come in from the side that was pressed.

## File manager

One screen for every size (`ui/files`), used in two ways: from the settings (system > files), and as the picker of files and folders for the rest of the app. `choose_file` and `choose_folder` only leave a request (`FileWanted`), and `App::pick_files` opens the picker over the screen that asked, which keeps running and takes the result with `take_chosen_file`. The dialogs of the system are only used if the player turns them on (system > external file picker, `use_system_picker`): they need a mouse and open outside of a full screen window. When one can't be opened, the file manager is used anyway. A file dropped on the window while the picker is open is taken as the choice.

- **Layout.** The places on the left (with their icons alone under `kNames` pixels, and nothing under `kSlim`), the path above, and a list or a grid. The rows are tall enough for a finger. The shoulder buttons change the place, X opens the actions, Y marks, and the triggers paste and undo. In the list, left and right move by a page.
- **Reading.** A folder is read by a thread (`load`), with what each file is, because identifying a disc reads it. Leaving a folder that is still being read doesn't wait for it. Without a window it's read at once, so scripts always give the same image. The open folder and the drives are checked every 2 seconds.
- **Games** are recognized in any folder, not only in the ones of the library: `Library::meet` gives the `Game` of a file, with its name, its console, what runs it and its media, built the same way as those of the library (`made`, `learn`). It can be opened from there, and closing it returns to the folder (`Screen::place`). Media are stored by console and file name, so a copy elsewhere has the same ones. Those of the games on screen are downloaded before the rest (`want_media`).
- **Actions** are a popup in the middle (`FileActions`), with the picture of the file over the same squares as the other menus (`blocks`), four per row, or two on a narrow screen.
- **Jobs** (`FileJob` in `core/files`): copying, moving, zipping, extracting and deleting for good run one at a time on a thread that belongs to `App`, so leaving the screen doesn't stop them. Files are written as `.catui-part` and renamed at the end, and zips are extracted to a folder apart.
- **Trash.** On Linux it's the one of the desktop (freedesktop.org), shared with every other program. Windows and Android have none that a program can restore from in the same way, so each drive has a folder with the same layout (`.Trash-...`). The library skips them.
- **Undo** keeps the last action only: files go back to where they were, and what was made goes to the trash. Deleting for good and replacing can't be undone.
- **Zip** (`core/zip`) is our own, because Android has no program to create one, and discs are too large for the decoder of stb, which needs the whole file in memory. It reads and writes streams, with 64-bit sizes. Names that would leave the folder are cut (`safe_zip_path`).
- **Grid.** Games are the same 3D things as in the saves screen. The rest are sprites made by `art/tools/make_files.py`, with the picture and the icon drawn over them. A folder shows two of the pictures inside.
- **The library** is read again when the screen closes, if something changed in a folder of games (`App::files_changed`).

## Library

The library (`ui/library`) has three modes (`LibraryMode`, per profile), chosen in settings > interface > catui customs > library (`ui/library_page`), over a preview that moves by itself. It has drawings instead of games (`placeholder`), to show the shape of each mode:

- **Classic**, the default: the two views below, which follow the Godot version (`library_surface.gd`), with its measurements halved for the canvas.
- **Accordion**: the focused game is open, with its banner, logo and facts, and the others are strips of their covers. As a card opens, its banner pushes the cover to the side. They are never blended, because a finger can stop halfway.
- **Horizontal**: a row of square covers over the art of the focused game, which takes the place of the wallpaper (`CoverRow::scene`, a `Backdrop`), so it's sharp and the glass of the panels shows it. A game without a banner has its cover there, out of focus. Its name and facts are below it, without a box.

The last two share `CoverRow` (`ui/cover_row`), which only draws the pictures. Left and right move and the row goes round, except when there are too few games to fill it. They have a search but no second view. At rest the row is kept with the background (`Still`), because drawing it again every frame cost three times the limit; only the focused cover of the horizontal mode floats. Classic shows the games in one of two views:

- **Honeycomb**: orbs around the focused game. Those further away are closer together, smaller and fainter at the edges.
- **List**: cards with the art of each game (`Game::banner`, the widest scene of its media, or its cover out of focus) fading into them. The focused card opens to show the whole banner and the others make room for it. Only the open one loads its banner at a larger size (`kBannerPicture`), once the focus rests on it.

The view button (`Act::View`: Space, or the View, Share or Minus button) switches between them. It does nothing on screens with a single view, so that only Ok opens a game. Every game moves and changes shape to its place in the other view in 0.64 s.

Both show the time played, the last time and whether the save is in the cloud: beside the title in the honeycomb, on each card in the list. Narrow windows leave out what doesn't fit.

**Time played.** `PlayLog` (`library/play_log`, `played.json` per profile) counts the time a game is running, not the time it is paused behind the dock. It is saved every minute, so a crash loses little. A game that opens in another app (Android) is counted from when the player leaves until they return, up to 6 hours, because CATui can't see when that app was closed. Games from Steam show its own count if it is higher. The log starts with the dates of the existing saves, read once per profile.

The title and the categories (Q and E, wrapping around) are at the top, and the buttons at the bottom. The panel is opaque, as in the Godot version, with the blurred art of the focused game inside it, which changes in 0.48 s.

**Movement.** A spring moves the camera, with a push against the direction of movement. The orbs float and the focused one breathes. When the focus arrives, the orb pops and squashes and its neighbours make room. Games gather around the focused one when the library opens and fly away from it when it starts.

**Drawing.** An orb is a pixel art ball: the cover in a circle, under shading kept for each size (flat steps, a one-pixel outline and a shadow). Orbs at rest use kept pictures. During a view change, each ball is generated once and only scaled. When a frame finds a missing orb picture, it generates all the missing pictures that are about to be visible, on a few threads that finish within that frame (`make_pictures`). Generating about forty of them at 0.6 ms each used to take up the frame in which the library opened.

Only the directions move the focus. Back does nothing here, because only the dock moves between places. A game returns to the screen it was started from. Code shared with the home, such as tiles and the launch animation, is in `ui/tiles`.

## Profiles

There can be up to 5 profiles (`core/profiles`). Each has a name, a cat (`fur`) and a background colour (`color`, using the palettes of `draw_avatar` in widgets).

### Start screen

The boot sequence leads to the start screen (`ui/profiles`), with a card for each profile and one to create another. Its cover is a drawing by a friend of the project, shown still and as a fine picture (`Canvas::fine`), and it fades into the panel colour behind the title.

Choosing a profile loads its look and language (`App::use_profile`) and opens its home, which shows its avatar. The start screen fades out into the background colour of that profile (`theme_of`).

Theme and look belong to a profile. Screens outside one (`Screen::outside`: boot, start and first-time setup) use only the defaults. `App::tick` makes the change (`Settings::wear`) when moving between the two kinds of screen, so no screen has to handle it. Outside a profile, `Settings::save` writes only the settings of the computer. `config.json` is also the file of a root profile, so it is read again before it is written for anything else, and the look of that profile is preserved.

### First-time setup

If there are no profiles, the boot leads to the first-time setup (`ui/welcome`), guided by the cat. It introduces each step in a speech bubble, letter by letter, and hops into it. Each step comes in from the direction of navigation:

1. Account: sign in, make one or go on as a guest (`AccountPage`). Who signs in to an account they already have skips all the other steps and goes straight to the home, because their name, cat, settings, home and page come from the account.
2. Language and look, which change immediately (`LookPicker` in `ui/look_picker`, also used in the settings). It has a line for each part, and they open one at a time: language, light or dark theme, glass, panel colour (`tints()`, saved as `Settings::tint`), focus colour (`focus_colors()`), corners (`corners()`, both part of the Look) and the [pages of the home](#pages-side-by-side). A small preview of the home is shown beside them. Each list is in `ui/app`, and adding a choice takes one line there. `Tint::depth` is how much of the colour goes into the backgrounds and panels: the purples use more than the others.
3. Name, for guests. It uses `TextEntry`, with an on-screen keyboard for controllers and system input for keyboards (`Screen::typing`, `Input::typed`).
4. Cat, with a random one suggested each time.
5. Whether Discord shows what is played.
6. The finished profile, with its cover and the choices made. The cover (`ui/banner`, `Profile::banner`) is the drawing or a two-colour pixel art sky with a pattern, chosen with left and right.

A profile created from the start screen goes through the same steps, without the welcome. If it is cancelled, the previous language is restored. Nothing is saved until the last step.

An installation from before profiles existed becomes one profile, `root`, and its files stay where they were.

### The guide

The guide is the 3D cat of CATui, converted to pixel art. Its sheets are made from the animations of the model, with 8 rendered pixels for each pixel of the art:

- `sprites/catui_pet/guide`: the first half is the cat at rest (`Parado`) and the second half is the cat talking (`Falando`), shown while the bubble is being written. Both halves have the same number of frames.
- `sprites/catui_pet/run`: one cycle of the run (`Correndo`), facing left.

The first time, the setup opens with an introduction. The screen is empty for 1.5 s, and then the cat runs to the middle at a constant speed: its own width per cycle, at 13 frames per second. It says a few lines (Ok continues, back skips) and runs to its corner, on the same floor, where the steps appear. The cat has the same size everywhere (`Canvas::frame` with a whole-number scale). Bubbles pop out of it and shrink back into it.

The sounds of the setup, like the other interface sounds, are 8-bit effects made in the Orbitrei project "CATui sfx":

- `sfx/step` for each footstep, `pop` when a bubble opens and `appear` when the steps come in.
- `sfx/profile` when entering a profile, chosen or just created. It replaces the confirmation sound: two soft notes a fourth apart (A and D, the key of the home music) and a quiet chord that continues as the home opens (2.2 s; the clips "Profile touch", "glass" and "bed").
- `sfx/meow` for the cat's voice, a short synthesized cartoon meow, a voice shaped through the sounds m, i, a, u. It repeats while the text is being written, with a pause in between and a pitch that depends on the word.

### Profile page

The profile page, on the dock, is a one-page home below the profile's header (`ProfileHead`), which has the same width as the tile panel: the cover fading from the panel colour, the cat inside its ring, the name, the phrase, the tags and the level.

The tags (`ui/badge`) are the only part the player can't change: they come from the server (`FriendsLink::Card`, `Friend::tags`), which only takes them from its owner, by `npm run tags` in catui-server. An id this version doesn't know is not drawn, so new tags can be given before everyone updates. "My tags" in the F8 party tab shows them without a server.

It is the home itself (`ProfilePage` derives from `Home`, in `ui/home`), with the same tiles and the same `HomeLayout`, saved in `page.json` with the phrase and the colour (`PageLook`). Tiles are added and arranged in the same way. The first version was a scrolling page with its own type of blocks, which meant a second system to learn and maintain.

Only the differences are implemented there:

- The page is for display, so nothing is focused, empty cells are hidden and games do not start. Edit (arrange) focuses the tiles, where Ok opens their options, and back leaves.
- Tiles that only make sense when used (collections and the casino) cannot be added.
- The buttons are in the footer, under a line, not in a panel over it.
- The page colour (`PageColor`) is one of `tints()`, drawn over the wall or wallpaper and solid at the top.

The profile itself is edited in a popup (`ProfileEdit`), which uses `AvatarPicker` and `CoverPicker`, the same components as the first-time setup, and `AccountPage` for the account name. In both pickers an imported image has its own place, before the one that imports another. There is only one: importing again replaces it, and Edit removes it.

Text (`ui/words`) and dividers (`draw_divider`) are regular tiles, also available on the home. A divider is a horizontal or vertical line without a box, of any length. It is changed in its options and has nothing to open.

### Song of the profile page

The player composes a song for their page in the profile editor (`TuneEdit`, `ui/tune_edit`), and it plays when they or a friend open that page. Only its code is stored and sent, never audio: every computer has the same synthesizer.

- It has to be fun for someone who never made music, so there is nearly nothing to configure. The first version had sharps, note lengths, bars, tempo and a sound for each voice, and looked like a program for musicians.
- `Tune` (`core/tune`) has four tracks of 16 large steps: a square wave for the melody, a plucked guitar lower than it, a triangle wave for the bass and noise for the beat. The melody has the 8 notes of the major scale, and the guitar and the bass two octaves of it, so it's hard to sound wrong. A second page of 16 steps only plays if it has notes, instead of the player choosing a length.
- A note followed by an empty step lasts for both (`Chip::step_on`).
- The key moves the whole song (`Tune::shift`), so songs with sharps are possible while the notes stay the same 8. It's a row of piano keys under the tracks.
- `Tune::code` packs it into a text that starts with `catui-`, usually about 40 characters and never more than 100. The code has a version and a checksum, so a damaged one is no song instead of a wrong one. Version 2 added the guitar, the lower octave of the bass, the key and more speeds. A song without them is still written as version 1, for friends with an older CATui. It can be found inside any text, and has no characters that chat apps use for formatting.
- The editor is a small popup where the focus rarely has to leave the notes: the triggers change the key (`Screen::takes_areas`), the shoulders the page, and play, speed and clear have a button each (`TuneEdit::button_of`). Send and paste are C and V on a keyboard (`Input::copies`), and with a gamepad they are chosen in the row above the notes. Holding Ok on a note and pressing up or down changes its pitch, like dragging it with the mouse, and a press alone removes it. Send opens `FriendPicker`, where copying the code is the first row.
- `Chip` (`audio/chip`) plays it, on the audio thread. The synthesizer is part of the format: changing a sound changes the songs that already exist.
- `Mixer::tune` lowers the music the same way as a game sound, and follows the music volume. It receives the whole tune every frame, so changes are heard while it plays, without starting over.
- It doesn't play over a game on the screen.
- A page with a song has a tag beside the name (`draw_tune_tag`): a creature for each track, the ones of the editor, jumping with the notes that are heard (`Mixer::tune_at`). A higher note is a higher jump. With reduced motion they stay still.
- The editor saves every change. Clearing the song or using another code can be undone until another note is placed (the clear button becomes undo), so neither asks for confirmation.

### Level and experience

`Badge` (`ui/badge`) shows the cat inside a ring that fills clockwise from the top with the experience of the current level, and the level number in the bottom right corner. It is a separate component so that games can also show it. For now it is hidden there, and will appear when experience is gained.

`Profile::xp` is the total experience. `level_of` calculates the level from it, and each level needs 50 more than the previous one.

When the ring completes, the badge shakes slightly and flashes, eight sparks fly out and the number pops, with `sfx/levelup`: a short, quiet 8-bit arpeggio from the Orbitrei project "CATui sfx". When the badge is first shown, or the profile changes, it displays the current value without a celebration. Only levels gained while it is visible are celebrated. The digits are a custom 3 by 5 mask, so the number is centred to the pixel. F8 has a tab to add experience.

### Deleting a profile

A profile is deleted from its own settings (system, current profile: `App::remove_profile`). A popup says how many saves will be deleted and requires Ok to be held until its button fills.

Only the profile's own files are deleted: its folders in `profiles`, in both the settings and the data. A root profile has no folder of its own, so its `home.json`, `art.json`, `played.json`, pictures, `saves` and `states` are deleted. Covers, media and imported files are shared by all profiles and are kept, so that nobody has to download a picture twice. A profile only records which ones it chose (`art.json`).

## Saves

The saves screen (`ui/saves`, in settings > saves) shows every save of the current profile, whatever created it (`library/saves`).

### Cores

A core has battery saves and clocks (`.srm`, `.rtc`), and quick saves in three slots. The slots are chosen in the quick menu of the dock, where load and save open three cards in place, each with a preview of its content, as in `quick_menu.gd`. When saving, the focus starts on an empty slot, or on the oldest one if all are used.

Quick saves are available only for cores whose states are reliable, and never for standalone emulators.

Battery memory is written when it has changed: when pausing, when leaving and every 10 seconds. Files are written under a temporary name and renamed, so a power cut leaves the previous one intact.

### Standalone emulators

A standalone emulator writes its saves where it always does, but that place is a link to the profile's folder (`settle_saves`, run when a game opens and when the saves screen opens). Nothing has to be configured in the emulator, and two profiles never share a save. Saves that were already there go to the first profile that uses the emulator. They are moved whole and never deleted.

The location used by each emulator is documented in `saves.hpp`, based on its source code. How each part works, and how to add an emulator, is in `library/saves` and `library/emulators`.

### Matching saves to games

A save is matched to its game by the number the console gives to the game (`console_number`), read from both. If the game is not in the library, the save describes itself with the PARAM.SFO of the PS3 and PS4, the icon.sys of the PS2 or the meta.xml of the Wii U.

PS2 memory cards are read directly. A save is removed as the console would do it: its clusters are freed, its entry is removed and the error correction codes (ECC) of what changed are recalculated.

Saves are deleted only by holding Ok (`HoldAsk`, also used for profiles), and not while a game of the same console is open.

### 3D objects

Each game is shown as an object of its console (`gfx/model`): a cartridge, a disc or a memory card, with its picture. A model is made of flat layers with thickness, defined in code and drawn with one ray per pixel. A layer can be:

- solid;
- transparent, such as the shell of a card, in the main colour of the picture (`tint_of`);
- a disc mirror, whose rainbow depends on the angle between its tracks and the light.

There are no meshes and no graphics card involved: the objects are small and made of whole pixels. Those at rest are kept, and the one that turns is redrawn 30 times per second, not every frame. Objects specific to a game, as on the PS2, are planned, and each will be another `Model`.

In the list of saves of a game, each one shows its own picture: the screenshot of a quick save, or the icon of a PS3 or PS4 save. Otherwise it shows the art of the game, or its small object if the game is not in the library. It never shows a plain colour or a badge, since the name already gives the type.

## RetroAchievements

`Achievements` (`library/achievements`, `app.achievements`) has the account of the profile, which games have achievements and the ones earned while a core runs. The rules, the requests and the format of everything belong to [rcheevos](https://github.com/RetroAchievements/rcheevos), which is in `third_party`.

- **Nothing waits on the network.** rcheevos asks for each request through a callback, and it goes to `catui_party achievements` (`core/achievements_net`), a program of its own. The answers arrive in `update`, on the main thread, so rcheevos is never used from two threads. The program closes after 30 seconds without requests, and it still sends what it was asked when CATui quits.
- **The password is used once.** Only the token is kept, in `retroachievements.json` of the profile, which only the player can read. It is never sent to the account of CATui.
- **Identifying the library.** A game is a hash of its file (of the main program in it, for a disc), made in a worker and kept with the size and time of the file (`achievements/games.json`). The list of hashes of a console is asked for once a week, and how many were earned each time CATui opens. This only happens without a game open.
- **Memory.** The core gives its memory to `Session::share_memory` and `Session::peek`. rcheevos knows how each console is laid out, and only `libretro.cpp` knows about cores. Some cores only share it after their first frame, so it is tried again once the game is loaded.
- **Which cores.** `runs_on` is the list that RetroAchievements accepts. gpSP, Snes9x 2010, PCSX ReARMed, and the Dolphin and Citra cores are refused there. ARMSX2 is in it as an app, and our core is the same emulator. The 3DS has no achievements yet. Their achievements would fail or never unlock, so these games show none.
- **Save states** keep the progress of each achievement in a file beside them (`.achievements`), so the state itself is still the one of the core.
- **Compressed discs.** rcheevos only reads plain images, so `hash_of` gives it the sectors of a `.chd` or `.cso` through `DiscImage` (`library/disc`), the same reader that finds the console and the saves of a disc. The CHD part is [libchdr](https://github.com/rtissera/libchdr): a reader of our own was enough for the first sectors, but here the whole program has to be read, in any of the compressions chdman has.
- **PCSX2 earns them by itself**, since it is a program of its own and RetroAchievements accepts it. Before it opens, `Achievements::lend` writes the account of the profile in its settings, and takes it out again if the profile has none. An account the player entered in PCSX2 is left alone (`FromCATui`). What it earned is asked for when it closes.
- **Cores with threads of their own.** ARMSX2 emulates at its own pace, and `step` only takes its last picture, so its memory can't be read from there: it would be in the middle of a frame, and frames would be missed or seen twice. The core calls back at the end of each frame of the game (`CATUI_ENVIRONMENT_FRAMES`, `Session::on_frame`) and waits, and rcheevos looks at the memory right there, in the thread of the emulation (`frame_apart`). What happens in it, events and requests, waits for `update`, so the rest of the class stays in the main thread. `engine_` keeps the two apart. It is only played in casual, since rcheevos doesn't know which of its options make a game easier.
- **In a party each one earns theirs**, in casual. The frames of a guest can be guesses that are taken back, and an achievement could not be, so `Netplay` only tells about a frame once it is confirmed (`Netplay::Watch`), with a copy of the memory it left.
- **Subsets** are chosen by the server, not by the program: by the file of the game and by what the player set on the site (https://docs.retroachievements.org/guidelines/content/subsets). They are all earned at once, so CATui has nothing to pick. It asks for the sets by the hash (`ask_set`), keeps them apart (`AchievementSet::parts`, each with its count, since the one of the game is only the main set), and the edit of a game opens its page on the site, where they are changed.
- **Rules of one game** are in its edit, in the tab of the achievements: whether they are on, encore, and the ones being tested (`Settings::GameOwn`, `App::achievement_rules`).
- **What is earned is written down before it is sent** (`achievements-waiting.json`, in the profile), and removed when the server answers. rcheevos tries again by itself while CATui is open. What was left from the last time is sent at the next start, with how long ago it was (`send_waiting`). The file has a seal made with the token, so a line added by hand is not sent. This is not for starting a game offline: its achievements come from the server each time.

### Hardcore

The server turns hardcore into casual for programs it has not approved, and warns the player about an unknown emulator. Approval needs six months of public releases, which is 25 June 2027 at the earliest, and following [these rules](https://docs.retroachievements.org/general/hardcore-compliance-requirements.html). Until then it is shown as coming soon (`Achievements::kApproved`), and F8 > general turns it on for trying it.

What it does, all of it asked from `Achievements::hardcore`, which is true from the moment the game opens and not only once it is identified:

- **States can be saved but never loaded.** CATui has no rewind, slow motion or cheats. Going faster is allowed.
- **Options of the core that make a game easier** leave it in casual when it opens, and can't be chosen while it runs. The list is the one of rcheevos (`Session::refuses_hardcore`).
- **Changing an option doesn't preview it.** With some cores the preview runs a frame, and that would be frame advance.
- **Pausing over and over is not slow motion.** The dock opens, but the game goes on without input until `rc_client_can_pause` allows it.
- **Turning it on starts the game over**, after a second press. Turning it off does not.
- **A script never plays in hardcore** (`App::achievement_rules`): not `catui window` with words, `shot` or the MCP.

Leaderboards only count in hardcore. In a game they come out of the player bubble when one starts and with the score, and never while it runs: a number that changes all the time was too much. In the menu they are the last filter.

In a game, only an achievement that was earned is a notification. Its progress, a challenge that starts and the count of the game come out of the player bubble (`News::what`, `News::count`), after the notification is gone. They were drawn on the corners of the game at first, and it was too much.

The screen (`ui/achievements`) has two pages: the games, then the achievements of the chosen one on the whole screen. They were side by side at first, under a large banner, and with a larger interface on a phone only one row of achievements was left. Opened from a game, it starts on the page of that game. Which ones were earned is kept in the profile, so they are right from the first moment, also without a connection. The picture of an achievement is only downloaded in colour (`draw_badge` makes the grey one): gold rim for hardcore, silver for casual.

`tests/achievements.py` and `tests/achievements_more.py` play all of it with a made-up server (`CATUI_ACHIEVEMENTS_SERVER`).

## Player bubble

The current player is always shown in one place, the top left (`ui/player_bubble`, `app.player_bubble`): their cat inside the experience ring, their name and level, the button of their page and, beside them, the friends in the party, each in their player colour (`player_color`, in the same order as the controllers).

The bubble stays visible only on the home (`Screen::player`). On other screens, including games, it slides into the same place with the dock, or for a moment when something happens to the player. Over a game it can be set to stay or never to appear (`Settings::in_game`). Other elements in that corner make room for it: screen titles move up (`above`), and performance stats and notifications move down (`under`). Showing it permanently on every screen was tried, beside the clock and then before the titles, but outside the home it got in the way.

A cat has only one mark, the status dot at its base, and so do the friends. The level and the unread count were once there too, and three marks hid the cat. The level is now text below the name, and the unread count is a bell on the button that opens the notifications.

### Player news

News about the player comes out of the bubble (`News`): experience, a new level, or a friend who arrives, leaves or opens a game.

- A panel slides out from behind the cat, which is larger than it, and covers what is beside it. It shows the message for `Look::notice_time`, rolls the next one into place and closes. Meanwhile, the friends move behind the cat.
- If the player page is open, the panel does not appear, because the page shows the news. Its sound still plays (`PlayerBubble::tell`).
- A friend who arrives is a single movement: they come out from behind the cat with the panel and, as it closes, stay and move to their seat. Before, they were seated and announced at the same time, and appeared twice.
- The bubble detects new experience by itself, by comparing the profile with its last value. Experience gained while a message is showing is added to it, and the ring fills only once it is visible.
- A new level is announced right after, in large text, with sparks and the light used for achievements.

Only one bubble is drawn per frame. The home draws it below its popups. On other screens, and over the dock, the app draws it. It is never drawn during the home's opening transition, which is enlarged and out of focus: the second bubble looked like a ghost behind the first.

### Status

`Status` belongs to the player and is saved in their settings. While a game is open, its name takes the place of the status on their page, in the colour of the status. It is the same name friends receive (`App::shown_game`), so while hidden, or with "show the game" off, the status stays.

- **Busy**: nothing from other people appears on any screen (notifications, friends), and there is no sound. Messages are kept and counted. The player's own experience and levels are still shown.
- **Hidden**: friends see the player as away, and Discord is not told what is being played (`App::presence`). The Discord switch in the integrations is shown as off, and turning it on makes the player available.

## Notifications

A notification (`ui/notices`, `app.notices`) is something to read later: a letter, a friend's invite, an update, a message, an achievement or a completed game.

New ones appear on a card in the corner chosen by the player, or in the middle of the top or bottom edge (`Settings::notice_corner`). The setting is saved as a number, so new positions must be added at the end. At most three are visible, and older ones move aside. They never come out of the player bubble. That was tried for a day, but an update has nothing to do with the player, and it kept moving the bubble.

- An achievement bursts into sparks. A completed game has more sparks, a flash, a ring and light running along its edge (`draw_light`, the focus light in gold and green, used only for this). Sparks depend only on time and are never random.
- Each type has its own sound (`notice_sound`): `friend` (a message or invite), `alert`, `achievement`, `mastery` (a completed game, a fanfare) and `notice` for everything else. They were made in the Orbitrei project "CATui sfx".
- Notifications wait until a profile is open, and all of them are listed on the player page.
- The notification of a new version of CATui (`kNewVersion`) opens the updates page, both from its card, with the mouse, and from its letter.
- **Dragging a card to a side** takes it off the screen, with a finger or the mouse. Its letter stays on the player page. The timer waits while it is held, and a short pull brings it back. A card is on top of everything, so `Notices::hold` gets the press before the spots, the buttons on the screen and the game (`Input::take`, `Input::top_areas`), and nothing behind it reacts.
- They last while the app is running. Saving them is added once it is needed.

An alert (`App::alert`) is different. It is a brief response to what the player has just done, such as "no saved state". Only one is shown at a time, and it disappears quickly.

## Player page

The player page (`ui/player_page`) contains everything related to other people. It opens with the button drawn beside the bubble (`Act::Notices`: N, or X on a controller), wherever the bubble is visible: on the home, and on any screen with the dock open, including a game, where X does not belong to the game at that moment.

### Layout

It is almost as large as the screen and has three parts, like the friends list in Steam's Big Picture: a rail with its sections, where a dot marks news; a list; and the content of the selected item, which is the largest. It was first a small page in the corner with tabs, without enough room for a chat or a full letter.

The content part opens over the screen, with a spring, only for a letter or for something the player has entered (a conversation, the party settings), never for a row that is just focused. Otherwise the page is a bar at the side. When the content part was always open, it was a large empty area explaining buttons.

The shoulder buttons change section from anywhere, and left and right move between the rail and the list. On narrow screens, a chat replaces the list when it is opened.

### The list

From top to bottom, the list has:

1. The player. The ring shows the experience, so it is not repeated in text.
2. The available actions: create a party, join one and add a friend, each a tile with its icon. They are always visible, however long the list is. In a party they are not needed: the code is on the ticket, and a friend is added from the title of their list. Adding a friend was once the last row, below every friend. On a controller, each has its own button, shown on it, that works from anywhere on the page, because moving to them was slow.
3. People who are calling.
4. The party, on one card. Its members are small, with a head and a line in their player colour, in the order of their numbers. The player is one of them, with the tag of the host if they lead, but can't be focused, because there is nothing to do there. The selected one is larger, with its frame and its game.
5. Friends, in two sections with their counts. The triggers move between sections.

Details:

- The party code is only on the ticket (`PartyLobby`), covered until the player presses the stub or its button, and covered again when the page closes, because many people stream their screen. It can't be focused: with it in the way, going from the mode to the button to play took longer. Nothing copies it: it is short enough to read and type, and a button for it on the row of the party only confused.
- What a friend is playing is shown with the picture of the game, if the player also has it (`draw_game`), both in the list and above a conversation.
- Everything in the list has the same, almost solid surface. Light tints of each colour over a wallpaper looked like loose pieces.
- The selection follows a person, not a position in the list (`key_`), so people who arrive or call move the rows without changing it. An invite once closed the chat this way.
- A letter that has been fully visible for a moment is marked as read.
- Friends are drawn without an outline around their pictures, because at that size it took up a third of the picture.

The status is in the options, the third section of the rail, with what the player accepts from others (`Settings::refuses`): friend requests, party invites, showing what they play, and direct connections to their computer. This is sent with the account card, so it is the same on every computer. The server enforces it and tells only the person who asked.

### Actions

- Ok on a row enters it. On a friend, it opens the conversation. Only Ok does this, never a direction, because right used to call people by accident. Leaving is only by Back, for the same reason: left at the edge of the ticket or of a chat used to close it.
- Everything else that can be done with a row is in a menu beside it (`Menu`: invite to the party, remove, by holding), always opened with Edit. No other button does the same.
- The menu of a friend also opens their profile page (see below), and so does clicking their name above a conversation.
- Leaving the party is a separate row, the last one on its card and always visible. Ok asks for confirmation.
- Ok on a friend request or party invite opens the menu, to accept or refuse. A single press does neither.
- Each friend has only one call at a time, the latest (`Notices::push`), and calls are at the top of the list.
- A button has only one meaning on the page and is shown only where it works (`roams`). The buttons of the page (sections and actions) work on the rail and the list. Inside a conversation, a choice or a menu, all buttons belong to it.
- After a party is created and its game chosen, the ticket stays open, on the button to play. It used to go back to the list, for the player to invite someone, but it looked as if everything had closed. A friend who has been invited shows it on their row for a minute, or until they join.
- The friend whose conversation or page is open keeps the light of the focus on their row, fainter (`kOpened`). Holding a friend opens their options from anywhere on the page.

### Conversations

There is one conversation for the party, which ends with it, and one with each person (`Party::chat`, by `Friend::key`). None is saved, on the computer or on the server.

In a party, the page opens on its conversation. With a keyboard, the player can type immediately. When opening the chat took three presses, nobody wrote in it. Enter sends, and Esc goes back to the list and then closes the page, one step at a time. With a controller, the player opens the on-screen keyboard or sends a ready-made quick message. With a finger, a tap on the field opens the keyboard (`Input::without_keys`). Text is typed in `TextEntry`, which takes the place of the chat's footer and moves the chat up.

When the page is closed, the bubble shows who wrote and what, unless the player is busy.

The code of a song (`Tune`) in a message is shown as a card, with buttons to play and copy it (`PlayerPage::draw_song`). It's still sent as text, so it needs nothing from the server. `Party::hear` finds it once and keeps the rest of the text (`Said::words`).

- Up and down go from one song to the next, and scroll when it's too far (`move_chat`). Down after the newest one goes back to the text field. If there is something written, they only scroll, so the text isn't lost.
- Only one song plays at a time, in a loop, until it's stopped or the conversation is closed.
- With a controller nothing can be pasted, so the player's own song is the first quick message.
- The mouse wheel and the right stick scroll without changing the focus. A song that leaves the visible part loses it.

### Choosing a friend

`FriendPicker` (`ui/friend_picker`) is the list used whenever something is sent to a friend, starting with a song from its editor. It's one component, like `GamePicker` for games, so every screen that shares something works the same.

- Friends who are here go first. The others are shown faded and can't be chosen, because the server doesn't keep messages for them.
- A row on top can do something else, like copying the code, and another one is the whole party.
- The list stays open after sending, with a tag on who already received it, so it can be sent to several friends.

### Profile page of a friend

It opens in the content part, like a conversation (`ui/friend_page`): the cover, the cat, the name, the phrase, the level, what they are playing and the tiles they arranged, over the colour of their page. It is only for display. Ok goes to the conversation. It also works while the friend is offline, because the page is on the server.

### Testing with simulated friends

- The "friends" tab in F8 adds simulated friends to the list (`ui/pretend`), with different profile pages made from the library, so everything can be tried alone and without a server, including being invited to someone else's party. Messages to them never reach the network (`FriendsLink::order`), and the party exists only on this computer.
- The "party" tab in F8 and the `party` command create simulated friends (`App::fake_party`) who join, leave, call, talk, play and are busy. `status` changes the status.
- The `notify` command sends a letter from outside (`catui call notify`, or the script word `notify:mastery`). The "notice" tab in F8 sends each type, five at once, or a long one.

## Party

A party (`core/party`) has at most four members, including the current player, as in the Godot version. Members keep their seat until they leave.

The party is one row of the list, with its mode and game below its name. It opens a page with two tabs, the chat and how the party plays. They were two rows at first, and it wasn't clear that both were the same party. Tab changes between them, because Q and E are letters while the player types. The tabs and their button are only at the top, always in the same place: the button was also in the hints, where it moved from one tab to the other, and a finger had to look for it. Everything has the same place in every mode, and for the leader and the others. With a controller the shoulders change the tab, the d-pad the mode, and the buttons that choose the game and play work from anywhere on the page and are drawn there.

How the party plays (`PartySetup`, `Party::setup`) is the mode and the game (`GamePicker`: in a shared game, only those that run on a core). They are a ticket (`PartyLobby`, `ui/party_lobby`): the art of the game, the mode, and on the stub the code of the party, one letter under the other, with its seats. The code is covered until the player shows it. The mode has its drawing (`draw_sign`) inside a mosaic with a pattern of its own (`draw_tile`), whose tiles turn around when it changes, so there can be any number of them: a mode is a row in `kModes` and those two. It's used once it stays there for a moment (`kWear`), or passing by would change it for everyone. The ticket has the same colors in every theme, like something printed. It is asked when the party is created and can be changed at any time by the host, who is the member who has been in the party the longest. The server decides who that is and accepts changes from nobody else. The other members see each change and are told in the chat. Instead of the choices, they see who the host is, and Ok only repeats it. The host has a HOST tag (`draw_tag`, like the console tags) everywhere: in the list, beside the player and on their controller position.

There are three modes. The server stores the number, so it has to know a new one before it is released (`clean_set` in catui-server).

- **Local co-op**: everyone shares one game, with the controllers of all the members connected to it. See [Shared games](#shared-games).
- **Grid**: everyone opens the same game, plays their own and sees the screens of the others. See [Grid](#grid).
- **Online**: the game's own multiplayer. It is not implemented yet and only has its place in the menu.

## Shared games

In a shared game (`Netplay`, `src/session/netplay`), every member runs the same core and the same game, and everyone's input goes into it.

### How it stays in sync

The host's game is the reference, and it never waits. Guests send their buttons, and the host sends everyone the state of every controller for each frame. Everybody plays the same frames with the same input, so the game stays the same, and nobody can stop it for the others.

Someone who joins midway receives the complete state once and continues from there. So does anyone who loses sync: every two seconds, the host sends a checksum of its memory. It takes two wrong ones in a row, because some cores (Genesis Plus GX, mGBA) differ for a moment after loading a state, and more each time a new state doesn't help. The guest keeps playing until the state has arrived, and the host compresses it in a thread.

**Ahead of the host**, with a direct connection:

- The guest runs ahead of the host by about the ping. Each input is tagged with the frame it is for (`i`) and arrives just before the host plays that frame. Their own buttons respond immediately.
- The buttons of the others are predicted: they stay as they were. When the frames of the host arrive (`g`) and a prediction was wrong, the guest goes back to the snapshot of that frame and plays again from there (`settle`), without sound. Only guests do this. The host never goes back.
- How far ahead is measured, not calculated from the ping: the host says which input it already has with each frame, and 97% have to be on time (`missing`).
- Playing frames again has to fit in a frame. The cost is measured, and it sets how many can be predicted (`most_`). If the host is farther than that, the guest's own buttons get a few frames of delay (`delay_`).

**Behind the host**, in the other cases: through the server, where every message counts, with a host of an older version, or with a core that can't go back. That is one that draws with the graphics card, is too slow, or doesn't play the same frames again from a snapshot (`try_rewind`, tested when joining; losing sync again right after getting a new state also counts). The guest plays the frames of the host as they arrive, and keeps as many of them waiting as the connection needs.

In both, the guest follows the pace of its own screen, like any game, and corrects it when needed: by a whole frame if the screen runs at the speed of the game, otherwise by going slightly faster or slower (`speed`). Following a clock of its own with a small buffer showed 5 to 15 repeated or skipped frames per second, even on the same network.

A rejected alternative: everyone equal, each waiting for the others. One bad connection would affect everyone.

### Rules

- Players are numbered in order of arrival (`player`, from the server), and the host is the first. When someone leaves, those after them move up. This happens in the host's frames, so it happens for everyone at the same moment.
- If the host leaves, the next member continues the game from where it is on their computer (`take_over`), and the others follow them.
- The host's core options are used, and they cannot be changed during the game.
- The battery memory comes with the state, and guests do not save it.
- Everyone needs the same file (`rom_mark`), whatever its name.
- A SNES game with more than two players uses the multitap, for everyone (`Session::seats`).
- The dock and other screens do not pause the game.
- If the host chooses another game while they play, it changes for everyone. The open one is closed (`App::close_games`), including a game of the host's own when the party game starts. A guest who is playing a game of their own is only notified and can join when they want; that game is not closed.
- Only cores with complete states are supported (`can_save_state`).

### Ping

`App::ping_of` is the only source of the ping of a member, for the party over the game and for the seats of the player page. It is always the round trip between that member and the host. The row of the host shows the player's own.

- A direct connection measures it (`core/direct`).
- Through the server, where every message counts, the host estimates it from the age of the last frame a guest confirmed (`Netplay::heard_pads`), without sending anything more.
- Guests are not connected to each other, so the host adds everyone's ping to the checksum it already sends (`mark`). Versions that don't know it ignore it.
- After 1.5 seconds without anything, a member counts as lost (`kLost`).

### Direct connections

Input goes directly between the computers (`core/direct`: UDP, in `catui_party`), which find each other through the server. A round trip to the server takes 97 ms from Brazil, which is too much for this, so the server is used only when no direct connection opens.

A direct connection over the internet reveals each player's IP address to the other. It is therefore used only between friends, and only if the player has not turned it off (`Settings::refuses`, `App::say_net`). With anyone else, only local network addresses are shared, tried and accepted (`Direct::at_home`): the connection is direct on the same network, and goes through the server otherwise. Every message counts there, so guests who need the same frames receive them in a single message. No connection is opened before a game starts.

`CATUI_DIRECT` changes this for tests: `off` uses only the server, and `here` skips the external request for the public address.

## Grid

In the grid (`PartyGrid`, `src/ui/party_grid`) the host opens a game and it opens for everyone, but each one plays their own: only the pictures are shared. It uses the same messages as a shared game (`Netplay::Start::own`), and also reaches who joins later. Since nothing has to stay in sync, every kind of game works, with any core. The same file is preferred, and then one with the same name. Whoever opens another game is still seen. The player's own screen is larger, with those of the others beside it, all the same size (`grid_places`). In portrait they are below it. A setting makes all of them equal instead (`PartyLook::equal`, in the party tab of the game panel): two side by side, three with the first one alone on top, four in 2 x 2.

Every screen has the same shape, between those of the open games, or a GBA next to a SNES would look smaller. What a game doesn't fill has a soft light with its own colors instead of black bars (`PartyGrid::glow_from`). There is no grid while a shared game is open.

- **The pictures go directly between the players**, with the same connections and the same rules about IP addresses as a shared game (`App::say_net`). They are sent with `!`, which `catui_party` drops if there is no direct connection, so they never reach the server by accident.
- **Through the server there is only a photo** (`LiveEncoder::still`), three per second at most, because every message counts there.
- **Nothing is sent to someone who isn't looking.** Each member tells the others when their grid is on the screen (`#w`). Versions without the grid never say it, so they don't get anything either.
- **Whoever hides their game** (`kNoGame`, or the hidden status) doesn't share its picture.
- There is no sound of the others.

The codec is `gfx/live`. A video codec would need ffmpeg or the hardware of each system. A picture is at most 480 x 272, so those of consoles are sent at their own size.

- Only the blocks that changed are sent, and every packet can be decoded alone. There is no motion compensation: with it, one lost packet would be seen until the next full picture. Here all blocks are sent again every 3 seconds anyway.
- It takes up to 350 KB/s for each viewer, when everything on the screen moves. If more doesn't fit, the quality goes down first and then the frame rate. The viewers report how many packets were lost, and the worst connection decides for all of them, because everyone gets the same packets.
- Encoding and decoding run in a thread. Each takes about 2 ms per picture on a PC.
- A game on the graphics card is scaled down there and read a frame later (`Presenter::peek`), so nothing waits for it. Games shown under the window on Android (`Frame::below`) go back to being drawn by CATui while the grid is visible.
- On the canvas they are fine images with a `stream` number, which share one texture instead of using a new one for each picture.

`tests/grid.py` plays it with three instances, and `tests/live_sim.cpp` measures the codec with lost packets.

## Party over a game

While a game is open, the party members are stacked at a side of the screen (`ui/party_overlay`, drawn by `Play` above the stats): a photo in the colour of the player, and during a shared game a small balloon beside it with the signal. That balloon grows with what they say, or with the name and the ping while the mouse is over it, and the signal stays in its place. On the photo, the signal hid part of it. Names and pings were always visible at first, on a panel for each member, and it was too much over a game. What they say comes out of their photo in a balloon. `PartyLook` has the options, in the party tab of the game panel (`"party_overlay"` in `config.json`). While that panel is open the stack stays visible, to show the changes.

- **One place for each thing.** An event of a member goes to their balloon or to the player bubble, never to both (`PartyOverlay::take`, asked by `PlayerBubble::tell`). Private messages always go to the bubble. While the stack is visible, the bubble doesn't show the friends. With the dock open, it is the opposite.
- **Typing.** A key (`Act::Chat`) opens a field in the player's own balloon, and Enter sends it to the party chat. The game goes on: the gamepads keep playing (`Input::pads_play`), and the keyboard only returns to the game once its keys are released (`Input::muted`), or Enter would also be Start.
- **The key is shown** below the photos, until the player's own photo takes its place. With a gamepad it's the button of the dock.
- **From the dock**, where the game doesn't need the controller, View opens a sheet with the on-screen keyboard in place of the bar (`draw_sheet`). Its button is beside the members at the top (`PlayerBubble::draw_talk`). In the corner opposite to them, it looked unrelated. Sending closes the dock, and Back returns to the bar. The stack moves up, so that answers can be read. On a keyboard, the same key as in the game closes the dock and opens the field in the balloon, or the sheet where the balloon can't be used.
- **The key never belongs to the game.** `chat_keys` leaves out those in the mapping of the core. An external program reads the whole keyboard, so it only gets function keys, and the chosen one is hidden from it.
- **PC games on Windows** are shown by their own window (`Session::goes_alone`), and drawing over it is expensive. There the stack only appears while someone talks, and there is no key, because the game has the focus. Writing is possible from the dock.
- Long messages scroll inside the balloon at reading speed. All of them are in the chat.

## Accounts

An account (`core/account`) makes the player the same person on any computer, with the same name, cat, experience, cover and friends. It also has the profile page, for their friends to see, and their settings and home (see [Account sync](#account-sync)). It also has their saves (see [Cloud saves](#cloud-saves)), but never games. Players sign in with a name and password, or with Discord.

Without an account the player is a guest, and nothing about them is saved on the server. Guests can create a party or join one with its code. They appear as `guest` plus four random digits (`App::guest`). The server accepts no other name from a guest, so nobody can pretend to be someone else. They have no friends list, and the button to add friends leads to the account page instead. They have no profile page either: it is not on the dock, and their only profile options in settings > system are to sign in, delete the profile and leave it. If a session ends while the profile page is open, CATui goes back to the home.

### Data and sync

The server stores the account card with a version number (`Account::version`). A computer that has been away takes the latest version, and the experience is always the higher of the two values.

The session is saved in `account.json` in the profile, readable only by its owner. Deleting a profile ends its session on that computer, but the account continues to exist.

In a party, members who are not friends are identified by their account name, which is unique, not by their profile name.

### Security

- **The password never leaves the computer.** `catui_party account` (`core/account_net.cpp`) derives a proof from it that is slow to guess (PBKDF2, 600 thousand rounds, `core/hash.hpp`) and sends only that. The server stores a salted hash of the proof. The derivation runs on the player's computer because the server's free plan allows 10 ms per request.
- **Wrong passwords.** After five, the network has to wait, longer each time. A network is the /64 for IPv6. A stranger cannot lock the owner out by entering wrong passwords on purpose. Attempts from many networks together also have to wait, except from networks that have signed in to the account before.
- **Sessions.** When a session ends, all its connections are closed immediately and anything it still sends is ignored.
- **Sensitive changes.** A session could be stolen, so it is not enough to link Discord to an account, to set a password on a Discord-only account, to change the account name, or to delete the account. Each of these requires the password or the linked Discord account.
- **Recovery.** Accounts have no email address. A 16-character recovery code is shown once, when the account is created.
- **Discord** opens in the browser and returns to a local address on the same computer (127.0.0.1), never to whoever sent a link. On Android it opens in the app of Discord (`discord://action/oauth2/authorize`, `page_of_app` in `core/account_net`), where the player is already signed in, and in the browser only without the app. The last page then goes to `catui://back`, which brings CATui back.

### Changing the account name

The profile has two names. The display name can be changed at any time and does not have to be unique. The account name (`@name`) identifies the player, and is changed in the profile editor (`ProfileEdit`), once every 7 days. The server enforces the limit and sends the time left when connecting (`Account::rename_at`).

- The proof of the password depends on the account name, so the app sends one for each name. This is also why the other sessions end: a computer with the old name would derive the wrong proof.
- The old name stays reserved for 14 days, so nobody can take it to pretend to be that player, and the player can go back to it. Friends are stored by address, so none are lost.

### Account page

The account page (`ui/account_page`) is in settings > system and is also a step of the first-time setup. It is a regular sign-in form: tabs, fields, one button with "forgot password" beside it and, separately, the other ways to sign in (Discord, with room for more). It was first a menu of ways to sign in, and people did not understand what it was for.

- With a keyboard, fields are typed in directly and Enter moves to the next one, ending on the button. The keys for changing tabs are not shown then. Ok on a controller, or a click or touch on a field, opens the on-screen keyboard, which moves from field to field. With it off in the settings, a click only moves to the field.
- The password is the only text where capitals matter. It is shown in `Font::Cased`, with a button to reveal it.
- Both tabs are one form, as tall as the longer one. The title and the tabs stay in place and only the difference unfolds. When each was centred separately, everything jumped on changing tabs.
- The settings have no separate account section, because a profile and its account are one thing. Its rows are one group of the page, with deleting it in red at the end, and the profile is another, "on this device": leaving it and removing it. They looked like the same thing when the two were together in red. Removing the profile isn't red with an account, which keeps what matters, and it is for a guest, who loses it. A guest sees the form. A signed-in player can change the password, link or unlink Discord (unlinking requires a password, or there would be no way to sign in) and delete the account, which requires the password or Discord and then holding Ok. The only way to sign out is to leave the profile.

## Connection and server

### Friends and parties over the network

`core/party_link` handles the network side of friends and parties:

- **Friends** (`FriendsLink`, `app.friends`) are found by name and have to accept the request. The player sees whether they are online and what they are playing, and can write to them or invite them to a party without a code. Anyone can send a friend request, but only friends can write or invite.
- **Parties** (`PartyLink`) can also be joined with a six-character code, for people who are not friends.

Players with an account are connected while their profile is open, but never in tests or when generating images. Friends who were already online when the player connects are not announced as if they had just arrived.

Custom profile pictures are sent as pixels (32 x 32), never as a file, so nothing received from another computer has to be decoded. The card seen by friends and party members contains an identifier of the picture, which is used to request it (`App::picture_of`). A new picture is sent before the card that announces it, and again after the connection was lost. The first card of a connection always goes first, so a friend may ask before the server has the picture: they ask again, waiting longer each time.

### Account sync

`AccountSync` (`ui/account_sync`) keeps three things in the account: `settings`, `home` and `page`. They are the same on every device, and come back after a new installation. Each has a version on the server, which only accepts a change made from the last one.

- **Settings** are merged one by one with the last version both sides had (`synced.json`), so changes made on two devices are both kept. The lists of keys are beside `Settings::shared`. Folders, cores and the options of a single game are not included, because they only make sense where the files are.
- **The wallpaper** is part of the settings (`wallpaper_now`): its options, and its picture instead of its file. One from iiDB or LaunchBox is its URL, so the other devices get the original, moving if it moves. Any other is a small file made for it, of up to 448 KB:
  - a picture is a JPG of up to 1920 pixels, the largest size CATui shows, with the best quality that fits, or a PNG if that isn't larger (pixel art);
  - a video or a large GIF is an mp4 with the size, frame rate and length `make_animation` keeps, so nothing that was seen is lost, made by ffmpeg (`small_video_command`). A picture of its first frame goes with it, for a device without ffmpeg. A small GIF is sent as it is.

  The server only takes blocks of an exact size (`keep_piece`), so a file is cut in parts and each one is sent as if it was an image (`part_of`). While the settings are open a new wallpaper waits, so only the one the player stays with is sent. The device that has the original keeps using it, and the previous wallpaper stays until the new one has arrived. The list of wallpapers of each device isn't sent. A file that can't be found or read doesn't change the account, or a drive that isn't connected would take the wallpaper away everywhere.
- **The time played** (`played`, by `PlayLog::shared`) has a number for each game and device, and each device only changes its own. So two devices never have to agree: the last version is taken, ours is put in it, and the time of a game is the sum. PC games are not included, since many have the same file name. A game with a save but no time, played before the log existed or in another app, shows the date of its save.
- While the settings screen is open, changes are sent but nothing is taken, so what the player is changing is never replaced. If the account has a newer version, both wait until the screen is closed.
- **Settings that depend on the device** (low-end mode, core options, volumes) are kept for each system and only applied to a new installation. Two Android devices may need different values.
- **The iiDB key** belongs to the profile that typed it (`own_iidb_key`). Otherwise signing in on the computer of a friend would copy their key to the account.
- **The home and the page** cannot be merged. If both sides changed, the device that syncs last wins. The first time on a device the account wins, and what was there is kept as `home.json.before-account`.
- **An empty home is never sent unless the player emptied it** (`emptied` in `home.json`, set when the last tile is removed). The home of a new profile is empty too (`AccountSync::blank`), and one that comes empty from the account without that mark is replaced by the one of this device. Up to 1.3.1, a profile deleted and made again with the same name, without closing CATui, was compared with what was known of the old one, and its empty home replaced the one of the account on every device. So what is known is dropped when the account changes (`AccountSync::close`), and a home lost that way comes back once from its `.bak` (`recover_home`). `tests/home_sync.py` plays all of it.
- **Games** are kept as `<console>/<file name>` (`game_ref`). One that is not on the device keeps its place, name and image, with a path that starts with `catui:`, and becomes a normal tile when the game arrives.
- **Images** of iiDB and LaunchBox are kept as their URL, and each device downloads them with `catui_media picture`, which refuses any other address. Only custom images are uploaded, as the same blocks as those of the page. The device that has the original keeps using it.
- A page that came from the account is marked as `sent`, so it is not published again to the friends from a copy.
- The server only tells a new version to the other devices, so `FriendsLink` takes it from the answer. Otherwise a device would take back its own page, marked as `sent`, and the friends would never get it.
- The app only sends any of this if the server lists its versions (`kept`), because older servers close the connection with messages that long.

### Cloud saves

`CloudSaves` (`ui/cloud_saves`) keeps the saves of the games in the account, and only there: guests have none. The server and its limits are in `src/saves.js` of catui-server. The requests go through `catui_party saves` (`core/saves_net.cpp`), the only part that knows where the files are kept.

- **Sets.** `library/save_sets` splits the saves in sets with the same name on every device: one per game, or a memory card. It also decides what a save is, since some cores keep caches and settings in the same folder. The server refuses anything else by the same rules (`save_rules.js`), because anybody can change CATui. Both change together, the server first.
- **Versions.** This device remembers the version it has of each set and a hash of its contents then (`cloud_saves.json`), so it knows which side changed. Times are never compared, because clocks are wrong and emulators write files that didn't change. The same files always make the same zip, so two devices that reached the same save don't count as different.
- **When.** After a game closes, when CATui opens and when the server tells of a save from another device. Never while a game is open, because it may be writing. Before a game opens it waits for what is newer on the server, up to 4 seconds if the server doesn't answer. While it's connected it already knows, so the game doesn't wait.
- **Both changed.** The player chooses as the game opens (`ui/save_choice`), and neither replaces the other before that.
- **Nothing is lost.** What is replaced is moved whole to `saves-before`, and the server keeps the previous version. What was only on this device (`-only`) is never cleaned, the rest after a month. A save deleted here stays in the account, and isn't brought back until another device changes it.
- **Games.** A set is matched by file name or `console_number`. The 3DS, PSP, GameCube and Wii cores don't tell which game a save is of, so it's the one that was open when it changed (`learn`).
- **The user of the Switch** is another one on each device, so its folder has no name in the zip. A device where the emulator was never opened has no user yet, and the save waits.
- Not included: quick saves, which may not work with another version of the core, PC games, and games opened in the app of an emulator on Android.

`tests/cloud_saves.py` plays it with two devices and the real server, on this computer.

### Profile pages over the network

`PageShare` (`ui/page_share`) sends the profile page when the player leaves it, or when they connect after changing it. The page (`core/shared_page`) has everything needed to draw it, because a friend may not have the same games: the text, the code of the song, the position of each tile, and an image of each one as it was cropped.

- The images are BC1 blocks (`gfx/blocks`), with 4 bits of alpha when they are transparent. As with the profile pictures, an image file from another computer is never decoded. The size of the data is fixed by the size of the image, so there is nothing to parse.
- A slideshow is sent as its first image.
- An animation is sent as its first image and then as a film (`pack_film`), so the page opens as fast as without it. A film is not the GIF: as with the images, the file is never sent nor decoded, and the friend doesn't need ffmpeg. Each frame only has the blocks that changed, which is usually a small part, and `Film` checks all of it before playing. A cut-out keeps its transparency.
- Films are made in a thread. Each one is tried at lower sizes and rates until it fits (`kQualities`), at most 8 seconds. The small tiles go first, and the large ones use what they leave of the limit of the page.
- The server only sends films when asked for (`films`), because CATui 1.0.1 closes the connection with messages that long. That version keeps showing the first image.
- They are prepared one per frame, never during a game nor before the library was scanned: a game not found yet has no image.
- The page is identified by a hash of its files, not of its images, so nothing is loaded at the start when it has not changed. The hash of the last page stored by the server is in `account.json`.
- A computer whose page is empty and never sent one does not replace the one on the server. Neither does one where the games of the page are missing, such as an unplugged disk, until the page is edited.
- The server asks for the images it does not have, one at a time, and replaces the old page once it has them all. The hash is part of the card, so friends see that it changed and request it again if they are looking at it.
- Only friends can request it.

### The connection

The connection runs in a separate program, `catui_party`, which exchanges one line of JSON at a time with the app. It lives as long as the party. The app never waits for the network and never loads networking code. If the connection drops, it reconnects to the same party for up to two minutes, and the list of friends stays as it was.

### The server

The server is a Cloudflare Worker in its own private repository, `catui-server`, with three types of object:

- One per party. It only relays messages between the members, and forgets an empty party after ten minutes.
- One per player, with their name, card, profile page, friends and pending requests. It never stores what they say or play.
- One per registered name.

Its owner can see how many people are online and how many accounts exist (`npm run online`), only as totals. It uses the connections that already exist, so the app sends nothing for it. What is counted is described in `docs/privacy.md`, and both change together.

It is designed for Cloudflare's free plan: an object with no activity sleeps, and pings do not wake it.

`CATUI_PARTY_SERVER` sets another server, for tests or a local one.

### Two windows at once

`catui other` opens a second window of CATui, as a separate program with a separate profile. It has its own desktop name (`catui-other`) and launcher entry, because launchers switch to the open window of a program instead of starting it again.

- **Shared files** are never written whole. Each window applies its own changes to the current version on disk (`Profiles::save`, `Settings::computer`).
- **Things that only one window can use** are locked (`Hold`, `core/platform`). A profile is locked because two windows would overwrite each other's home and saves. A standalone emulator is locked because its save folder is a link to the current profile, and changing it would send saves to another profile.

## Session

`Session` is a running game: it advances frames, provides the image, sends sound through `AudioSink` and reports what it supports. It exists so that Libretro cores and standalone programs are the same to the screens.

Only one session can be active, because Libretro callbacks carry no context (`g_active`).

### Cores that draw with the graphics card

Cores for newer consoles (3DS, N64, PSP, Dreamcast, GameCube...) ask for OpenGL with `SET_HW_RENDER`. `CoreGl` (`session/core_gl`) gives each one a context of its own, so it cannot disturb the state of the interface. It is made only with SDL, so it is the same on Linux, Windows and Android (OpenGL ES there).

- **The picture never leaves the card.** The context shares its textures with the one of the window. The core draws to a framebuffer, the visible part is copied to a texture with the first row at the top, and the presenter shows it as any other `GpuImage`. Pixels are only read back for screenshots, for the paused picture and when there is no window (`shot`, covers, tests).
- **The context is created with the first frame**, because the core is loaded on another thread and contexts belong to the main one. Every call to the core after that is made inside it (`CoreGl::Inside`). If the player leaves while the game is loading, the core still gets its context and runs for a second before it is closed, because some crash without it or while they are starting.
- **It has a hidden window of its own**, except on Android, which only has one window. There, processes without the activity cannot have OpenGL, so those games get no generated cover.
- **PPSSPP and other cores built with GLEW** refuse to work without an X11 display, although CATui always uses EGL. `core_gl.cpp` provides the four GLX functions they ask, exported from the program so the core finds them first.
- **Vulkan is not supported.** Cores that only have Vulkan are refused with a message.
- **Fibers on Windows.** Cores with coroutines, like Mupen64Plus, use fibers there, which belong to the thread that created them. Those cores are loaded in the main thread, so the loading screen stops for a moment. The others load on their own thread as usual.
- Cores that read the analog sticks get them as they are. For the others the left stick is also the d-pad. The mouse is the finger on the touch screens of the DS and 3DS. Citra reads its position from the pointer but the press from the mouse, so both are answered.

### Discs

`.iso`, `.bin`, `.cue`, `.chd`, `.cso`, `.pbp` and `.rvz` are used by several consoles, so `disc_system` (`library`) looks inside: the boot file of the PlayStation consoles, the `PSP_GAME` folder, or the mark of Nintendo discs. A `.chd` is compressed, so only its kind and size are known: a CD is PS1 and a DVD is PS2, unless the game is in a folder called `ps2` or `psp`.

### A game open behind the menus

ARMSX2 keeps every thread that isn't part of its emulation on the slow processors of the device, also while it is paused. The home went from 118 to 19 frames per second with a PlayStation 2 game open behind it. `Processors` (`core/processors`) gives all of them back to the threads of CATui while the interface is in front (the menus, the dock, the loading screen), and returns to what the emulator chose when the game is played. It works the same for every core. The threads of the emulator are never touched, because it would notice and move ours again.

### Closing a game

Unloading a heavy core takes seconds, and in the main thread it stopped everything, right at the start of the transition. `Play` gives its session to `Closings` (`session/closings`) instead:

1. The game is paused and writes its battery memory.
2. It stays loaded for 0.7 s, until the next screen is at rest.
3. Eden and ARMSX2, which emulate in threads of their own, leave their OpenGL in the main thread (`Session::detach`) and are unloaded in another one. The other cores are closed in the main thread, because they may need their context or their fibers until the end.

The next game waits for the last one to be closed, since only one can be active. Where the game must be gone before going on (deleting a profile, a game of the party, quitting), `Closings::finish` closes it right away. Standalone programs are closed at once.

## Starting a game

The animation and its timing come from the Godot version (`play_game_launch_juice` and `game_load.gd`). Every way of starting a game goes through `make_loading`: the buttons, `catui open` and the `open` command. Without a picture to hand over, the loading card appears by itself, growing slightly.

### Launch animation

`Launching` (`ui/tiles`) animates a copy of the game's picture over the current screen. It shrinks to 94% in 0.07 s, flies to the middle of the screen (14 pixels above the centre) in 0.36 s without changing size, and rests for 0.1 s. Around it, the other tiles or orbs move away, shrink and fade (`draw_scattered` on the home, `juice` in the library).

At rest, it keeps the complete screen, with the backdrop drawn in (`flatten`), and passes it to the loading screen together with the picture (`Handoff`, through `make_loading`). It does not change during the last frame drawn by the old screen, so nothing reappears below it.

### Loading screen

The loading screen (`ui/loading`) covers what is left with the theme colour in 0.36 s. The picture dissolves over the clear logo while growing by 6%.

The core opens on its own thread, which loads and starts the core and the game (`open_libretro`), so the screen keeps moving. After that it runs only on the main thread.

The loading card (`LoadCard`) shows:

- The clear logo of the game (`ArtBook::logo`, a fine picture through `Canvas::fine_clear`): the one chosen in the game editor, or the one from the first service that provided media. If there is none, it shows the CATui logo at its original size (`sprites/logo`).
- Progress. The logo starts faint (blue in the dark theme) and fills with colour from the left, slowly and continuously. It never reaches the end while loading, even if the core is ready immediately. When the game is about to appear, it completes in 0.32 s.
- The current step, below the logo, in `Font::Thin`.

The cancel button is at the bottom, without a panel.

### Waiting for the first image

The loading screen lasts at least 0.45 s, while the picture dissolves. The card then continues in `Play`, with the game running behind it, silent and hidden, until its image shows something. Games start in black, and emulators show black before their first frame.

`shows_something` checks whether at least 1% of a grid of pixels is not black. An image on the graphics card is read back four times per second, only during this wait.

The game then pauses on that image (a standalone program is suspended) until the card has been visible for 2.4 s and its logo is complete. The player gets the game from its first image, with sound. A game that is still black after 60 s is shown anyway.

As the card leaves, the first 0.36 s of `Play` draw it fading and growing by 2.5% while the colour behind it disappears. The game grows from 86% to its full size in 0.6 s, drawn on the canvas until then. `catui open` waits until the card leaves.

Back cancels at any point, and the thread closes a game that finishes loading afterwards. A game that does not start, or that closes before showing anything, returns to the previous screen with an alert.

## Game pacing

When the monitor and the console have the same refresh rate (within 0.35 Hz) **and** the window has been measured running at that rate, CATui runs exactly one game frame per monitor frame, which is perfectly even.

In any other case it follows the clock and carries the remainder from one frame to the next. The measurement is necessary because games ran too fast when the window was hidden or not limited by the desktop.

## The game on the screen

`place_game` (`gfx/present`) is the only function that decides where the game goes, in canvas pixels. The presenter only multiplies the result by the scale. It is a simpler version of `game_screen.gd`.

The display mode is saved per game (`GameView` in `Settings::GameOwn`, `"games_own"` in `config.json`):

- **Adjusted**: the whole picture, from 40 to 100 percent of the screen. Below 100 it is a panel with rounded corners, and at 100 it reaches the edges. Small games use a whole multiple of the console's aspect when that is one of the usual ratios. The rest is always even when it can be, so both sides are the same.
- **Fill**: over the whole screen.

The size at first depends on the game (`GameShape`, `Settings::view`). Consoles start at 80, the large panel in the Godot version. The Switch cores already have the size of a screen, so they start at 100. Standalone programs (Seamless) are always at 100, with black around them: their window is created for the screen, so they fill it if the shape is the same. The pointer CATui draws over them can be hidden per game ("hide the mouse").

`Play` draws around the game. In a panel, it draws the background and the corners (`Look::game_radius`, in F8) on whole canvas pixels and leaves the canvas clear over the game. Otherwise the area around the game is black. The background is `dark.jpeg` or `white.jpeg` from the Godot version, depending on the theme, converted to pixel art once per size (`game_background`): a short palette with ordered dithering and a curved halftone.

The mode is chosen in the screen part of the game panel ("picture", and "size" when adjusted), with the game visible behind it. The two screens of the DS and 3DS are one picture, arranged by the core. Its options for that (`screens_option` in `ui/game_settings`) are listed in the same part, under "screens", with our own names instead of those of the core.

### Screen filters

A screen filter changes the image of any game, whether from a core or a standalone program, since both reach the presenter as a texture. The filter and its strength are saved per game (`GameFilter` in `Settings::GameOwn`). They are chosen in the screen part of the game panel and applied immediately, because the screen provides them every frame (`Screen::game_filter`).

Each filter is a file, `assets/filters/<id>.glsl`, and needs no C++ code. It defines `vec3 effect(vec2 uv)` and receives the game with square pixels (`game(uv)`), its size, its size on the screen, the strength and the time. The README in that folder documents the format. `gfx/filters` reads the names and the order from the first lines of each file.

The presenter adds its own code before and after the filter and compiles it the first time it is used. If it does not compile, it is left out and the reason is printed. The game is then drawn with the filter instead of the regular shader.

The included filters are those of the Godot version (Pixel Perfect, CRT, warm, cool, black and white), scanlines, an LCD grid and FSR 1, which enlarges small games with clean edges. Players can add a filter by placing a file in the same folder. An option to import one is planned.

Filters run on the graphics card, so images made without a window (`compose`, the tests) do not include them. The tests that open a window do (smoke: black and white).

### Frame generation

CATui can generate frames between those of a game with LSFG 4 or 3.1, from Lossless Scaling (`gfx/frame_gen`). It works on the image received by the presenter, so it is the same for cores and standalone programs, and nothing is injected into the game. The setting is saved per game (`Settings::GameOwn::lossless`), in the lossless part of the game panel.

**Shaders and licensing.** The shaders are read from the player's own copy of Lossless Scaling, found in the Steam libraries, in a folder called `lossless` inside or beside one of the games, or chosen in settings > system > integrations. On Android there is no Steam, so that page only has the file. LSFG 3.1 is in `Lossless.dll`. LSFG 4 is in the `lsfg-vk.dll` beside it, from the "lsfg-vk" branch. A copy that has only the Windows shaders is refused with an explanation.

lsfg-vk works as a layer inside each game. Since version 2.0 it is licensed under CC BY-NC-ND, which is not compatible with the GPL. CATui contains nothing from that version, and its LSFG 4 code must not be consulted when working on this.

**The LSFG 4 pipeline.** The order of the steps was determined from the shaders themselves: each image has a number, what one step writes at n is read at n + 1, and the code gives the sizes and layers. What the shaders do not say was chosen by benchmark, comparing the result with the real frame between two others:

| Decision | Chosen | Alternative |
|---|---|---|
| R16 values | Floating point: 39 dB | Limited to 0..1: 29 dB |
| Reads outside the image | Repeat the edge: 39 dB | Transparent: 33 dB |

The ten sizes of the image are in colour. The shader that creates them is not in the DLL, so CATui has its own (`frame_gen_sizes.comp`).

**LSFG 4 compared with 3.1:**

| Case | LSFG 4 | LSFG 3.1 |
|---|---|---|
| Fast movement | 37 dB | 32 dB |
| Marks that stay still over the game | 36 dB | 34 dB |
| Fine patterns that move slowly (mistaken for still marks) | 34 dB | 39 dB |

LSFG 4 costs twice as much at 2x, but little more for each additional frame, because only its last step depends on the moment being generated.

Time per generated frame at 2x in 1080p, on an RX 580:

| | Full | Performance mode |
|---|---|---|
| LSFG 4 | 9.1 ms | 4.7 ms (half the flow resolution) |
| LSFG 3.1 | 4.7 ms | 1.2 ms (half the flow resolution and lighter shaders) |

Those are of Linux. On Windows the same card takes 10.1 and 7.9 ms for LSFG 4, 5.8 and 4.2 ms for 3.1. Under a light game it stays at its lowest clock and takes longer.

Only 3.1 has the lighter shaders. The performance mode of LSFG 4 is half the flow resolution, never less than a quarter.

**How frames are generated:**

1. The presenter draws the game into a texture shared with Vulkan. The memory and semaphores are shared between the two APIs (file descriptors on Linux, handles on Windows), and the image never goes through the CPU.
2. A compute-only queue does the work. In the queue of OpenGL a generated frame is often ready just after Windows composes the screen, and the next one covers it unseen.
3. The result is shown in place of the game, below its filter.

A frame is generated just before the monitor shows it, for that exact moment, so nothing is generated without being seen. `FrameGenPace` chooses the moment from the time each game frame was really produced (`Frame::at`), one game frame later. Windows dates a frame with the moment the monitor will show it, up to a refresh after it arrives. That is measured and removed (`came`), otherwise the frames between are always due too late and never made. In fixed mode, each game frame has the same number of generated frames, one per monitor frame. In adaptive mode, or when the total is more than the monitor can show, it can be any moment. A repeated image, such as a 30 fps game in a 60 fps core, does not count as a new frame.

Shaders compile on a separate thread, and the game continues without frame generation until they are ready. A setting that changes has to stay the same for a moment before they are compiled again (`Between::outdated`), so dragging a slider does not start one build per step. A build that is no longer wanted finishes on its own (`leave`), because waiting for it would freeze the interface. Small images are first enlarged by whole pixels, up to 720 lines. Compared with the real intermediate frame, this improves the result from 31 to 34 dB.

**Android.** The driver of the system is enough: Vulkan 1.1, without the extension that allows empty inputs (a blank picture takes their place, `blank`). GLES has no extensions to share semaphores, so the pictures are `AHardwareBuffer` and the order is kept by sync fences (`shared::Link`). Phones often keep the screen at 60 Hz, where a 60 fps game gains nothing, so CATui asks for the fastest mode on its screens and while frame generation is on (`Screen::fast_screen`, `core/screen_rate`), but not for a game alone. It asks for the window and for the surface: MIUI only listens to the second. SDL only knows the rate from when the window was made. Their graphics cards are much slower, so the defaults there are LSFG 3.1 with its lighter shaders, and small pictures are enlarged less (`Between::kLines`).

**A core that does it itself.** Eden generates frames on its own, before they leave Vulkan, which costs less than bringing them to OpenGL first. A core like this declares its options in the group `lossless` (`kLosslessGroup`). The player never sees two sets of settings: the lossless part of the game panel is the same as for any game (`FrameGenLook`), with only the values the core knows, and `core_lossless` translates them to its options. They only have LSFG 3.1, in performance mode. With model 4 its own is turned off and CATui generates the frames, so the game leaves the layer under the window (`game_below`). That is much heavier for a phone, so 3.1 is the default there: on an Adreno 640, the 30 fps of a game became 60 with 3.1, and an uneven 45 with 4 at the smallest flow scale. The settings apply with the game open. Eden marks its own as fixed until it closes, so the core skips that check for this group.

**Limits.** The result never exceeds the monitor's refresh rate, so at 60 Hz it is useful for games at 30 or 40 fps. On Linux, Windows games can be held at such a rate (`limit`), using settings that DXVK and VKD3D read when they start. On Windows nothing holds them, so the row is not there: the limit has to be set in the game. The stats show one rate, the one that reaches the screen, whoever generates the frames. When the game alone is already as fast as the monitor, nothing is analyzed or drawn for it (`FrameGenState::Enough`), so leaving it on costs nothing. The Lossless Scaling upscaler (LS1) exists only for Windows, and the FSR filter takes its place.

## Performance stats

Stats can be shown over any game (`ui/stats`, drawn by `Play` on the canvas), in a corner or in the middle of a side, as a panel or a bar. Each item can be shown or hidden. The configuration belongs to the profile (`Settings::stats`, `"stats"` in `config.json`). Until it is changed, the stats are off, with a solid panel at the bottom right and the "detailed" set (`Stats`).

They are configured in the interface section of the settings, beside a preview of the panel. The game panel has only what is useful while playing: whether they are shown, where, and how much detail.

With the dock open, the stats stay sharp over the blurred game (`Screen::draw_over`), so changes are visible immediately. The values update twice per second, and only the graph moves every frame. Each number has the space of its widest value, so nothing moves as they change.

### Frame rate

The frame rate is that of the game, not of CATui.

- **Standalone programs** are measured by the damage events of their window, received as they happen by the `Watch` thread in `seamless_linux.cpp`. The session itself sees at most one image per CATui frame. Present events are not used, because XWayland sends those of a window that is off the screen in one batch per second, and a game at 86 fps was reported as 1. Changes within one millisecond count as one frame.
- **Cores** have their own pace, and each frame is shown on the next monitor frame. That rounding (60 fps on a 144 Hz monitor) is accounted for, so it does not look like an uneven game. A late CATui frame does.
- **Pauses** do not count towards any frame.
- **1% low** is the average of the slowest hundredth of the last 4096 frames.

### Computer sensors

A `Sensors` thread reads the computer twice per second, because some sensors are slow to answer. It exists only while something needs it.

On Linux it uses `/proc` and, for the graphics card, `/sys` (complete for AMD; the clock and any available sensors for Intel) or the NVIDIA library when its driver includes it. Files in those folders do not report a size, so never read them with `read_text`. The processes of the game come from its session (`Session::processes`).

On Windows the use of the graphics card, its memory and the clock of the processor are the counters of the Task Manager (PDH), and the temperature and the fan come from `D3DKMTQueryAdapterInfo`: the same for any brand. The clock and the power come from the library of the driver, ADL for AMD and the NVIDIA one of Linux. Windows tells no program the temperature of the processor. Reading it takes a driver, which CATui does not install.

Values that the computer does not provide are hidden, and their switches say so. Android has only what its zones and `/proc` let an app read. Without a window, the values are made up (`Reading::made_up`), so scripts always produce the same image.

### Battery, Wi-Fi and Bluetooth

On a device with a battery, `draw_clock` shows them before the time (`DeviceWatch`, `App::device`). A desktop or a TV box has only the clock: its Wi-Fi does not tell anything the player needs, and the battery of a mouse is not one of the device.

- Wi-Fi is hidden while a cable is connected, and crossed out while it is disconnected. Bluetooth is hidden while it is off, and wears the accent while something is connected.
- Each is one icon as tall as the time, without text. The battery is filled by its charge, with the bolt inside.
- They are read on a thread every 5 seconds, only while a clock is drawn. A reading can wait for a driver.
- Linux asks for the signal through nl80211, because `/proc/net/wireless` is empty with recent drivers. On Windows only `wlan_intf_opcode_rssi` is used, because the other ways to get the signal need the location permission.
- A narrow canvas leaves out Bluetooth, so the bubble of the player still fits.

Without a window they are hidden, unless the command `device` sets them.

## Seamless: standalone emulators

PS2, PS3, PS4, Switch, Switch 2 and Wii U games open in standalone emulators installed from the store (`library/emulators`), with the same arguments as the Godot version. `catui seamless-host` holds their window.

### Recognizing games

Consoles are kept separate, as in the Godot version:

- An ISO is a PS2 game only if its SYSTEM.CNF contains BOOT2.
- Switch updates and additional content (titles that do not end in 000) are not games.
- PS3 and PS4 games are folders (their eboot.bin). A PS4 update beside the game is not a game.

### Emulator data

Each emulator keeps everything it writes in `emulators/<home>` in the data folder, through its XDG folders. The player's own configuration of that emulator is never used. Emulators of the same console share the folder, so Eden, Eglantine and Lichii use one set of keys and firmware.

AppImages are extracted to that cache before running (`APPIMAGE_EXTRACT_AND_RUN`). When they were mounted with FUSE, closing a game left the mount behind and the emulator crashed with SIGBUS.

Files required by a console, such as the PS2 BIOS or the Switch keys and firmware, are added on the emulator's page in the emulation settings, as a ZIP or as the file itself. A separate process does it (`Placing`). A game in the library says what is missing. When the last file is added, a notification says that the emulator is ready, and the page does not repeat it.

### Emulator options

The options CATui sets for an emulator are declared like those of a core (`emulator_options`, a `GameOptions`). The same rows show them on the emulator's page in the settings, below its files, and in the video part of the game panel (`game_settings`). A fixed note below the list (`draw_note`) says that they apply when the game restarts, because emulators read them only when they start.

Choices are saved by emulator ID, as for cores (`Settings::option`, `choose_option`). In the game panel they apply only to that game. They are written to the emulator's own configuration just before a game opens (`emulator_launch`):

| Emulator | File | Options |
|---|---|---|
| Eden and its forks | `[System]` and `[Renderer]` in the ini | Resolution, filter, anti-aliasing, aspect, vsync, GPU accuracy and the forks' frame generation. "auto" writes `\default=true` and keeps the emulator's value |
| shadPS4 | `config.json` | It fills in anything that is missing |
| PCSX2 | Its ini | |

The console language comes first in the list. "auto" uses the CATui language (Brazilian Portuguese or English). On the Switch, the region follows the language, because a game set to a language its region does not have starts in another one. PCSX2 has no language option: the PS2 language is stored in its BIOS memory.

### Choosing the emulator

A game runs on the first installed core for its system or, if there is none, on the first installed standalone emulator. The "core" row in the game editor (`game_edit`) switches between those available (`Library::runners`: cores, then emulators). On that row, left and right change the value, not the tab. The choice is saved per game (`Settings::game_cores`, by file) and applied at each scan while that core or emulator is still installed.

The Eden forks look for their folders under their own names (`data/eglantine`, `data/lichii`). Their controller configuration is written there too, and their keys and firmware are links to Eden's. Lichii does not start its CLI if it finds an Eden folder, until it is told to start from scratch (`lichii.migration/fresh`), which CATui writes once.

Their store packages contain the CLI taken from the AppImage: `eden-cli` at the root, with `lib/` beside it (`LD_LIBRARY_PATH`), in the format the Godot version uses.

### Controllers

Emulators never see the real controllers. They see virtual SDL controllers that CATui creates inside them (`session/guard/sdl_pads.hpp`, from the Godot version's catui-seamless). These are always the same, so the configuration is written once (`emulators.cpp`: PCSX2's first player uses `SDL-0`, and Eden's uses the GUID of the first controller). Unplugging a controller, or changing to another, makes no difference to the emulator.

CATui writes the player's input to shared memory (`PadChannel`) every frame. When the game is paused, all buttons are released.

The controllers are added through SDL's own mechanism, `SDL_DYNAMIC_API`, which names the guard library:

1. The guard answers no, so SDL fills its table with its own functions.
2. A guard thread replaces the few functions related to controllers. Programs that look up SDL functions by name get them from `dlsym`.

Without controllers to add, the guard passes the call on to the SDL that made it. An old SDL2, like the one of Outlast, finds the function of the guard instead of its own, and with a refusal it would wait forever.

The SDL that runs is therefore always the emulator's own, whatever its version. shadPS4 and Eden have SDL versions newer than any release (3.5 and 2.33) built into the program, which no SDL shipped with CATui could replace, as the Godot version tried to do.

The virtual controllers are created when SDL starts its joystick support, because Eden opens only the ones it finds at that moment. The session log says whether the emulator created them.

Cemu and RPCS3 read the controllers directly, until their configuration is written and tested with a game.

### Focus

The guard's container window, which is one pixel in size and holds the game's windows, is a utility window that accepts no input. Without a window type, Hyprland gave it the focus, even with override-redirect. CATui then lost the keyboard and the controllers for the whole game, because SDL reads them only when focused.

To see which window takes the focus while a game opens, run `hyprctl activewindow`. Nothing has to be shown on the screen.

## Game audio

The clocks of the console and the sound card are never exactly equal. CATui keeps about 50 ms of audio in the queue by playing up to 0.5% faster or slower, which cannot be heard, instead of dropping or repeating samples. This is also the reason for the 0.35 Hz limit in [Game pacing](#game-pacing): a difference of more than 0.5% could not be absorbed.

## Music

A screen names its music with `Screen::music()`, an Ogg Vorbis file in `assets/music`, and the app requests it from the mixer every frame. Requesting the same music changes nothing. A different one fades the current music out (0.6 s) and the new one in (1.2 s).

| Music | Where it plays |
|---|---|
| `home` | Home, library and settings. It is the same name, so it continues between them |
| `about-cats` | Creating a profile (`welcome`) |
| None | Loading a game and playing |

The file is small and is read whole when its screen opens. It is decoded gradually in the audio stream's callback, on its own thread, so it costs nothing per frame.

- The music was composed in the Orbitrei project "CATui songs". The files are stereo at 32 kHz, the sample rate of the consoles they imitate.
- `home` is exactly one loop, taken from the second repetition of the piece, so that the echo of its end is already in its beginning.
- `about-cats` is the complete song "About Cats" (comp `About cats`, 2 min 47 s), without the silence at the end. It starts again when it finishes.
- Music uses Ogg Vorbis (quality 5) instead of WAV. As WAV, the two files took 27 MB of the 32 MB of assets, and now they take 3.5 MB. The song also no longer has to be fully in memory (20 MB while creating a profile).
- The decoder is `stb_vorbis` (one file, MIT or public domain). Vorbis preserves the length to the sample, so loops are exact. This was checked against the original WAV files.
- Interface sounds are still WAV, because they are short and have to play immediately. They take 4 MB.

To add music, convert its WAV:

```bash
ffmpeg -i x.wav -ar 32000 -ac 2 -c:a libvorbis -q:a 5 x.ogg
```

## Game sounds

A game can have its own sound (`Mixer::bite`): its sound from iiDB (MP3) or one added by the player (MP3, Ogg or WAV). It plays on a separate stream. The file is read once by a thread, when requested, and decoded gradually (`dr_mp3`, one file, MIT-0 or public domain, in `third_party/dr_libs`).

The music fades out (0.5 s) and pauses. After the sound there is a short silence (0.9 s), and the music then returns slowly (2.2 s) from where it stopped. When the music only played more quietly, it competed with the sound. When it stopped and returned at once, it felt abrupt.

- In the library, the sound of the focused game plays after the focus has rested on it for 0.45 s, never while passing by.
- The sound chosen for opening plays in `Launching`, instead of CATui's own `launch`.
- `ArtBook::sound` returns the sound for each case. They are chosen in the look part of the game editor (`art.json`).

There are volume settings for everything, interface sounds, music and game sounds (settings > audio: `Mixer::set_levels`, the gain of each stream). A running game follows only the overall volume.

## Covers

`catui cover core game out.png` runs a game by itself, as fast as possible, and saves the image with the most content. The app runs it for one game at a time in a separate process, so a core that crashes affects nothing else, and stops it when a game opens. It never touches the player's saves.

## Steam

The games of the player's Steam (`library/steam`) can be in CATui, on Windows and Linux. It is off until turned on in settings > system > integrations > steam.

Everything comes from Steam's own files, without an account, a key or the network. CATui never writes in its folder, except in the game's Windows on Linux (below).

Only the installed games are shown, and Steam installs them. Downloading them here was tried with a tab in the store, but every download ended in Steam's own window. Without it, it takes another client of Steam (Aurelia, as in Heroic) or Steam's debugging port. Neither is official, and Steam's terms restrict both, so they could cost the player their account.

| What | File |
|---|---|
| Installed games | `steamapps/appmanifest_<id>.acf` of each library |
| Name, type and programs of each game | `appcache/appinfo/appinfo_XX.vdf`, or the single `appcache/appinfo.vdf` of older versions |
| Pictures | `appcache/librarycache` |

The files in `appcache` are not documented by Valve. Reading them checks every size, and if they change, the games use their manifest and the largest program in their folder (`guess_program`).

- **Reading.** `Steam` reads in a thread, beside the rest of the start. It then compares the dates and sizes of the files every 10 seconds, and reads again only what changed. It stops while a game is open. A game that finishes installing appears in the library with a notification.
- **Library.** The games are listed by `Library::set_steam`. A game the player had already added by hand stays as it was. There is no way to hide one: the player uninstalls it (its page in the settings asks Steam, which confirms), or turns Steam off.
- **Page.** Its rows are the same whether Steam is on or not (`Option::idle` dims them), so nothing moves under the player as it's turned on.
- **Program.** The one Steam would open, with its arguments and folder. On Linux, the native one if installed, and otherwise the Windows one with Proton. One only for 32-bit systems (`osarch`) is the last choice, because the guard library is 64-bit and can't hold its window. If a game has several (another edition), the player chooses in its editor, in the place of the core. The choice is `Game::way`. `Game::path` stays the first program, because everything about a game is kept by its path.
- **Media folder.** Named after the game's folder and ID (`Game::folder`), because many games have a `game.exe`. The pictures are copied there, and are used by default unless "steam covers" is off. Steam makes a cover for the games that have none, their header over a blur, which looks broken in a circle. It's recognized by comparing the two (`made_up`), and replaced by the header or the large picture, the one with the most contrast in its middle.

### Opening a game of Steam

`start_steam` (`library/steam_client`) decides on the loading thread. A game needs Steam if its folder has the Steam library (`steam_api`) or its program has Steam's protection (a `.bind` section). Any other opens directly, without waiting for Steam. If Steam is needed and closed, it's opened with `-silent`, and the game waits up to a minute for it to sign in.

**Windows.** Games that need Steam, or that have Steam Cloud (`ufs/savefiles`), are opened by Steam (`steam.exe -applaunch`). Steam only syncs the saves of the games it opens itself: opened directly, the progress stays on this computer and conflicts with the cloud later. The player can turn this off ("open with steam"). A program that is not the main one always opens directly, because Steam can't be told which to open.

- The game is then not a child of CATui. `Adopting` finds the new processes from the game's folder and adds them to the session's job, so everything else works as usual. It also follows a game opened directly that closes to be opened again by Steam: the session waits 10 seconds for another process before it ends.
- Steam's own windows (which saves to keep, an update) can't take the focus from CATui. One that stays open for 3 seconds before the game is brought to the front (`SteamAsks`).
- Steam can't be told to stop. If the player leaves the loading screen, the game is closed as it appears, unless another one was opened since.

**Linux.** Games always open directly, because one opened by Steam would be outside our session. So Steam Cloud doesn't sync the games played in CATui there. With Proton, a game uses the same Windows as in Steam (`steamapps/compatdata/<id>`), with the same saves, unless CATui already had one for it.

## Game media

Pictures and sounds come from two services, both queried by `catui_media`, a separate program (the pictures of [Steam](#steam) are copied from its own folder, and count as a third service):

- **iiDB** (iidb.iisu.network), with the player's own key (settings > system > integrations). It is queried first, for every console it knows, because it has the most content.
- **LaunchBox Games Database**, without a key. It is off until the player turns it on. It provides clear logos, and pictures for games that have none on iiDB.

`catui_media` is separate because libcurl and its dependencies (TLS) would add 3 MB to CATui's memory for something done once per game. The iiDB key is passed in its environment, never on the command line, where other programs could see it.

The library runs it for one game at a time, while no game is open (`Library::fetch_media`). If the key is refused or there is no answer, it stops until the key changes or CATui restarts. The results are the pictures a game can use (`ArtBook`, the game editor).

### Priority

No service replaces another. The services of each game are ordered by when their media arrived (`arrivals.json` in the game's folder, `note_arrivals`, updated when the library is read and when a service adds something). A later one only adds what it has. Media from before this was recorded counts as iiDB's first, then LaunchBox's.

Services never replace the player's choices either. The cover is included: choosing it is saved as a choice (`Game::kCoverChosen`), not as the absence of one.

To add a service, add a line to `services()` (`library/art`).

### iiDB: finding the game

`catui_media` looks for a game in this order:

1. By the CRC32 of its file, without the copier header if it has one. Switch games use the title ID in the file name, together with the name.
2. By name, ignoring accents. It accepts the same name or, if there is only one candidate, a name that starts or ends the same way ("Code: Veronica" for "Code - Veronica X"), on the same console.
3. By searching (`/search/parents`, which returns the platforms of each result). Remakes have a separate entry with their year, which a name alone does not find ("Ocarina of Time (2026)" on the Switch 2), so the search is used to find the one with the same name on that console.

It then downloads the media of that entry, those of the same console first (`System::iidb`), one per slot, to `media/<system>/<game>/`:

- `iidb.json` describes each file (ID, revision, region and so on).
- `thumb.png` is the box at 112 pixels. The iiDB page in the settings shows these, reading one per frame, because decoding a 1024-pixel box there would delay frames.

A game with an `iidb.json` of the current version (`kMediaVersion`) is not queried again, whether it was found, not found or had several matches. One with an older version is queried again without downloading what it already has. From version `kMediaFound` onwards, only games that were not found are queried again.

### LaunchBox

`catui_media launchbox` runs after iiDB, for games that got no logo or no picture from it. iiDB knows many PC games only by name, without art.

LaunchBox has no API, so its website is read:

1. The search (`/games/results/<name>`) returns cards with a name and a platform, matched with `System::launchbox`. If that fails, it uses the search of the LaunchBox program, which returns only 5 results.
2. The pictures page of the game has links named "<game> - <kind> Image (<region>)".

The name has to be the same, or the only one on that platform with the same ending ("Disney's Aladdin"), ignoring accents. It is searched as it is and then with only letters and numbers, which the searches need for some names ("Resident Evil - Code - Veronica X").

It saves:

- `launchbox_logo.png`, up to 512 pixels.
- The box, square, background and a screenshot (`kLaunchBoxArt`), up to 768 pixels, because the originals can be thousands of pixels wide. The game editor lists them after iiDB's.
- `launchbox.json`, so that the game is not queried again (`kLaunchBoxVersion` and `kLaunchBoxFound`, as for iiDB).

If the website changes its format, the result is "not found", never a crash.

Both services also save the address of each picture (`url` in `iidb.json`, `urls` in `launchbox.json`), because Discord shows pictures only by address.

### The iiDB gallery

The player can use everything iiDB has for a game, not only the first item of each slot. The full list is requested only when the game's editor is opened, once per session (`Library::list_gallery`, first in the queue). Requesting it for every game when the library is read meant hundreds of requests for galleries that few people open.

- `catui_media gallery` requests `/assets/parents/<id>/gallery`, which returns every slot in one request with 14 items each, and then the rest of a slot one page at a time, up to 60. Boxes in iiSU's frame are skipped, because CATui uses the box itself.
- The list is saved in `iidb.json` ("gallery": address, name, length, region). Only a small version is downloaded for each picture that is not on the computer yet (`thumbs/<id>.png`, up to 128 pixels, four at a time).
- While the list is loading, the gallery and the sounds show it beside their titles and update when it arrives.

The gallery follows the order of the iiDB page (`offers_of`): iiDB pictures and logos first, then LaunchBox's, then the player's own. Those not downloaded show their small version with the store's download arrow in the corner. Sounds are in their own list, which replaces the rows, with the option to add one from the computer first.

Choosing an item downloads it with `catui_media get` (`Library::download`, in the same queue, one at a time and in a separate process, so the network never delays a frame). It is saved as `<slot>-id<id>` and recorded in "media" with its address, so it works like the others (`art_of`, Discord). When it arrives it is focused but not applied. The player can look at it, listen to it or adjust it first, and pressing Ok again applies it.

**GIFs** are labelled in the gallery and play wherever they are used: tiles, orbs and the editor (`moving_frame`, with the frames ffmpeg generated once, as for media tiles). If ffmpeg is missing, choosing one opens the same page every editor uses (`draw_ffmpeg`), with a description, version, size and download progress. It stays until the download finishes, and then the choice continues. Animations generated earlier play without ffmpeg, which is requested only when something has to be generated (`Animations::NoTool`).

**WebP.** iiDB provides its small pictures, and some of its artwork, as WebP, which CATui does not read. `catui_media` converts them to PNG as they arrive (`simplewebp`, one file, BSD 3-Clause, in `third_party/simplewebp`), so only that program contains the decoder.

### Choosing the right game

If a game was not found by name, or was matched to the wrong one ("DKBananza"), the player can choose it with "game in iidb", in the settings part of its editor. Without an iiDB key the row is disabled, and Ok says where to enter it. The row opens a search in place of the others (`GameSearch`), starting from the current name.

- `catui_media find` queries `/search/parents` (up to 40 results) and saves only the last answer, in `iidb/found.json` in the data folder.
- The answer has no small pictures, and a box can be 1 MB or more. Only the box of the result the focus rests on is downloaded (`catui_media box`, saved in a small size beside the answer), and the game at the left previews it.
- Games that iiDB knows only by name, usually new ones (`asset_count` 0), say so on their line and again when chosen. LaunchBox may have them.

The chosen game (`Library::choose`) goes ahead of the others in the queue:

- `catui_media iidb ... <id>` downloads its media to a separate folder (`coming/`) and moves it into place only when everything has arrived, so a failure changes nothing.
- `iidb.json` records `"by": "player"`, and later versions query by that choice.
- The game takes the new name (`Game::name`; `Game::named` is the one from the file), and LaunchBox is queried again with it (`asked` in `launchbox.json`).
- The files of the previous match are not deleted, because a tile, wallpaper or record may be using them. `left.json` lists them, and `library/art` no longer offers them.
- The files of a chosen game have the ID in their names, so none overwrites another.

The last line of the search returns the game to the name of its file.

### Progress in the integrations page

Each service shows its state below its name: downloading and how many, finished, or why it is not working. During a download its card shows the ring, the progress, the current game and a bar. The card changes between this and its labels with a movement in which one leaves downwards as the other rises.

Beside that, the iiDB and LaunchBox cards show the boxes they have provided gliding past, fading at both ends of the card, or the iiSU squares until there are any. They are still in the low-end interface.

The general tab of the debug panel (F8) can simulate an iiDB download for 12 seconds, one game at a time and without any requests (`Library::fake_media`).

### iiDB terms

Each player uses their own key. The files are kept for use in the app, which the terms allow, and are never mirrored. A public app must name iiDB with a link, which its card in the settings does (`third_party/README.md`). The key is a `Field` in the settings, typed in `TextEntry` over the page. It starts with the current value, and clear removes all of it so that a new one can be pasted. The saved key is never shown in full.

## Store

Cores, standalone emulators (Seamless) and the tools CATui uses (`category` "tools": ffmpeg, for media) are installed from the repository of the store, `catui-plataform/catui-store`. The catalog is `catalog.json` there (schema 2). Its address is only in `kStoreCatalog` (`library/store.hpp`). CATui reads only the entries for the current system and processor, and downloads only files stored beside the catalog.

### Installing

`Store` works like `ProtonStore`: `catui_media` downloads the file (curl on Windows, see `download_command`), and python3 (a shell script on Android) checks its SHA-256 and puts it in place. Each step is a separate process, so the network never delays a frame.

| Type | Destination |
|---|---|
| Core | `cores` |
| Emulator | Extracted to `store/seamless/<id>` |
| Tool | Extracted to `store/tools/<id>` |

Extraction never writes outside the destination and does not accept links. The new version is then renamed over the old one.

Installed cores appear in the settings like those the player imports. `store/installed.json` records what the store installed, so a different SHA-256 in the catalog means a new version.

`Store` downloads one item at a time. Others wait in a queue, and the next starts when the current one is installed, fails or is cancelled. The speed is calculated from the size of the downloaded file, four times per second (`speed`, `peak`).

### The store screen

The screen (`ui/store`) is laid out like the settings, with a column of tabs at the left: cores, tools, demos, saves, wallpapers, themes, icons and sounds, meaning first what runs games, then games to try, then what customizes CATui. Any other `category` in the catalog becomes a tab after them, named by its ID, and is listed only if `Store` knows how to install it.

- Tabs with content are under "in the store". Those without any yet are under "soon", and show a large icon and what they will contain.
- Each tab is one line with its icon, its name and the number of items available, in the store's colour when they are updates. The tabs grow to fill the column, as in the settings.
- At the bottom of the column are the two pages of the store, the catalog and the downloads, changed with Y (Edit) from anywhere. The open one has a large card with its icon, name and state. The other is small, beside the button that opens it. They exchange sizes with a spring, and the new page slides in from its side. The downloads card fills during a download, with its arrow falling into the tray, and a badge shows the number of updates.

**Navigation.** The store opens with the focus on the first tab and the content faded. Up and down move through the tabs. Right enters the tab, even if it is empty, because its switch is inside. Left from the first column, or back, returns to the tabs. Back from the tabs returns to the store's option in the settings (`make_settings(app, "system", "store")`).

**Catalog.** Every tab with content has a switch at the top, changed with the page buttons from inside the panel, not from the column of tabs. It separates what is available from what is installed. Installed items appear only under installed, and return to available when uninstalled, after a confirmation. Installed items with an update also return to available, labelled "new version", until they are updated. The count is then in the store's colour, and the store opens there with the item focused. Cores of both kinds (`category` "cores", Libretro, and "seamless") share one tab, and the focused one says which kind it is.

Items are in a grid of 3D objects, in the format of each console's games (`MediaThing`, as in the saves: a cartridge, a disc or a card). The label is in the colour of the console, with the emulator's icon (`assets/cores`; on a disc it covers the whole face, from `disc/`, with the hole through it) and the console's tag at the bottom. The focused one comes closer and turns, without a box around it. Below each is its state (size, installed or a progress bar). Its name appears there only when there is no room for the details panel.

When there is room, the details panel beside the grid shows the focused item at a large size, with its tags (console, Libretro or Seamless, achievements), author, size, description and state. It never takes the focus. Errors are shown as alerts, not as badges on the cards.

Earlier designs, a column of shelves with a large showcase and a strip describing the focused item, were abandoned because they had two places for the focus and repeated information.

**Downloads.** This page is similar to Steam's:

- **At the top**, the current download, or a message that there is none. It shows the item's card, the current and maximum speed, what is left, a progress bar in MB (which becomes an activity bar during verification and installation), the estimated time and what comes next.
- **Below**, separate lists for the queue, the updates and the history. Each item is one line, with a capsule showing its label and icon, its name, size and console.
- In the queue, each item has its position in a circle. Ok removes it, and the shoulder buttons move it, with the focus following.
- View adds every update to the queue.
- The history shows what the store installed (`installed.json`). X clears it. The items stay installed, and appear again if they are reinstalled.
- Ok on a line does the same as on its card. On an installed item it asks whether to uninstall it. There is no separate button for this, because Y changes pages.

## Updates

CATui updates itself (`library/updates`, `app.updates`). It reads the releases of `catui-plataform/catui` from the GitHub API (`kReleases`) and takes the highest version, without drafts and pre-releases. It does not ask for the one GitHub calls the latest, because that repository also has the releases of the Godot version (`build-zero(0.4.0)`), which are skipped by their tags. It looks 20 seconds after opening. Then, every 2 minutes, `Updates::peek` reads only the address that `releases/latest` redirects to, which has no body and does not use the API limit (60 requests per hour for each address), and looks again only if that version is newer. If a Godot release is marked as the latest, new versions are only found at the next start. It never does this during a game, or if `Settings::updates` is off. Nothing is downloaded until the player asks for it, on the updates page of the system section.

1. **Look.** The tag of the release is the version (`v1.1.0`). Its package is `CATui-<version>-linux.zip` or `CATui-<version>-windows.zip` (`-windows-unsigned.zip` when there is no signed one), and its SHA-256 is the `digest` GitHub gives.
2. **Download.** `download_command` brings it, and the same script as the store (`place_package`) checks it and extracts it to `update/new`. `update/ready.json` is written last, so an update that is downloaded but not installed is still offered the next time CATui opens.
3. **Restart.** CATui starts the new program from `update/new` with `update-into <folder> <process>` and closes. A running program cannot be overwritten on Windows, so the new one waits for the old one to end, replaces its files and opens it from its usual folder.

The new files are first copied beside the old ones, and then each name is swapped with a rename. If one fails, those already swapped go back, the old version opens and the page says so. Only the names in the package are replaced: anything else in the folder stays.

On Linux, the new program is run once before it is offered (`catui help`, `Step::Try`), because a CATui built from source may be on a system older than the ones the releases run on. If it does not run, nothing is replaced and the button opens the page of the release.

This works for the packages of the releases and for what `build.sh` puts in `dist`, which the package of the release then replaces. On Android, on other processors, and for the program in `build` (without `assets` beside it), the page and the notification still say that there is a new version, and the button opens its page on GitHub.

## Mods

Players can replace buttons and sounds with their own files (`library/mods`). The guide for making them is `docs/mods.md`, with a Portuguese version in `docs/mods.pt-BR.md`. It will become a page of the website. Any name that changes here has to change there too.

Each replacement is a file named after what it replaces (`xbox_a.png`, `nav.ogg`). CATui looks for it in this order:

1. The profile's folder (`mods/inputs`, `mods/sounds`), for items changed individually.
2. The current pack (`Settings::prompts`, `Settings::sounds`).
3. CATui's own files.

The options are in settings > interface > catui customs > icons and sounds, and their changes are applied by `App::wear_mods`. The rows of these pages keep fixed positions, with the ones that may appear or disappear at the end. Open subpages are identified by position (`path_`), so a pack that arrives while one is open does not move it.

CATui includes three button packs, all CC0 (`third_party`): Kenney's pixel art pack (the default), Kenney's smooth pack and Xelu's.

**Importing packs.** Packs from the internet can be used as they are. A small Python script, like the store's, finds the best file for each item by common names and copies only those, renamed. No path from the package is ever used, and the app never has to guess names.

**Pictures.** An image more than 32 pixels high is not treated as pixel art. It is a `Fine` with alpha (`Canvas::fine_clear`), drawn at window resolution. What is below it is kept with its own alpha, so the glass of a panel, not the sharp backdrop, shows around a round button. Its size is based on the full square of the file, so the shoulder buttons of a pack stay shorter than its round buttons. It is read once, when first needed.

**Sounds.** The mixer (`Mixer::sources`) reads WAV, Ogg Vorbis and MP3 with one decoder (`Mixer::Sound`). Interface sounds are cut at 12 s, in case a whole song is chosen by mistake. Music with a different sample rate changes the rate of its stream when it starts.

## Discord

CATui can show what the player is playing on their Discord profile (Rich Presence, settings > system > integrations). It belongs to the profile and is on by default. This information leaves the computer, so the first-time setup asks, with the focus on yes, and nothing is told before the answer or while nobody is playing (the start, `Settings::inside`).

It uses the same Discord application as the Godot version (`kApplication` in `core/discord.cpp`, the ID from `discord_rpc.gd`), which already has the pictures (`catui_logo`).

- **In a game**, it shows its name, console, picture and the time since it opened, with the system of the device in small (`platform_linux`, `platform_windows`, `platform_android`, uploaded to the application from `art/tools/make_discord.py`). Discord accepts pictures only by address (`ArtBook::web_picture`). It uses the one chosen under "on discord" in the game editor, whose gallery contains only iiDB and LaunchBox pictures, since they have an address (`web_art_of`). Otherwise it uses the first of those.
- **In the menus**, it shows the cat and the time since CATui opened.
- **In a party**, it also shows how many players are in it ("1 of 4"). Discord puts this next to the state, so in the menus the state is "in a party". The party ID it requires is random, because the party code would let anyone join.
- The activity shows the name of the game ("Playing <game>", `status_display_type`), not CATui's. Anything Discord detects by itself among the running programs ("dkb", with a question mark) comes from Discord, not from CATui.

`Discord` implements the protocol directly: JSON frames through `DiscordLink`. On a computer they go to `discord-ipc-N`, by `LocalLink` in platform (a Unix socket, including the locations used by the Flatpak and Snap versions, or a Windows pipe). It runs on the main thread without waiting, because a local connection answers immediately. The link is read once per second. When Discord is not running, CATui looks for it every 5 s, and only while there is something to show. Nothing else is tried during a frame.

`App::presence` rebuilds the activity only when the open game changes, when its name or picture does because the player chose another match, or when the size of the party changes. Each frame only compares numbers, and the elapsed time continues.

On Android the same messages go to a service of the app of Discord (`DiscordLink.java`), the one its Social SDK uses for an activity without signing in. The SDK itself isn't used, since it's closed and large. The differences: the name of the application has to be sent, its pictures are known only by their id, and times are in milliseconds. The link is closed when CATui leaves the screen, because it keeps the app of Discord awake and nothing is being played. If Discord refuses, it's tried again after a minute, since each try can start its app.

Without a window (tests, `shot`), CATui never connects to Discord.

## Android

`platforms/android/build.sh` builds the same source code with the NDK, without Gradle. The differences are:

- **The app is a library** (`libmain.so`) loaded by SDL's activity. What CATui runs separately (covers, core options, the party, media) is still a separate program. Android packages can only install programs named `lib<name>.so`, so `beside()` provides those names, and `libcatui.so` contains the same `main` for CATui's own commands. SDL does not start processes on Android by default. `deps.sh` enables it, which requires Android 9 (`posix_spawn`).
- **Folders.** The activity sets them in the same environment variables as on Linux. Settings and data are inside the app, and `HOME` is the `CATui` folder in the device's storage, which contains `roms`. The app targets Android 9 (`targetSdkVersion` 28), because later versions do not let apps read a folder as regular files. The assets are one ZIP in the package, extracted once per installation.
- **Background.** Android may end the app without warning, so the game writes its battery memory as soon as another app comes to the front (`Screen::rest`). Where the player is (`Screen::place`) is kept in `resume.json`. If Android opens an activity it had ended (it then gives it a saved state), CATui goes straight there, without the boot nor the choice of a profile. After a restart of the device or an app closed by the player, it starts as usual.
- **No core comes in the package**, as on the other systems: all of them are in the store, with one for 32-bit devices (`android/arm32`) and one for 64-bit ones (`android/arm64`). Android has no Python, so a small shell script checks the hash and installs the file (`download_command` and `place_package` in `library/store`). On the reference device Mesen only reaches 34 frames per second, so FCEUmm is the NES core. Snes9x is too slow there for games with the SA-1 chip, like Kirby Super Star (about 25 frames per second), and Snes9x 2010 is the alternative (about 54).
- **Emulators are apps the player installs**, not part of the store. `emulators()` has a list of its own there (`EmulatorApp`: the systems, the activities and the intent of each), and a game opens in the app instead of in a `Session`. The loading screen stays until the app covers it (`make_opening` does the same for any other app), and the screen the game was opened from is put back while CATui is hidden (`Loading::rest`). The dock, the save states and the options of the game do not exist there, and the BIOS, keys, saves and controls belong to the app.
  - The app reads the game through `GameFiles`, a content provider that gives it that one file, so the player does not have to give it access to the games folder. Discs made of several files (`.cue`, `.gdi`) only open if the app can read their folder by itself.
  - Since Android 13 an intent that does not match a filter of the app is refused, as if the app was not there. Each emulator gets exactly the action and extra it declares, the same as in ES-DE.
  - What is installed is asked again when the player comes back to CATui (`launcher::returns`), so the games of a new emulator appear without a restart.
- **Switch games run in a core too**, Eden, only for 64-bit devices with about 8 GB of memory: a game takes more than 4 GB. It is built from its own repository, `catui-eden`.
  - It keeps everything in `system/eden` (`core_home`). The keys and the firmware there are links to the ones of the Switch emulators, and the saves a link to the profile, as with the emulators (`prepare_core`, `settle_saves`).
  - The frame rate in the stats is the one of the game (`Session::own_threads`): CATui asks for 60 frames per second, and the core repeats the last one until there is another.
  - No cover is made by running it (`make_covers`): it would take all the memory while the player is in the library.
  - Eden draws with Vulkan to what it takes for a window: a queue of GPU buffers (`AImageReader`). A frame never goes through the processor, and `CoreGl` needs no Vulkan.
  - **The game is shown by Android, not by CATui** (`session/underlay`, Android 10 and later). Each buffer goes to a layer of the system under the window (`CATUI_ENVIRONMENT_UNDERLAY`, `session/catui_libretro.h`), and the window has a transparent hole there (`Frame::below`). Drawing the frames with OpenGL took the graphics card from the game: 38 frames per second instead of 60.
  - **Nothing is drawn while only the game changes.** The interface is given to the graphics card only when it is different (`Over`, in `main.cpp`). The performance stats change all the time, so they have a layer of their own, written by the processor (`Underlay::patch`). Drawn with the rest, they cost about 9 frames per second.
  - With a screen filter, the colour blind mode or the dock, and before Android 10, the core draws its last buffer into the framebuffer of `CoreGl`, as any other core.
  - **In the background** Android destroys the window, and the layer goes with it. The main loop stops until the app returns (`away`), because SDL runs it once more and that would start the game again, and `pause` makes a new layer.
  - It emulates in threads of its own, which go on when CATui stops asking for frames. `SET_AUDIO_CALLBACK` is how it is told to stop, under the dock and in the background.
  - **Shaders.** The core says how many it is building (`CATUI_ENVIRONMENT_SHADERS`): the loading screen counts the ones kept from other times, and the game has a small notice, updated 4 times per second at most.
  - **GPU drivers** (`library/drivers`): packages of adrenotools in `system/eden/gpu_drivers`, one folder each. The core lists them as the option `eden_gpu_driver`, so the settings and the panel of the game change it like any other option. They are found in the releases of the repositories the app of Eden uses, and the SHA-256 GitHub gives is checked. The driver is loaded when the game opens, so a change waits for the next time.
- **PlayStation 2 games run in a core**, ARMSX2 (64-bit devices), built from its own repository, `catui-armsx2`, with the parts it shares with Eden: the window (`AImageReader`), the layer under CATui and the GPU drivers (`armsx2_gpu_driver`, the same packages, by a link).
  - It is the same emulator as PCSX2, so it uses the same pages, BIOS and memory cards (`core_files("armsx2")`). It takes the first BIOS it finds in `system/pcsx2/bios`, so `prepare_core` links only the chosen one there.
  - Its LSFG 3.1 reads the `Lossless.dll` linked by `prepare_core`. Upstream only allows it with Turnip on Adreno 6xx. A patch makes it work with the driver of the device, which is the faster one there: in Shadow of the Colossus, 30 frames per second became 60, and 37 with Turnip. ARMSX2 turns it off for good on a device where the GPU was lost while it ran (`lsfg_lost_device.txt` in its cache). Our core forgets that when a game is opened or frame generation is turned on, so one failure only lasts until then.
  - Save states are about 15 MB. The core asks for 70, and `save_state` leaves the zeros at the end out of the file.
  - The first picture takes about 10 seconds: the console itself starts and reads the disc.
- **Files.** The app targets Android 9 (API 28), so the storage permission it asks for at the start gives real paths to everything in the shared storage, and the [file manager](#file-manager) works as on the other systems. Only `Android/data` and `Android/obb` stay closed. Writing to an SD card is up to the device. With the picker of the system, Android answers with the address of a document: `Chosen` turns it into a path, or a copy in the cache if it has none, and `folders.cpp` opens the one for folders, which SDL doesn't have.
- **Performance stats.** Temperatures come from the thermal zones of the kernel. Many devices do not let apps read `/proc/stat`, and then only the usage of the game is shown. The reference device does not report the usage of its GPU.
- **Slow processors.** The reference device has a Cortex-A53 at 1.3 GHz and a Mali-G31 (720p), and runs the home and SNES games at nearly 60 frames per second. This is thanks to `kPlain` and the three rotating textures (see [Presenter on slow graphics cards](#presenter-on-slow-graphics-cards)), and to compiling for the features every processor with Android 9 has.
- **Vibration.** Every press has a sound, so `App::tick` also vibrates when a finger caused one (`core/haptics`, `platforms/android/haptics.cpp`): weaker for moving the focus than for a press. The setting (interface, "touch vibration") is only listed on devices that can vibrate.
- **Orientation.** SDL ignores the one in the manifest and lets a resizable window rotate, so `main.cpp` also asks for landscape.
- **Remote controls** work as a keyboard with directions, Ok, back and menu. In a game, back opens the dock and Ok is A. Back also opens the dock on the home and the apps screen, because some devices keep the menu button for themselves.
- **Home screen, only if the player wants.** A setting (system, "home screen of the device") makes CATui open at startup and with the home button, and adds a screen with the other apps to the dock, because without it they could not be reached. The screens only use `core/launcher.hpp`, which other systems answer with "not supported". Everything else is in `platforms/android`: `launcher.cpp` and `Launcher.java`.
  - The `HOME` entry in the manifest is an `activity-alias` that stays disabled until the player turns the setting on. Otherwise Android would ask everyone who installs CATui which home screen to use.
  - The system asks the player to confirm. The setting is not saved by CATui: it is on when Android says that CATui is the home screen. If the player refuses, or chooses another one later, the entry is disabled again.
  - Android restarts CATui once when it becomes the home screen, because the entry is another activity for the system and SDL only supports one. An open game saves its battery memory first. The icon opens `CATui.java`, which only goes to the entry in use. If it opened CATui itself, each change between the icon and the home button would restart the app and lose the open game.
  - The home button brings CATui back from another app to where the player was. Only when CATui is already in front does it do something there.
  - Each app is stored like a game of a system of its own (`library/app_art`, in `media/android/<package>`), so the iiDB gallery, the downloads and the choices of the player are the same code as for games. iiDB lists apps together with games, so an app is searched by its English name and only accepted if the name is the same and it exists for Android or iOS.
  - The home button goes to the home of CATui, or opens the dock if it is already there. An open game stays paused, as with the dock.

To test it on a device:

```bash
adb shell am start -n xyz.catui.app/.Main --es test probe --esa args window,/data/data/xyz.catui.app/cache/a.png,home,4
```

This runs the script words of `catui window` with separate folders. `finger:320x180` holds a finger there, and `finger:` lifts it. `--es env "CATUI_PARTY_SERVER=ws://127.0.0.1:8000"` sets variables for it, so with `adb reverse` it can be in a party of a server on the computer. `adb logcat -s catui` shows how the time of each frame was spent. `libcatui.so mcp`, through `run-as`, runs CATui on the device without a window, which is how a party between it and a computer is tested.

## Windows

`platforms/windows/build.sh` uses the same compiler and steps on Linux and Windows, so what is tested on one is what the other builds. The result is a single folder that needs no installation. The differences are:

- **UTF-8.** The manifest (`platforms/windows/utf8.manifest`) makes Windows use UTF-8 for text. Paths are `std::string`, as on Linux, and wide strings are used only for starting programs.
- **Version.** It comes from `project()` in `CMakeLists.txt`, and `platforms/windows/program.rc.in` adds it to the three programs, because code signing requires them to match. `.github/workflows/release.yml` builds a release from its tag and has it signed (`docs/code-signing.md`).
- **Python** is included (`python/`) for the store's scripts, because Windows does not have it. `Job` uses it in place of `python3`. curl is the system's. In scripts passed to it, write a backslash as `'\\'` and never put one before a double quote: SDL miscounts it on the Windows command line, and Python receives a truncated script.
- **Log.** `find_terminal` writes to the terminal CATui was opened from. If there is none, it writes to `logs/catui.txt`. A crash records its location there, by module and offset.
- **`catui_party`** sets its pipes to binary mode. In the Windows text mode the data was altered, and a four-player party lost sync.

### PC games

A PC game (`seamless_windows.cpp`) keeps its own real window, without a frame, exactly where CATui's is, and has the focus. It receives the keyboard, mouse and controllers directly. Nothing is injected into it, because anti-cheat software would reject it, which is not a concern on Linux.

While CATui has nothing to draw over the game, the game's own window is what the player sees (`Session::show_alone`). CATui waits right below it, without capturing or presenting, and only looks 10 times per second if there is something to draw, so the game runs as it does outside CATui. `game_alone` in `main.cpp` decides this from the canvas, so anything drawn over a game is covered without being listed anywhere. The window of the game must also be exactly the size of CATui's.

When something appears over the game (the dock, a notice, a screen filter, the stats), CATui's window goes above it and lets clicks through (`WS_EX_TRANSPARENT`). It shows the image of the game as Windows composes it: `Windows.Graphics.Capture` provides a Direct3D 11 texture, which OpenGL uses directly (`WGL_NV_DX_interop`, in `present.cpp`). The image does not go through the CPU unless the driver lacks this extension, and the log then says "copied". This is expensive on any computer, because the game is copied and composed again at each refresh of the monitor, so never keep something small always visible over a game. CATui's keys are read while the game has the focus and are passed to SDL as events.

- **Going above the game.** CATui first captures a frame and draws it while still below, then goes above. In the opposite order, the last picture it drew would flash. The dock pauses the game only after this.
- **Changes of size.** The capture starts again when the game's window changes size. With only a new pool, a window that lost its frame was still cropped to its old size.
- **The taskbar.** The button of the game is removed, and Windows 10 refuses to capture a window without one. The capture item is created while the button is there and kept for the whole game, because it still works after that. It only works outside the main thread, so `Capture::from` uses a thread of its own.
- **Windows out of place.** The player should never see the game's window outside CATui, or CATui over another program. A session thread (`keep`) is notified by Windows of each new window, of each focus change, and when CATui's window moves, is resized or is minimized, which the game follows. CATui stays on top only while it or the game has the focus, and takes the focus only while the player is there. Windows does not let other programs move a window whose program is not responding, and games often stop responding for seconds after opening one. So the first window opens minimized (`STARTUPINFO`) and is restored once it is in place, unless CATui covers the whole screen. This only works for the first window of the first process. Later ones, and games that change to full screen by themselves, are thrown off the screen (`throw_far`) and come back once they answer and can be resized: Windows moves a busy window at once if the call neither resizes it nor announces the change (`SWP_NOSIZE`, `SWP_NOSENDCHANGING`), any other call waits for the game. At most a frame is seen outside.
- **Games that take the monitor.** Older games enter exclusive full screen by themselves, whatever their arguments say. Moved, they take the monitor again, so moving them never ends. They have to leave it themselves: `Placed::leave_full` sends them Alt+Enter, only once they refuse their place, because the shortcut also enters full screen. If CATui is in full screen too, the game is already in its place and is left alone. Windows may then give no picture of it (`Session::shows_itself`), so the loading card stops waiting for one, and the dock can open the first time over black.
- **Clickteam Fusion games** (Five Nights at Freddy's and many others, `is_fusion` by the class name inside the program) change the resolution, go over everything and draw nothing if moved before they leave full screen. The job of the game forbids changing the resolution (`JOB_OBJECT_UILIMIT_DISPLAYSETTINGS`, not for other games, which may close when they can't), Alt+Enter is sent until they have a title bar, and meanwhile they are out of the screen and transparent (`veil`), with the loading card over them.
- **Games that keep their title bar.** Some put it back each time it's taken (`Placed::insists`). They are placed by what is inside of them, which leaves the frame under that of CATui or out of the monitor, and the capture is cut to the inside (`Capture::inner`). They are only shown by their own window when the frame can't be seen (`shows_frame`).
- **Games that don't scale** (the first Five Nights at Freddy's, not the fourth) draw in a window inside of their own, and it keeps its size when theirs grows. That is how they are told apart (`Placed::own`). They are left at that size below CATui, which captures and draws them larger. They read the mouse by its place on the screen, so `follow` moves their hidden window along with the cursor, to have under it the same point the picture shows there (`Desktop::left` and the others say where the picture is). Nothing is put into the game for that. In a CATui smaller than the game the picture is still cut.
- **A paused game** is suspended and can't follow CATui. If CATui gets smaller or moves with the dock open, the game is thrown off the screen, and is placed again when it goes on.
- **Unreal games** get their place in the command line (`unreal_place`), so their window is created inside CATui instead of as large as the screen.
- **The loading card stays until the game's window is in place without its title bar.** The title bar counted as a picture, and the card gave way to seconds of black.
- **What a program asks first.** Message boxes and launchers (`Seen`) are not the game. They are kept off the screen and answered there (`Behind`), each by a thread of its own, while the loading card stays:
  - a message with a single button (ok, close, continue) is closed. If the game then ends, its text is what CATui says.
  - Unreal's warning about old graphics drivers, a box of its own or the one of Windows, is answered with no, which only declines to open a web page.
  - in a launcher, the button that plays is pressed, found by its exact text through UI Automation. That works for every toolkit with accessibility, off the screen, and puts nothing into the program.
  - a message with a real choice is shown at once, since it could be about the player's saves. So is a launcher whose button isn't found in 15 seconds, or that opens nothing 20 seconds after it (a login, an update). They are shown by their own window, in the middle of CATui, not captured: stretching their image made clicks miss the buttons. A message that comes when the game is already open is shown too.
  Only launchers smaller than CATui are recognized, and those made with Chromium or Qt only if they can't be resized, since games are made with them too.
- **Errors of Windows.** Games inherit an error mode without message boxes, so one that crashes or lacks a DLL just ends, and CATui says it. Console windows are not created.
- **CATui's title bar.** Clicks go through the whole window while it covers a game, so this is turned off while the cursor is on the title bar or the borders.
- **Another program in front.** The game is still shown by its own window, with CATui below it. Otherwise it would be captured and drawn all the time behind that program.
- **Pausing.** When the dock opens, CATui takes the focus first and then suspends the processes (`NtSuspendProcess`). In the opposite order, the suspended window kept the focus.
- **Closing.** All the processes of a game are in a Windows job, which closes with CATui. Closing a game first asks it to close (`WM_CLOSE`) and ends it after three seconds, on that same thread, so the app never waits.

### Emulators on Windows

Standalone emulators are not available on Windows. Their data folders are selected through XDG, and their saves are links. Deleting a Windows link (a junction) as a folder would delete the saves inside it.

## Running CATui without a window

This part will be called the CATui Runtime (see [Not implemented yet](#not-implemented-yet)).

Everything that can be done without the window is a `Command` in `src/api` (`commands()`), executed on a `Host`: an `App` without a window that advances only when told to, at 60 frames per second. It is drawn only when an image is requested and before each button press, because the player acts on what is visible. The same commands therefore always produce the same image.

- `catui shot` runs a script, whose words become commands.
- `catui call` runs one command.
- `catui mcp` keeps a `Host` running and accepts commands as JSON-RPC on stdin and stdout. Only the protocol is written to stdout: `take_stdout` redirects anything a core prints to stderr.

A terminal interface or another platform should use these same commands, never a second way to open a game or press a button.

### Mouse pointer

The pointer is the system's cursor with CATui's own pictures (`gfx/cursor`: an arrow and a hand), so it costs nothing per frame. `Host::look` draws the same picture where the system would show it.

Screens can hide it with `pointer()`. Using a controller also hides it until the mouse moves (`Input::pointer`). It disappears in a puff and pops back, from the middle of its picture. Each size is generated once (`Cursor`), in a frame with room for the largest one and with the tip at the point it indicates.

## Not implemented yet

- **Seamless**: more than one player and their order, controllers in Cemu and RPCS3, and the PS3 firmware (RPCS3).
- **Windows**: standalone emulators, the temperature of the processor in the stats, and PC games that are started by another program, such as a launcher that is already running.

**CATui Runtime** is the name chosen for the part that runs games without the interface, for other frontends and the terminal: `src/session`, `src/library`, `src/input` and `src/audio`, without `src/ui`. Its library will be `libcatui`, and the terminal command will still be `catui`. "Core" was avoided because it means the emulator in Libretro, and "framework" was avoided too. It is not separate yet, but screens already know only `Session`, and `Host` runs without a window.
