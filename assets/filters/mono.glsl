// pt: Preto e branco
// en: Black and white
// order: 7
vec3 effect(vec2 uv) {
    vec3 c = game(uv);
    return mix(c, vec3(dot(c, vec3(0.299, 0.587, 0.114))), u_strength);
}
