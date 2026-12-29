// See lean.h. "half" and "lerp" are the words of the Vita's compiler; for the test computer they are explained at the top of the text.
#include "lean.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const lean_sums =
"#define H(x) half(x)\n"
// light of lamps, and daylight as far as it gets here
"half3 bh_light(half3 lamp, half open, float4 day) { return lerp(lamp, half3(day.xyz / day.w), open * half(day.w)); }\n"
"half bh_shine(half lit, half gloss) { return gloss * H(2.0) * (half(pow(float(lit), 8.0 * float(gloss))) * H(0.15) + lit * H(0.2)); }\n"
"half3 bh_warm(half lit) { return half3(lit, lit, lit * H(0.9) + H(0.1)); }\n"
"half bh_front(float3 to_light, half4 rough) {\n"
"  return half(normalize(to_light + float3((0.5 - rough.x) * 0.5, (rough.y - 0.5) * 0.5, 0.0)).z);\n}\n"
"half bh_ground_lit(half front, half gloss) { return max(front + H(0.2) * (H(2.0) - gloss), H(0.2)) * (H(1.0) + gloss * H(0.2)); }\n"
"half4 bh_ground(half4 tex, half4 lamp, half4 rough, float3 to_light, half4 paint, half extra, float4 day) {\n"
"  half lit = bh_ground_lit(bh_front(to_light, rough), rough.w);\n"
"  half shine = bh_shine(lit, rough.w);\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) + lamp.xyz * extra;\n"
"  half less = H(1.0) - paint.w * H(0.5), more = paint.w * H(0.5);\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * (light * less + half3(more, more, more)), (tex.w + shine) * less);\n}\n"
"half4 bh_clear(half4 tex, half4 lamp, half4 rough, float3 to_light, half4 paint, half extra, float4 day, float left) {\n"
"  tex = tex * half(clamp((left * 1.01 - float(rough.z)) * 100.0, 0.0, 1.0));\n"
"  half lit = bh_ground_lit(bh_front(to_light, rough), rough.w);\n"
"  half shine = bh_shine(lit, rough.w) * tex.w;\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) + lamp.xyz * extra;\n"
"  half less = H(1.0) - paint.w * H(0.5), more = paint.w * H(0.5);\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * (light * less + half3(more, more, more)), tex.w);\n}\n"
"half4 bh_thing(half4 tex, half4 lamp, half4 rough, float3 side, float3 from_light, half4 paint, float4 day) {\n"
"  half lit = max(half(dot(normalize(side + float3(0.5 - rough.x, rough.y - 0.5, 0.0)), from_light)) + H(0.4), H(0.2));\n"
"  half shine = bh_shine(lit, rough.w), plain = H(1.0) - paint.w;\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) * paint.w + half3(plain, plain, plain);\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * light, tex.w);\n}\n"
"half4 bh_gather(half4 tex, float left, float rough) { return tex * half(clamp((left * 1.01 - rough) * 100.0, 0.0, 1.0)); }\n"
"half4 bh_glow(half4 tex, half4 paint, half night, half how) { return tex * paint * lerp(H(1.0), night, how); }\n"
"half4 bh_cloud(half4 tex, half4 behind, half4 front, half how) { return lerp(behind * tex.w, tex * front, how); }\n"
"half4 bh_sky(half4 one, half4 two, half4 sun) { return lerp(one, two, sun.w) * half4(sun.xyz, H(1.0)); }\n"
// Smooth blocks: how much of the light a side gets is worked out per corner ("front"), not per pixel with the small bumps in its surface. How
// much it shines stays, or black stone would be black; pow() is three squares (within 6 percent up to a gloss of a half, white anyway above).
"half bh_shine_simple(half lit, half gloss) {\n"
"  half t = H(1.0) + gloss * (lit - H(1.0)) * H(0.85);\n  t = t * t; t = t * t; t = t * t;\n  return gloss * (t * H(0.3) + lit * H(0.4));\n}\n"
"half4 bh_ground_simple(half4 tex, half4 lamp, half gloss, float front, half4 paint, half extra, float4 day) {\n"
"  half lit = half(front), shine = bh_shine_simple(lit, gloss), less = H(1.0) - paint.w * H(0.5), more = paint.w * H(0.5);\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) + lamp.xyz * extra;\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * (light * less + half3(more, more, more)), (tex.w + shine) * less);\n}\n"
"half4 bh_clear_simple(half4 tex, half4 lamp, half4 rough, float front, half4 paint, half extra, float4 day, float left) {\n"
"  tex = tex * half(clamp((left * 1.01 - float(rough.z)) * 100.0, 0.0, 1.0));\n"
"  half lit = half(front), shine = bh_shine_simple(lit, rough.w) * tex.w, less = H(1.0) - paint.w * H(0.5), more = paint.w * H(0.5);\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) + lamp.xyz * extra;\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * (light * less + half3(more, more, more)), tex.w);\n}\n"
"half4 bh_thing_simple(half4 tex, half4 lamp, half gloss, float3 side, float3 from_light, half4 paint, float4 day) {\n"
"  half lit = max(half(dot(side, from_light)) + H(0.36), H(0.2)), shine = bh_shine_simple(lit, gloss), plain = H(1.0) - paint.w;\n"
"  half3 light = bh_light(lamp.xyz, lamp.w, day) * bh_warm(lit) * paint.w + half3(plain, plain, plain);\n"
"  return half4((tex.xyz * paint.xyz + half3(shine, shine, shine)) * light, tex.w);\n}\n"
"half4 bh_edge(float2 at) { half d = half(length(at - float2(0.5, 0.5)) * 1.35); return half4(H(0.0), H(0.0), H(0.0), d * d * d); }\n";

