// pt: Quente
// en: Warm
// order: 5
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    vec3 warm = c * vec3(1.07, 1.0, 0.9);
    warm = mix(vec3(dot(warm, vec3(0.299, 0.587, 0.114))), warm, 1.08);
    return mix(c, clamp(warm, 0.0, 1.0), u_strength);
}
