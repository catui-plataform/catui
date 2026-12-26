// pt: LCD
// en: LCD
// order: 4
// Handheld LCD with a thin grid between the pixels and a slight green tint.
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    vec2 cell = fract(uv * u_game);
    vec2 edge = 1.5 * u_game / u_screen;  // 1.5 window pixels at any scale
    float grid = (cell.x < edge.x || cell.y < edge.y) && u_screen.y / u_game.y >= 3.0 ? 0.72 : 1.0;
    vec3 screen = c * grid * vec3(0.96, 1.0, 0.94) + vec3(0.02, 0.03, 0.02);
    return mix(c, screen, u_strength);
}
