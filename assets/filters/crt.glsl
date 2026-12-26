// pt: CRT
// en: CRT
// order: 2
// Curved CRT with phosphor bleeding, scanlines, a color mask and vignette.
// Based on the Flowerwall CRT shader by art-oria (MIT).
vec3 effect(vec2 uv) {
    vec2 d = uv * 2.0 - 1.0;
    vec2 bent = d * (1.0 + dot(d, d) * 0.04 * u_strength) * 0.5 + 0.5;
    if (any(lessThan(bent, vec2(0.0))) || any(greaterThan(bent, vec2(1.0)))) return vec3(0.0);  // outside of the screen
    vec2 texel = vec2(1.0 / u_game.x, 0.0);
    vec3 c = game(bent) * 0.5 + (game(bent + texel) + game(bent - texel)) * 0.2 + (game(bent + 2.0 * texel) + game(bent - 2.0 * texel)) * 0.05;
    float line = fract(bent.y * u_game.y);
    c *= 1.0 - 0.55 * smoothstep(0.4, 1.0, line) * step(2.0, u_screen.y / u_game.y);
    int slot = int(mod(gl_FragCoord.x + floor(gl_FragCoord.y / 3.0) * 1.5, 3.0));
    vec3 mask = slot == 0 ? vec3(1.0, 0.78, 0.78) : slot == 1 ? vec3(0.78, 1.0, 0.78) : vec3(0.78, 0.78, 1.0);
    c *= mix(vec3(1.0), mask, 0.6);
    vec2 v = bent * (1.0 - bent.yx);
    c *= clamp(pow(v.x * v.y * 15.0, 0.3), 0.0, 1.0);
    c *= vec3(1.06, 1.0, 0.94) * 1.32;  // compensate for the scanlines and the mask
    return mix(game(uv), clamp(c, 0.0, 1.0), u_strength);
}
