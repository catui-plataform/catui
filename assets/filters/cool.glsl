// pt: Frio
// en: Cool
// order: 6
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    return mix(c, clamp(c * vec3(0.91, 1.0, 1.08), 0.0, 1.0), u_strength);
}