#define LOOK(picture, place) "texture2D(" picture ", " place ")"
#define GROUND LOOK("texture", "outTexCoord.xy") ", " LOOK("light_texture", "outLightTexCoord") ", " LOOK("destruct_texture", "outTexCoord.xy") ", outLightNormal, outPaintColor, outTexCoord.z, daylight"
static const struct { const char *name; uint32_t vertex, fragment; bool places; const char *sum; } g_lean[LEAN] = {
    { "Block", 0x7331cd5f, 0xf28be470, true, "bh_ground(" GROUND ")" },
    { "BlockTransparent", 0xb584002a, 0xeabc6245, true, "bh_clear(" GROUND ", outGatherOpacity)" },
    { "StaticDrawCubes", 0xaa616d01, 0xdf23fc71, false, "bh_thing(" LOOK("texture", "outTexCoord") ", " LOOK("light_texture", "outLightTexCoord") ", " LOOK("destruct_texture", "outTexCoord") ", outNormal, outLightNormal, outPaintColor, daylight)" },
    { "WorldObjectNewLighting", 0xe7490b39, 0xce42f8b3, false, "bh_thing(bh_gather(" LOOK("texture", "outTexCoord.xy") ", outTexCoord.z, " LOOK("destruct_texture", "outTexCoord.xy") ".z), artificialLight, "
      LOOK("destruct_texture", "outTexCoord.xy") ", vec3(0.0, 0.0, -1.0), outLightNormal, paintColor, daylight)" },
    { "LightQuads", 0x9ee47987, 0x46d18c44, false, "bh_glow(" LOOK("texture", "outTexCoord.xy") ", outPaintColor, night_fraction, outTexCoord.z)" },
    { "CloudHD", 0x453e0d90, 0x0789bed7, false, "bh_cloud(" LOOK("cloud_texture", "outTexCoord.xy") ", backgroundDayColor, foregroundDayColor, outTexCoord.z)" },
    { "SkyBetter", 0x1e7c2739, 0x1d6a68aa, false, "bh_sky(" LOOK("texture", "outTexCoord.xy") ", " LOOK("texture", "outTexCoord.zw") ", sunColorCloudMix)" },
    { "Vignette", 0xb379b5ed, 0xf3f50577, false, "bh_edge(outTexCoord.xy)" },
};
static bool g_allowed[LEAN], g_simple_allowed[LEAN];
static const char *const g_simple[LEAN] = {      // the same with smooth blocks, for GRAPHICS, BLOCK DETAIL off; none: it stays as it is
    "bh_ground_simple(" LOOK("texture", "outTexCoord.xy") ", " LOOK("light_texture", "outLightTexCoord") ", " LOOK("destruct_texture", "outTexCoord.xy") ".w, outLightNormal.x, outPaintColor, outTexCoord.z, daylight)",
    "bh_clear_simple(" LOOK("texture", "outTexCoord.xy") ", " LOOK("light_texture", "outLightTexCoord") ", " LOOK("destruct_texture", "outTexCoord.xy") ", outLightNormal.x, outPaintColor, outTexCoord.z, daylight, outGatherOpacity)",
    "bh_thing_simple(" LOOK("texture", "outTexCoord") ", " LOOK("light_texture", "outLightTexCoord") ", " LOOK("destruct_texture", "outTexCoord") ".w, outNormal, outLightNormal, outPaintColor, daylight)" };

