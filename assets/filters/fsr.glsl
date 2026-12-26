// pt: FSR (aumentar)
// en: FSR (upscaling)
// order: 8
// AMD FidelityFX Super Resolution 1.0 (EASU: Copyright (c) 2021 Advanced Micro Devices, Inc., MIT) in a single pass, with 12 samples
// per pixel along the direction of the edge. The strength controls the sharpening.
float light(vec3 c) { return 0.5 * (c.r + c.b) + c.g; }
void edge(inout vec2 way, inout float much, float w, float up, float left, float here, float right, float down) {
    vec2 d = vec2(right - left, down - up);
    vec2 most = max(max(abs(vec2(right, down) - here), abs(here - vec2(left, up))), vec2(1e-5));
    vec2 l = clamp(abs(d) / most, 0.0, 1.0);
    way += d * w;
    much += dot(l * l, vec2(w));
}
vec3 effect(vec2 uv) {
    vec2 p = uv * u_game - 0.5, base = floor(p);
    p -= base;
    vec2 at[12] = vec2[12](vec2(0, -1), vec2(1, -1), vec2(-1, 0), vec2(0, 0), vec2(1, 0), vec2(2, 0), vec2(-1, 1), vec2(0, 1), vec2(1, 1), vec2(2, 1), vec2(0, 2), vec2(1, 2));
    vec3 c[12];
    float l[12];
    for (int i = 0; i < 12; ++i) c[i] = textureLod(u_image, (base + at[i] + 0.5) / u_game, 0.0).rgb, l[i] = light(c[i]);
    vec2 way = vec2(0.0);
    float much = 0.0;
    edge(way, much, (1.0 - p.x) * (1.0 - p.y), l[0], l[2], l[3], l[4], l[7]);
    edge(way, much, p.x * (1.0 - p.y), l[1], l[3], l[4], l[5], l[8]);
    edge(way, much, (1.0 - p.x) * p.y, l[3], l[6], l[7], l[8], l[10]);
    edge(way, much, p.x * p.y, l[4], l[7], l[8], l[9], l[11]);
    float size = dot(way, way);
    way = size < 1.0 / 32768.0 ? vec2(1.0, 0.0) : way * inversesqrt(size);
    much = much * 0.5;
    much *= much;
    float stretch = 1.0 / max(abs(way.x), abs(way.y));
    vec2 shape = vec2(1.0 + (stretch - 1.0) * much, 1.0 - 0.5 * much);
    float lobe = 0.5 - 0.29 * much, reach = 1.0 / lobe;
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    for (int i = 0; i < 12; ++i) {
        vec2 o = at[i] - p, v = vec2(dot(o, way), dot(o, vec2(-way.y, way.x))) * shape;
        float d = min(dot(v, v), reach), b = 0.4 * d - 1.0, a = lobe * d - 1.0;
        float w = (1.5625 * b * b - 0.5625) * a * a;
        sum += c[i] * w, weights += w;
    }
    vec3 least = min(min(c[3], c[4]), min(c[7], c[8])), most = max(max(c[3], c[4]), max(c[7], c[8]));
    vec3 o = clamp(sum / weights, least, most);
    vec3 around = mix(mix(c[3], c[4], p.x), mix(c[7], c[8], p.x), p.y);
    return clamp(o + (o - around) * 1.5 * u_strength, least, most);  // sharpen, clamped to the original range
}
