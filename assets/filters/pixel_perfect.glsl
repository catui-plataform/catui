// pt: Pixel Perfect
// en: Pixel Perfect
// order: 1
// Flat screen from the Godot version, with fine scanlines and an aperture grille in window pixels, a light vignette and a warm tint.
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    vec2 d = uv * 2.0 - 1.0;
    float scan = 1.0 - 0.35 * 0.42 * (0.5 + 0.5 * sin(gl_FragCoord.y * 3.14159265));
    float grille = 1.0 - 0.20 * 0.30 * (0.5 + 0.5 * sin(gl_FragCoord.x * 2.0943951));
    float vignette = 1.0 - smoothstep(0.32, 1.34, dot(d, d)) * 0.40 * 0.72;
    return mix(c, c * vec3(1.03, 0.98, 0.92) * scan * grille * vignette, u_strength);
}
