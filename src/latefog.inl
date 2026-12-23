// latefog.inl - volumetric fog for draws that come AFTER the fog pass (water, fire, glow, particles, leaf cards).
// RunAtmos fogs FB0 once, at the engine's depth copy. Everything the engine blends on top afterwards kept its full, unfogged colour: fire shone
// through the haze and the water surface was a dark sheet over the already fogged river bed, so the (fogged) lilies and rocks looked too bright.
// The older [fog] LateBoost / WaterBoost / FoliageBoost / LateEmitBoost keys could not fix that: they multiply the engine's own distance fog,
// which is x + clamp((depth - z) * w) * y, i.e. still zero for anything nearer than the level's fog start.
// Here the engine's fragment shaders look the pixel up in the same froxel volume, at the pixel's own distance, with the same grading as the fog pass.
// Per program: tyFog[4] (0 = off, the state for every draw before the fog pass) and the volume on texture unit kLateUnit.
// ini [fog]: LateVolume=1 (0 = off, the old multipliers apply again). Diag=1 logs each late texture once.
static int g_lateVol = 1;                               // [fog] LateVolume
static const int kLateUnit = 15;                        // highest unit every GL 3+ driver has per stage; the engine binds no 3D textures
static unsigned g_lateVolFrame = ~0u;                   // frame in which RunAtmos left a valid volume bound
static float g_lateBlock[4][4];                         // [0] mode, volA, maxDist, slices  [1] 1/w, 1/h, 1/p00, 1/p11  [2] haze rgb, fog saturation  [3] hue lock, desaturation, lift
static GLint g_lateLoc1[8192]; static unsigned char g_lateMode[8192]; static unsigned g_lateStamp[8192]; static unsigned g_lateDraws;
static std::string BedFixGLSL(const std::string& s, const char* out, const char* tex2d);   // light.inl
static bool GLAtLeast(int wantMaj, int wantMin);          // tess.inl
typedef void(WINAPI* lfU1i_t)(GLuint, GLint, GLint); typedef void(WINAPI* lfU4v_t)(GLuint, GLint, GLsizei, const GLfloat*);
static lfU1i_t lfU1i; static lfU4v_t lfU4v;

enum { LV_OFF = 0, LV_ALPHA = 1, LV_ADD = 2, LV_MUL = 3, LV_PREMUL = 4, LV_MUL2 = 5 };

static const char* kLateFogFn = R"GLSL(
uniform vec4 tyFog[4]; uniform sampler3D tyFogVol;
vec4 TyLateFog(vec4 c) {
  vec2 suv = gl_FragCoord.xy * tyFog[1].xy, ndc = suv * 2.0 - 1.0;
  float dd = min(length(vec3(ndc * tyFog[1].zw, 1.0)) / max(gl_FragCoord.w, 1e-9), tyFog[0].z);   // 1 / gl_FragCoord.w = view depth; flat screen quads have w = 1 and stay clear
  float s = log(1.0 + dd * (exp(tyFog[0].y) - 1.0) / tyFog[0].z) / tyFog[0].y, n = tyFog[0].w;
  vec4 v = TY_TEX3D(tyFogVol, vec3(suv, max(s - 0.5 / n, 0.5 / n)));
  if (s < 1.0 / n) v = mix(vec4(0.0, 0.0, 0.0, 1.0), v, s * n);
  const vec3 LW = vec3(0.2126, 0.7152, 0.0722);
  v.rgb = mix(vec3(dot(v.rgb, LW)), v.rgb, tyFog[2].w);
  v.rgb = mix(v.rgb, tyFog[2].rgb / max(dot(tyFog[2].rgb, LW), 1e-3) * dot(v.rgb, LW), tyFog[3].x);
  float omT = 1.0 - v.a, mode = tyFog[0].x;
  if (mode > 4.5) return vec4(mix(vec3(0.5), c.rgb, v.a), c.a);                 // 2x multiply: neutral is 0.5
  if (mode > 2.5 && mode < 3.5) return vec4(mix(vec3(1.0), c.rgb, v.a), c.a);   // multiply: neutral is 1
  if (mode > 1.5 && mode < 2.5) return vec4(c.rgb * v.a, c.a);                  // additive glow: the haze only takes light away, the background already has the in-scatter
  float cov = mode > 3.5 ? c.a : 1.0;                                           // premultiplied colour: in-scatter only where the draw covers
  c.rgb = mix(c.rgb, vec3(dot(c.rgb, LW)), clamp(tyFog[3].y * omT, 0.0, 1.0));
  c.rgb = mix(c.rgb, tyFog[2].rgb * cov, clamp(tyFog[3].z * omT, 0.0, 1.0));
  return vec4(c.rgb * v.a + v.rgb * cov, c.a);
}
)GLSL";

