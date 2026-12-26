// pt: Linhas
// en: Scanlines
// order: 3
// Flat screen with scanlines, a slightly warm tint and a light vignette.
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    float line = fract(uv.y * u_game.y);
    float scan = 1.0 - 0.5 * smoothstep(0.45, 1.0, line) * step(2.0, u_screen.y / u_game.y);  // needs at least 2 window pixels per line
    vec2 d = uv * 2.0 - 1.0;
    float corners = 1.0 - smoothstep(0.5, 1.6, dot(d, d)) * 0.35;
    vec3 tube = c * scan * corners * vec3(1.03, 0.99, 0.93);
    return mix(c, tube, u_strength);
}