static uint32_t sum_of(const char *s) {          // FNV-1a
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}
int lean_find(const char *name) {
    for (int i = 0; i < LEAN; i++) if (!strcmp(g_lean[i].name, name)) return i;
    return -1;
}
void lean_allow(int which) { g_allowed[which] = true; }
static bool begins(const char *line, const char *word) { return !strncmp(line, word, strlen(word)); }
static char *make_text(int which, const char *text, bool fragment, bool simple) {
    const uint32_t known = fragment ? g_lean[which].fragment : g_lean[which].vertex, is = sum_of(text);
    if (is != known) return NULL;
    const size_t room = strlen(text) + 1200;
    char *out = malloc(room), *p = out;
    if (!out) return NULL;
    // the lists of what comes in and goes out are the game's; "outTexIndex" is no longer handed on
    for (const char *l = text; *l;) {
        const char *end = strchr(l, '\n');
        const size_t n = end ? (size_t)(end - l) + 1 : strlen(l);
        const bool list = begins(l, "uniform ") || begins(l, "varying ") || begins(l, "attribute ");
        const char *at = strstr(l, "outTexIndex");
        const bool index = g_lean[which].places && at && at < l + n;
        if (fragment ? list && !index : !index) { memcpy(p, l, n); p += n; }
        l += n;
    }
    *p = 0;
    if (fragment) snprintf(p, room - (size_t)(p - out), "void main() { gl_FragColor = %s; }\n", simple ? g_simple[which] : g_lean[which].sum);
    else if (g_lean[which].places) {             // after everything the game does: where in the large picture this corner is, and the light's share
        p = strrchr(out, '}');
        if (!p) { free(out); return NULL; }
        sprintf(p, "%s    outTexCoord = vec3((texCoord.xy / 255.0 * 0.984375 + vec2(0.0078125, 0.0078125) + vec2(position.w, other.z)) / 32.0, texCoord.z / 255.0);\n}\n", simple ? "    outLightNormal.x = max(normalize(outLightNormal).z + 0.385, 0.2);\n" : "");
    }
    return out;
}
char *lean_text(int which, const char *text, bool fragment) { return make_text(which, text, fragment, false); }
char *lean_simple(int which, const char *text, bool fragment) { return g_simple[which] ? make_text(which, text, fragment, true) : NULL; }
bool lean_has_simple(int which) { return g_simple[which] != NULL; }
void lean_allow_simple(int which) { g_simple_allowed[which] = true; }
bool lean_simple_allowed(int which) { return g_simple_allowed[which]; }
int lean_which(const char *text, bool *fragment) {
    const uint32_t is = sum_of(text);
    for (int i = 0; i < LEAN; i++) if (g_lean[i].vertex == is || g_lean[i].fragment == is) { *fragment = g_lean[i].fragment == is; return i; }
    return -1;
}
char *lean_for(const char *text) {
    const uint32_t is = sum_of(text);
    for (int i = 0; i < LEAN; i++) if (g_allowed[i] && (g_lean[i].vertex == is || g_lean[i].fragment == is)) return lean_text(i, text, g_lean[i].fragment == is);
    return NULL;
}
