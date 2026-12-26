# Customizing buttons and sounds

You can replace two parts of CATui with your own files:

- **Icons**: the controller buttons and keyboard keys shown on the screen.
- **Sounds**: the interface sounds and the music.

Both are in **settings > interface > catui customs**, on the **icons** and **sounds** pages.

CATui includes three button packs: **Kenney Pixel** (the default, in pixel art), **Kenney** and **Xelu**.

This guide is also available in [Portuguese](mods.pt-BR.md).

- [Quick start](#quick-start)
- [Making a pack](#making-a-pack)
- [Buttons and keys](#buttons-and-keys)
- [Sounds and music](#sounds-and-music)
- [Using packs made for other projects](#using-packs-made-for-other-projects)
- [Using a single sprite sheet](#using-a-single-sprite-sheet-advanced)
- [File locations](#file-locations)
- [Troubleshooting](#troubleshooting)

## Quick start

### Use a pack from the internet

1. Download the pack as a ZIP file. You do not need to extract it or rename anything.
2. In CATui, open **icons** or **sounds** and choose **bring a zip**. You can also drop the ZIP onto the window while that page is open.
3. The pack is applied immediately. Use left and right on **pack** to switch between the packs you have.

If you have already extracted the pack, use **bring a folder** instead.

### Change a single button or sound

On the same page, select the button or sound you want to change:

| Action | Keyboard | Controller (Xbox) |
|---|---|---|
| **change**: choose your file, with any name | Enter | A |
| **listen** (sounds only) | N | X |
| **take mine away**: go back to the one in the current pack | F | Y |

You can also drop a file onto the window to replace the selected item. Buttons are grouped by device: keyboard, Xbox, PlayStation and Nintendo.

Individual changes take priority over any pack.

## Making a pack

A pack is a folder, or a ZIP of one. **Each file name determines what the file replaces.** Include only what you want to change; CATui uses its own files for the rest.

Example of a button pack:

    my-buttons/
        pack.json            (optional)
        xbox_a.png
        xbox_b.png
        playstation_cross.png
        key_return.png

Example of a sound pack:

    my-sounds/
        pack.json            (optional)
        nav.wav
        ok.ogg
        back.mp3
        home.ogg

The file name for each item is listed below. CATui also shows it under the name of the button or sound.

Use only lowercase letters, with no spaces or accents. Buttons and sounds must be in separate packs.

### pack.json

This optional file sets the name and author of the pack. Without it, CATui uses the name of the ZIP or folder.

    {
      "name": "My Buttons",
      "by": "Your name",
      "license": "CC0"
    }

If the pack contains a `license.txt` or `credits.txt` file, CATui keeps it.

## Buttons and keys

File names follow the pattern `device_button.png`.

### Image format

| | |
|---|---|
| Type | PNG with a transparent background. JPG and BMP also work, without transparency |
| Recommended size | 128 x 128 pixels, up to 8 MB |
| Pixel art | Up to 32 pixels high. Pixels stay square, like the rest of CATui |
| Other styles | More than 32 pixels high. Shown smoothly, at the resolution of the screen |
| Colours | Test with the light and dark themes. A white icon needs an outline to be visible on the light theme |
| Margin | Leave a small margin and use the same canvas size for every icon, so that they match |

CATui creates the pressed state itself, so you do not need a second image.

### Controllers

| Button | Xbox | PlayStation | Nintendo |
|---|---|---|---|
| bottom | `xbox_a` | `playstation_cross` | `nintendo_b` |
| right | `xbox_b` | `playstation_circle` | `nintendo_a` |
| left | `xbox_x` | `playstation_square` | `nintendo_y` |
| top | `xbox_y` | `playstation_triangle` | `nintendo_x` |
| left shoulder | `xbox_lb` | `playstation_l1` | `nintendo_l` |
| right shoulder | `xbox_rb` | `playstation_r1` | `nintendo_r` |
| left trigger | `xbox_lt` | `playstation_l2` | `nintendo_zl` |
| right trigger | `xbox_rt` | `playstation_r2` | `nintendo_zr` |
| left stick pressed | `xbox_ls` | `playstation_l3` | `nintendo_ls` |
| right stick pressed | `xbox_rs` | `playstation_r3` | `nintendo_rs` |
| start | `xbox_menu` | `playstation_options` | `nintendo_plus` |
| select | `xbox_view` | `playstation_share` | `nintendo_minus` |
| home | `xbox_xbox` | `playstation_ps` | `nintendo_home` |
| d-pad up | `xbox_dpad_up` | `playstation_dpad_up` | `nintendo_dpad_up` |
| d-pad down | `xbox_dpad_down` | `playstation_dpad_down` | `nintendo_dpad_down` |
| d-pad left | `xbox_dpad_left` | `playstation_dpad_left` | `nintendo_dpad_left` |
| d-pad right | `xbox_dpad_right` | `playstation_dpad_right` | `nintendo_dpad_right` |
| d-pad, left and right | `xbox_dpad_horizontal` | `playstation_dpad_horizontal` | `nintendo_dpad_horizontal` |
| d-pad, up and down | `xbox_dpad_vertical` | `playstation_dpad_vertical` | `nintendo_dpad_vertical` |

The last two are shown when both directions change an option.

### Keyboard

These keys appear on CATui's own screens, so they are the most important ones:

| Key | File | Key | File |
|---|---|---|---|
| arrows | `key_up` `key_down` `key_left` `key_right` | Home | `key_home` |
| Enter | `key_return` | Page Up | `key_pageup` |
| Backspace | `key_backspace` | Page Down | `key_pagedown` |
| Space | `key_space` | letters | `key_q` `key_e` `key_f` `key_n` |

These appear only when setting the buttons of a game:

- letters and numbers: `key_a` to `key_z`, `key_0` to `key_9`
- function keys: `key_f1` to `key_f12`
- `key_escape`, `key_tab`, `key_delete`, `key_insert`, `key_end`, `key_keypad_enter`
- `key_left_shift`, `key_left_ctrl`, `key_left_alt`

## Sounds and music

### Audio format

| | |
|---|---|
| Type | WAV, OGG (Vorbis) or MP3 |
| Size | Up to 64 MB |
| Interface sounds | Up to 12 seconds. Longer sounds fade out and stop |
| Music | Any length. It loops, so the end should lead into the start |

### Navigation

| File | When it plays |
|---|---|
| `nav` | moving between items |
| `ok` | confirming |
| `back` | going back, or trying something that is not available |
| `open` | opening a menu or window |
| `page` | turning a page or a tab |

### Notifications

| File | When it plays |
|---|---|
| `notice` | a general notification |
| `friend` | a message or invite |
| `alert` | something needs attention |
| `achievement` | earning an achievement |
| `mastery` | completing a game |
| `levelup` | gaining a profile level |

### Events

| File | When it plays |
|---|---|
| `profile` | entering a profile |
| `launch` | opening a game |
| `flash` | saving the framing of a picture |

### Music

| File | Where it plays |
|---|---|
| `home` | home, library and settings screens |

The startup sequence and the cat's animations cannot be changed.

Volume controls are in **settings > audio**.

## Using packs made for other projects

When you add a ZIP or folder, CATui also recognizes common file names and matches them to its own. Subfolders are supported, and the original pack is not changed.

Tested packs:

| Pack | Includes |
|---|---|
| [Input Prompts, by Kenney](https://kenney.nl/assets/input-prompts) (CC0, comes with CATui) | keyboard, Xbox and Nintendo |
| [Free Controller & Key Prompts, by Xelu](https://thoseawesomeguys.com/prompts/) (CC0, comes with CATui) | keyboard, Xbox, PlayStation and Nintendo |
| [Interface Sounds, by Kenney](https://kenney.nl/assets/interface-sounds) (CC0) | button sounds |

Besides the names in this guide, CATui recognizes:

- **Devices**, in the file or folder name: `xbox`, `ps4`, `ps5`, `playstation`, `switch`, `nintendo`, `keyboard`, `key`.
- **Buttons**, such as `xbox_button_color_a`, `PS5_Cross`, `Switch_LB`, `Enter_Key_Light`, `keyboard_arrow_up`.
- **Sounds**, such as `click`, `select` or `confirmation` for `ok`; `hover`, `cursor` or `tick` for `nav`; `cancel` or `close` for `back`; `error` for `alert`; `bgm` or `music` for `home`. Names can end in a number (`click_001`); the first one is used.

If a pack has several versions of a key, CATui prefers light over dark, large over small, and filled over outlined.

Sound matching is approximate. Listen to the result and replace any sound that does not fit.

## Using a single sprite sheet (advanced)

Pixel art buttons can share one image, divided into tiles of equal size. The `pack.json` file gives the position of each button:

    {
      "name": "My sheet",
      "image": "sheet.png",
      "tile": 16,
      "glyphs": {
        "xbox:a": 4,
        "key:return": [16, 2, 1]
      }
    }

- `tile` is the width and height of each tile, in pixels.
- A single number is the index of the tile, starting at 0 and counting from left to right, top to bottom.
- `[tile, columns, rows]` joins several tiles, for example for a wide key.
- Names use `:` instead of the first `_`, as in `xbox:a` and `key:left_shift`.

## File locations

| | Linux | Windows |
|---|---|---|
| Button packs | `~/.local/share/catui2/inputs/<pack>` | `%LOCALAPPDATA%\catui2\inputs\<pack>` |
| Sound packs | `~/.local/share/catui2/sounds/<pack>` | `%LOCALAPPDATA%\catui2\sounds\<pack>` |
| Individual changes | `mods/inputs` and `mods/sounds`, in the profile's data folder | Same as Linux |

The profile's data folder is `catui2/profiles/<profile>`. For profiles created before CATui supported multiple profiles, it is `catui2` itself.

Packs are available to every profile, and each profile chooses which one to use. Individual changes apply only to the profile that made them.

To delete a pack you added, select it and choose **delete** at the end of the page. The packs included with CATui cannot be deleted.

You can also copy a pack into these folders manually. It appears in **pack** if its files use the names in this guide. After editing the files of the current pack, switch to another pack and back, or restart CATui.

## Troubleshooting

| Problem | Solution |
|---|---|
| "no known buttons in it" | CATui did not recognize the file names. Rename the files as described in this guide. Only PNG, JPG and BMP work; SVG is not supported |
| "no known sounds in it" | Rename the files as described in this guide, and use WAV, OGG or MP3 |
| "that pack could not be read" | The ZIP is damaged or has a password. RAR and 7z are not supported: extract the pack and use **bring a folder** |
| "this is not a sound that can be read" | Convert the file to WAV, MP3 or OGG Vorbis. OGG Opus is not supported |
| A button did not change | The pack does not include it. Change it individually in **one by one** |
| You want the original files back | In **pack**, choose **Kenney Pixel** for buttons or **of catui** for sounds. For individual changes, use **take mine away** |

## Sharing a pack

Include only files that you created or have permission to distribute, and state the license in `pack.json`.