static bool LateVolSupported() {   // checked once: compute (the froxel volume) and glProgramUniform. The sampler MUST be pointed at its own unit at link time, or the program would not draw.
    static int ok = -1;
    if (ok < 0) {
        lfU1i = (lfU1i_t)o_wglGetProcAddress("glProgramUniform1i"); lfU4v = (lfU4v_t)o_wglGetProcAddress("glProgramUniform4fv");
        ok = lfU1i && lfU4v && o_wglGetProcAddress("glDispatchCompute") && GLAtLeast(4, 3) ? 1 : 0;
        logf("[latefog] in-shader fog for late draws: %s", ok ? "available" : "not available on this GL, old multipliers stay in use");
    }
    return ok == 1;
}
// Depth-only shaders (shadow casters) carry the engine's "#define FINAL_COLOR finalColor" but never declare or write the output: nothing to fog there.
static bool LateFogUses(const std::string& s, const char* name) {   // true when name appears outside #define lines
    for (size_t p = s.find(name); p != std::string::npos; p = s.find(name, p + 1)) {
        size_t b = s.rfind('\n', p); b = s.find_first_not_of(" \t", b == std::string::npos ? 0 : b + 1);
        if (s.compare(b, 7, "#define") != 0) return true;
    }
    return false;
}
// Last rewrite in the chain: the shader's own main is renamed and a new main applies the fog to whatever it wrote (works for early returns too).
static bool LateFogRewriteFS(std::string& s) {
    if (!LateVolSupported() || s.find("tyFogVol") != std::string::npos || s.find("gl_FragData") != std::string::npos) return false;
    const char* out = LateFogUses(s, "FINAL_COLOR") ? "FINAL_COLOR" : LateFogUses(s, "gl_FragColor") ? "gl_FragColor" : nullptr;
    size_t m = s.rfind("void main"); if (!out || m == std::string::npos) return false;
    int ver = 110; size_t vp = s.find("#version"); if (vp != std::string::npos) sscanf(s.c_str() + vp + 8, "%d", &ver);
    s.replace(m, 9, "void tyMain0");
    std::string fn = std::string("\n#define TY_TEX3D ") + (ver >= 130 ? "texture" : "texture3D") + kLateFogFn;
    s.insert(m, fn);
    s += std::string("\nvoid main() { tyMain0(); if (tyFog[0].x > 0.5) ") + out + " = TyLateFog(" + out + ");"
      + (s.find("uniform vec4 tyBed[4];") != std::string::npos ? BedFixGLSL(s, out, ver >= 130 ? "texture" : "texture2D") : "") + " }\n";
    return true;
}
static void LateFogOnLink(GLuint p) {
    if (p >= 8192) return;
    g_lateLoc1[p] = 0; g_lateMode[p] = LV_OFF; g_lateStamp[p] = ~0u;
    GLint smp = o_glGetUniformLocation(p, "tyFogVol"), blk = o_glGetUniformLocation(p, "tyFog");
    if (smp >= 0 && lfU1i) lfU1i(p, smp, kLateUnit);
    if (blk >= 0 && lfU4v) g_lateLoc1[p] = blk + 1;
}
static int LateBlendMode() {
    if (!g_blendOn) return LV_ALPHA;                                    // opaque late draw
    if (g_blendD == 1) return LV_ADD;
    if (g_blendS == 0x0306 && g_blendD == 0x0300) return LV_MUL2;        // DST_COLOR, SRC_COLOR
    if ((g_blendS == 0x0306 && g_blendD == 0) || (g_blendS == 0 && g_blendD == 0x0300)) return LV_MUL;
    if (g_blendS == 1 && g_blendD == 0x0303) return LV_PREMUL;
    return LV_ALPHA;
}
static void LateVolSet(GLuint p, int mode) {
    if (g_lateMode[p] == mode && (mode == LV_OFF || g_lateStamp[p] == g_frame)) return;
    g_lateBlock[0][0] = (float)mode; lfU4v(p, g_lateLoc1[p] - 1, 4, &g_lateBlock[0][0]);
    g_lateMode[p] = (unsigned char)mode; g_lateStamp[p] = g_frame;
}
// Before every engine draw. Returns true when this draw is fogged through the volume (the old engine-fog multipliers must then stay out).
static bool LateVolDraw() {
    GLuint p = g_curProg; if (p >= 8192 || !g_lateLoc1[p]) return false;
    bool late = g_lateVol && g_lateVolFrame == g_frame && g_curFBO == 0 && g_fxDoneFrame != g_frame && !DrawIsText();   // text in the world stays clear of the fog
    LateVolSet(p, late ? LateBlendMode() : LV_OFF);
    if (late) g_lateDraws++;
    return late;
}
// The second draw of a glowing thing into the emission buffer is not fogged: a lamp is as strong in haze as without it.
static bool g_lateSplat;
static void LateVolSplat(bool begin) { GLuint p = g_curProg; if (p < 8192 && g_lateLoc1[p] && (begin ? (g_lateSplat = g_lateMode[p] != LV_OFF) : g_lateSplat)) LateVolSet(p, begin ? LV_OFF : LateBlendMode()); }
