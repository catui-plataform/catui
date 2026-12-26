# Screen filters

Each `.glsl` file in this folder is a screen filter that players can apply to any game. To add one, create a new file here; no C++ changes are needed.

## Writing a filter

A filter is written in GLSL 3.30 and defines one function:

```glsl
vec3 effect(vec2 uv)
```

It returns the colour at `uv`, which goes from `0,0` at the top left of the game image to `1,1` at the bottom right.

The first lines set the name in both languages and the position in the list. Lower numbers come first:

```glsl
// pt: Nome em português
// en: Name in English
// order: 10
```

## Available inputs

| Name | Type | Description |
|---|---|---|
| `game(vec2 uv)` | `vec3` | Colour of the game at `uv`, with square pixels at any scale |
| `u_image` | `sampler2D` | The game image, for reading individual pixels with `textureLod(..., 0)` |
| `u_game` | `vec2` | Size of the game image, in its own pixels |
| `u_screen` | `vec2` | Size of the game on the screen, in window pixels |
| `u_strength` | `float` | Intensity chosen by the player, from 0 to 1 |
| `u_time` | `float` | Time in seconds, for animated effects |
| `gl_FragCoord` | `vec4` | The window pixel being drawn |

## Example

```glsl
// pt: Mais escuro
// en: Darker
// order: 90
vec3 effect(vec2 uv) {
    return game(uv) * mix(1.0, 0.5, u_strength);
}
```

If a filter does not compile, CATui leaves it out and prints the error to the terminal.
