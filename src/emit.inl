// emit.inl - glowing things light their surroundings (#9: the portal lights the ground).
// 1) Every draw with a glowing texture (policy column emissive) is drawn a second time into a small emission buffer: its glow colour, and in alpha the glow times its depth.
// 2) Once per frame that buffer is reduced to 32 x 18 cells (colour, world position). Cells hidden by the scene depth are dropped. The CPU reads the cells a few frames later
//    without waiting (pixel buffers) and groups them into lamps in the world.
// 3) The lamps are kept from frame to frame: they change smoothly, and one that leaves the picture stays where it was. So the light does not depend on where the player looks.
//    (Before, the brightest 16 draws were picked by their place in the draw order. That order changes with the view, so things switched between glowing and not.)
// 4) A full-screen pass adds the light of up to 16 lamps, with distance and surface direction, times the surface colour.
// 5) The strongest lamps cast shadows: from each lit pixel a short walk towards the lamp through the scene depth. Only things in the picture can block the light
//    (Ty in front of the portal does, a wall behind the camera does not).
// ini [emit]: Enable=0, Strength=2.5, Spread=3 (reach, 1 = 400 world units), MaxEmitters=16 (lamps lit at the same time), SkipNames (tex.inl), AutoUntagged=0, Shadows=4 (how many lamps cast shadows, 0 = none),
// ShadowRange=2000 (from the camera; the shadows fade in over the last third).
#include <cstdio>

static int g_emitEnable = 0, g_emitMax = 16, g_emitAuto = 0, g_emitShadows = 4; static float g_emitShRange = 2000.0f; static float g_emitStrength = 2.5f, g_emitSpread = 3.0f;
static const int kEmCW = 32, kEmCH = 18, kEmRing = 4, kEmLamps = 48, kEmLit = 16;
static GLuint g_emitFbo, g_emitVao, g_emitTex, g_emitCell[2], g_emitPbo[kEmRing], g_emitProgCell, g_emitProgLight; static int g_emitW, g_emitH; static bool g_emitInitFail;
static float g_emitPboVP[kEmRing][16]; static bool g_emitPboUsed[kEmRing]; static unsigned g_emitPboFrame[kEmRing]; static int g_emitPboNext;
static unsigned g_emitCount; static bool g_emitCleared, g_emitActive; static unsigned g_emitFrame, g_emitComposed;
static GLint g_progTyEmitLoc[8192];   // per program: tyEmit uniform location (-1 = shader not rewritten, no emission from it)
struct EmLamp { float p[3], c[3], pick, sh; ULONGLONG seen; bool used; }; static EmLamp g_emLamp[kEmLamps]; static float g_emEye[3]; static bool g_emEyeKnown;
typedef void(WINAPI* emDrawBufs_t)(GLsizei, const GLenum*); typedef void(WINAPI* emClearBufv_t)(GLenum, GLint, const GLfloat*); typedef void(WINAPI* emDelTex_t)(GLsizei, const GLuint*);
typedef void(WINAPI* emU1f_t)(GLint, GLfloat); typedef void(WINAPI* emU4v_t)(GLint, GLsizei, const GLfloat*); typedef void(WINAPI* emGenB_t)(GLsizei, GLuint*); typedef void(WINAPI* emBindB_t)(GLenum, GLuint);
typedef void(WINAPI* emBufD_t)(GLenum, ptrdiff_t, const void*, GLenum); typedef void(WINAPI* emGetB_t)(GLenum, ptrdiff_t, ptrdiff_t, void*); typedef void(WINAPI* emReadBuf_t)(GLenum); typedef void(WINAPI* emPS_t)(GLenum, GLint);
static emDrawBufs_t emDrawBufs; static emClearBufv_t emClearBufv; static emDelTex_t emDelTex; static emU1f_t emU1f; static emU4v_t emU4v; static emGenB_t emGenB; static emBindB_t emBindB; static emBufD_t emBufD; static emGetB_t emGetB; static emReadBuf_t emReadBuf; static emPS_t emPS;
static struct { GLint fbo, vp[4], bs, bd; GLboolean blend, scissor, depthTest, cm[4], dm; } emS;

static void LoadEmitConfig() {
    char ini[MAX_PATH]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    g_emitEnable = GetPrivateProfileIntA("emit", "Enable", 0, ini); g_emitMax = std::min(std::max((int)GetPrivateProfileIntA("emit", "MaxEmitters", 16, ini), 0), kEmLit);
    char b[32]; GetPrivateProfileStringA("emit", "Strength", "2.5", b, sizeof b, ini); g_emitStrength = (float)atof(b);
    GetPrivateProfileStringA("emit", "Spread", "3.0", b, sizeof b, ini); g_emitSpread = (float)atof(b); if (!(g_emitSpread >= 0.25f)) g_emitSpread = 0.25f; if (g_emitSpread > 8.0f) g_emitSpread = 8.0f;
    GetPrivateProfileStringA("emit", "ShadowRange", "2000", b, sizeof b, ini); g_emitShRange = std::max((float)atof(b), 1.0f);
    g_emitAuto = GetPrivateProfileIntA("emit", "AutoUntagged", 0, ini); g_emitShadows = std::min(std::max((int)GetPrivateProfileIntA("emit", "Shadows", 4, ini), 0), kEmLit);
    // The location table is filled at link time (EmitOnLink) and must survive a live reload: programs linked before the reload never link again.
    static bool locInit = false;
    if (!locInit) { for (int i = 0; i < 8192; i++) g_progTyEmitLoc[i] = -1; locInit = true; }
    if (g_emitEnable) logf("[emit] enabled: strength %.2f spread %.2f max %d", g_emitStrength, g_emitSpread, g_emitMax);
}

// Shader rewrite (always, so [emit] Enable can be switched live). tyEmit 1 = opaque draw, 2 = weight by the draw's alpha like the engine does (or the transparent border of a card glows too, #100).
// Runs after the decal rewrite, which also ends in the stock output line. TestCompile in glShaderSource falls back to the stock shader on failure.
static bool EmitRewriteFS(std::string& s) {
    const char* kOut = "FINAL_COLOR = diffuseColour;";
    if (s.find(kOut) == std::string::npos || s.find("void main") == std::string::npos || s.find("uniform float tyEmit;") != std::string::npos) return false;
    const char* kLit = "diffuseColour *= light;";
    size_t lit = s.find(kLit);
    // Sun-lit surfaces emit their albedo (before the light multiply). Vertex-lit ones (fire, portal, glow cards) are coloured and faded by that multiply, so they keep it:
    // without it an orange flame on a white texture threw white light, and a faded-out card still threw light at full strength.
    if (lit != std::string::npos && s.find(kLit, lit + 1) == std::string::npos) s.insert(lit, PbrDefine(s, "LIT", 1) ? "vec4 tyEmAlb = diffuseColour;\n  " : "vec4 tyEmAlb = diffuseColour * light;\n  ");
    else lit = std::string::npos;
    ReplaceAll(s, kOut, std::string(lit != std::string::npos ? "" : "vec4 tyEmAlb = diffuseColour;\n  ") +
        "if (tyEmit > 0.5) { vec3 tyE = clamp(tyEmAlb.rgb, 0.0, 1.0) * (tyEmit > 1.5 ? clamp(diffuseColour.a, 0.0, 1.0) : 1.0);\n"
        "    FINAL_COLOR = vec4(tyE, dot(tyE, vec3(0.3333)) * 0.001 / max(gl_FragCoord.w, 1e-6)); } else FINAL_COLOR = diffuseColour;");
    s.insert(s.rfind("void main"), "uniform float tyEmit;\n");
    return true;
}
static void EmitOnLink(GLuint p) {
    if (p < 8192) g_progTyEmitLoc[p] = o_glGetUniformLocation(p, "tyEmit");
}

// One cell of the 32 x 18 grid. u_lens: x A, y B of ndc z = A + B / view depth, zw 1 / projection scale. Output 0: glow x area in the world (rgb), its weight;
// output 1: weighted world position, depth of the scene in the middle of the cell.
static const char* kEmitCell = R"(#version 330
layout(location = 0) out vec4 o0; layout(location = 1) out vec4 o1;
uniform sampler2D u_em; uniform sampler2D u_depth; uniform mat4 u_invVP; uniform vec4 u_lens; uniform vec2 u_cells; uniform int u_zMode;
float SceneZ(vec2 uv) { float d = textureLod(u_depth, uv, 0.0).r; if (d >= 0.99999) return 1e9; if (u_zMode == 0) d = d * 2.0 - 1.0; return u_lens.y / min(d - u_lens.x, -1e-7); }
void main() {
  ivec2 sz = textureSize(u_em, 0); vec2 cell = floor(gl_FragCoord.xy);
  ivec2 a = ivec2(cell / u_cells * vec2(sz)), b = ivec2((cell + 1.0) / u_cells * vec2(sz));
  vec3 I = vec3(0.0), P = vec3(0.0); float W = 0.0;
  for (int y = a.y; y < b.y; y++) for (int x = a.x; x < b.x; x++) {
    vec4 e = texelFetch(u_em, ivec2(x, y), 0); float l = dot(e.rgb, vec3(0.3333));
    if (!(l > 0.004) || !(l < 1e4)) continue;
    float z = clamp(e.a * 1000.0 / l, 1.0, 60000.0); vec2 uv = (vec2(x, y) + 0.5) / vec2(sz);
    if (z > SceneZ(uv) * 1.03 + 10.0) continue;                          // behind something
    vec4 w = u_invVP * vec4(uv * 2.0 - 1.0, u_lens.x + u_lens.y / z, 1.0); vec3 pw = w.xyz / w.w;
    float s = min(1.0, 1.5 / l) * z * z; I += e.rgb * s; P += pw * l * s; W += l * s;   // stacked cards count as at most 1.5 times white
  }
  vec2 px = 2.0 * u_lens.zw / vec2(sz); float k = px.x * px.y;                 // world size of a texel at depth 1
  o0 = vec4(I * k, W * k); o1 = vec4(W > 0.0 ? P / W : vec3(0.0), SceneZ((cell + 0.5) / u_cells));
}
)";
static const char* kEmitLight = R"(
in vec2 uv; out vec4 o;
uniform sampler2D u_scene; uniform vec4 u_p[16]; uniform vec4 u_c[16]; uniform int u_n; uniform float u_strength; uniform float u_reach; uniform vec4 u_eye;
uniform mat4 u_VP; uniform vec4 u_lens; uniform vec4 u_sh[4]; uniform float u_noise;
float SceneW(vec2 q) { float d = textureLod(u_depth, q, 0.0).r; if (d >= 0.99999) return 1e9; if (u_zMode == 0) d = d * 2.0 - 1.0; return u_lens.y / min(d - u_lens.x, -1e-7); }
float LampShadow(vec3 P, vec3 N, vec3 L, float size, vec3 rnd) {   // 1 = lit, 0 = blocked
  float dist = distance(P, L); L += (rnd - 0.5) * size * 0.35;     // a lamp has a size: soft edges, more so further from the blocker
  vec3 S = P + N * (1.5 + 0.004 * distance(P, u_eye.xyz)); vec3 E = mix(S, L, clamp(1.0 - 0.45 * size / dist, 0.25, 1.0));   // stop before the lamp's own frame
  vec4 a = u_VP * vec4(S, 1.0), b = u_VP * vec4(E, 1.0);
  if (a.w < 16.0) return 1.0;
  if (b.w < 16.0) b = mix(a, b, (a.w - 16.0) / (a.w - b.w));        // towards a lamp behind the camera: only up to the camera
  const int NS = 16;
  for (int i = 0; i < NS; i++) {
    float t = (float(i) + rnd.x) / float(NS); t *= mix(t, 1.0, 0.4);   // shorter steps at the start: contact with the ground
    vec4 c = mix(a, b, t); vec2 q = c.xy / c.w * 0.5 + 0.5;
    if (q.x <= 0.0 || q.y <= 0.0 || q.x >= 1.0 || q.y >= 1.0) return 1.0;
    float d = c.w - SceneW(q);
    if (d > 1.0 + 0.004 * c.w && d < 45.0 + 0.03 * c.w) { vec2 g = min(q, 1.0 - q); return 1.0 - smoothstep(0.0, 0.05, min(g.x, g.y)); }   // depth says nothing about thickness: assume about a body's
  }
  return 1.0;
}
void main() {
  if (texture(u_depth, uv).r >= 0.99999) { o = vec4(0.0); return; }
  vec3 P = WorldPos(uv); vec2 px = 1.0 / u_fullSize;
  vec3 l = WorldPos(uv - vec2(px.x, 0)), r = WorldPos(uv + vec2(px.x, 0)), b = WorldPos(uv - vec2(0, px.y)), t = WorldPos(uv + vec2(0, px.y));
  vec3 dx = dot(P - l, P - l) < dot(r - P, r - P) ? P - l : r - P, dy = dot(P - b, P - b) < dot(t - P, t - P) ? P - b : t - P;
  vec3 N = cross(dx, dy); N = dot(N, N) > 1e-12 ? normalize(N) : vec3(0.0);
  if (dot(N, u_eye.xyz - P) < 0.0) N = -N;                                 // towards the viewer: the sign of the cross product depends on the handedness of the game's world
  vec3 e = vec3(0.0); float n0 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + u_noise); vec3 rnd = vec3(n0, fract(n0 * 7.31 + 0.37), fract(n0 * 13.7 + 0.71));
  for (int i = 0; i < u_n; i++) {
    vec3 d = u_p[i].xyz - P; float d2 = dot(d, d), w = clamp(1.0 - d2 / (u_reach * u_reach), 0.0, 1.0);
    if (w <= 0.0) continue;
    vec3 q = u_c[i].rgb * (w * w * max(dot(N, d) / sqrt(d2 + 1.0) * 0.85 + 0.15, 0.0) / (d2 + u_p[i].w));
    float k = u_sh[i >> 2][i & 3];                                        // how far this lamp's shadows are faded in
    if (k > 0.01 && max(q.r, max(q.g, q.b)) * u_strength > 0.015) q *= mix(1.0, LampShadow(P, N, u_p[i].xyz, u_c[i].a, rnd), k);   // only where the light can be seen
    e += q;
  }
  e *= u_strength * 0.3183;
  e /= 1.0 + max(e.r, max(e.g, e.b));                                    // approach full light instead of burning out to white
  vec3 c = texture(u_scene, uv).rgb; float m = max(c.r, max(c.g, c.b));
  o = vec4(e * c * min(1.0 / max(m, 0.001), 2.5) * 0.7, 1.0);           // surface colour; dark surfaces are only assumed to be up to 2.5 times brighter in full light
}
)";

static bool EmitInit(int w, int h) {
    if (g_emitInitFail || w < 64 || h < 64) return false;
    int qw = w / 4, qh = h / 4;
    if (!g_emitProgCell) {
        emDrawBufs = (emDrawBufs_t)GLProc("glDrawBuffers"); emClearBufv = (emClearBufv_t)GLProc("glClearBufferfv"); emDelTex = (emDelTex_t)GLProc("glDeleteTextures"); emU1f = (emU1f_t)GLProc("glUniform1f"); emU4v = (emU4v_t)GLProc("glUniform4fv");
        emGenB = (emGenB_t)GLProc("glGenBuffers"); emBindB = (emBindB_t)GLProc("glBindBuffer"); emBufD = (emBufD_t)GLProc("glBufferData"); emGetB = (emGetB_t)GLProc("glGetBufferSubData"); emReadBuf = (emReadBuf_t)GLProc("glReadBuffer"); emPS = (emPS_t)GLProc("glPixelStorei");
        g_emitProgCell = CompileProg("emit_cell", kVS, kEmitCell, nullptr, nullptr); g_emitProgLight = CompileProg("emit_light", kVS, "#version 330\n", kCommon, kEmitLight);
        if (!g_emitProgCell || !g_emitProgLight || !emDrawBufs || !emClearBufv || !emU1f || !emU4v || !emGenB || !emBindB || !emBufD || !emGetB || !emReadBuf || !emPS) { logf("[emit] shaders or GL entry points missing, light from glowing things off"); g_emitInitFail = true; return false; }
        gx.GenVertexArrays(1, &g_emitVao); gx.GenFramebuffers(1, &g_emitFbo);
        GLint prev = 0; gx.GetIntegerv(0x88ED /*PIXEL_PACK_BUFFER_BINDING*/, &prev); emGenB(kEmRing, g_emitPbo);
        for (GLuint b : g_emitPbo) { emBindB(0x88EB, b); emBufD(0x88EB, kEmCW * kEmCH * 32, nullptr, 0x88E1 /*STREAM_READ*/); } emBindB(0x88EB, (GLuint)prev);
        GLint prevTex; gx.GetIntegerv(0x8069, &prevTex); for (GLuint& t : g_emitCell) t = MakeTex(kEmCW, kEmCH, 0x8814 /*RGBA32F*/, 0x1908); o_glBindTexture(0x0DE1, (GLuint)prevTex);
    }
    if (g_emitW != qw || g_emitH != qh) {
        GLint prevTex, prevFBO; gx.GetIntegerv(0x8069, &prevTex); gx.GetIntegerv(0x8CA6, &prevFBO);
        if (g_emitTex) emDelTex(1, &g_emitTex);
        g_emitTex = MakeTex(qw, qh, 0x881A /*RGBA16F*/, 0x1908 /*RGBA*/); o_glBindTexture(0x0DE1, (GLuint)prevTex);
        o_glBindFramebuffer(0x8D40, g_emitFbo); o_glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, g_emitTex, 0);
        bool ok = gx.CheckFramebufferStatus(0x8D40) == 0x8CD5; o_glBindFramebuffer(0x8D40, prevFBO);
        if (!ok) { logf("[emit] emission framebuffer incomplete, light from glowing things off"); g_emitInitFail = true; return false; }
        g_emitW = qw; g_emitH = qh; g_emitCleared = false; logf("[emit] emission buffer %dx%d", qw, qh);
    }
    return true;
}

static void LateVolSplat(bool begin);   // latefog.inl
// Called right after an emitter draw has been issued: sets up the second draw (the caller re-issues the original gl call, then calls EmitEnd). False = not an emitter.
static bool EmitBegin() {
    if (!g_emitEnable || g_abOff || g_emitActive || !g_emitW || g_curFBO != 0 || g_fxDoneFrame == g_frame /* HUD */ || !g_curProg || g_curProg >= 8192 || !g_texEnable) return false;
    GLuint tex = g_bound2D[g_progDiffUnit[g_curProg] & 31]; GLint loc = g_progTyEmitLoc[g_curProg]; if (loc < 0) return false;
    // Not in the owner's list (146 effect textures: fire, sparks): the game's own draw decides, additive = it adds light. Costs nothing: the blend state is known.
    bool autoEmit = g_emitAuto && MatClass(tex) == MC_UNKNOWN && g_blendOn && g_blendD == 1 && g_texNameById.count(tex);
    if ((!autoEmit && !MatPolicy(tex).emissive) || (TexFlags(tex) & TF_NOLIGHT)) return false;   // sky and reflection maps: tagged as glowing, but no lamp
    // The buffer collects from one RunEmit to the next, not per frame: the portal, fire and crystals are blended AFTER RunEmit (it runs at the depth copy).
    if (g_emitComposed + 1 < g_frame) g_emitCleared = false;
    if (g_emitCount >= 512) return false;
    g_emitCount++; g_emitActive = true; g_emitFrame = g_frame;
    {   // which textures throw light: one log line each, to find a wrongly tagged one from a player's log
        static std::set<GLuint> seen;
        if (seen.size() < 200 && seen.insert(tex).second) { auto it = g_texNameById.find(tex); logf("[emit] source: %s blend=%d %#x/%#x%s", it != g_texNameById.end() ? it->second.c_str() : "?", (int)g_blendOn, g_blendS, g_blendD, g_sceneDepthFrame == g_frame ? " late" : ""); }
    }
    gx.GetIntegerv(0x8CA6, &emS.fbo); gx.GetIntegerv(0x0BA2, emS.vp); gx.GetIntegerv(0x80C9, &emS.bs); gx.GetIntegerv(0x80C8, &emS.bd);
    emS.blend = gx.IsEnabled(0x0BE2); emS.scissor = gx.IsEnabled(0x0C11); emS.depthTest = gx.IsEnabled(0x0B71); gx.GetBooleanv(0x0C23, emS.cm); gx.GetBooleanv(0x0B72, &emS.dm);
    o_glBindFramebuffer(0x8D40, g_emitFbo); o_glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, g_emitTex, 0); o_glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, 0, 0);
    GLenum b0[1] = {0x8CE0}; emDrawBufs(1, b0);
    o_glColorMask(1, 1, 1, 1); o_glDisable(0x0C11); o_glDisable(0x0B71); o_glDepthMask(0);
    if (!g_emitCleared) { static const GLfloat zero[4] = {0, 0, 0, 0}; emClearBufv(0x1800 /*COLOR*/, 0, zero); g_emitCleared = true; }
    o_glViewport(0, 0, g_emitW, g_emitH); o_glEnable(0x0BE2); o_glBlendFunc(1, 1);
    emU1f(loc, emS.blend && emS.bs == 0x0302 /*SRC_ALPHA*/ ? 2.0f : 1.0f); LateVolSplat(true);
    return true;
}
static void EmitEnd() {
    if (!g_emitActive) return;
    if (g_curProg < 8192 && g_progTyEmitLoc[g_curProg] >= 0) emU1f(g_progTyEmitLoc[g_curProg], 0.0f);
    LateVolSplat(false);
    o_glBindFramebuffer(0x8D40, (GLuint)emS.fbo); o_glViewport(emS.vp[0], emS.vp[1], emS.vp[2], emS.vp[3]);
    o_glBlendFunc((GLenum)emS.bs, (GLenum)emS.bd); if (!emS.blend) o_glDisable(0x0BE2);
    if (emS.scissor) o_glEnable(0x0C11); if (emS.depthTest) o_glEnable(0x0B71);
    o_glColorMask(emS.cm[0], emS.cm[1], emS.cm[2], emS.cm[3]); o_glDepthMask(emS.dm);
    g_emitActive = false;
}

static float EmDist2(const float* a, const float* b) { float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }
static float EmLum(const float* c) { return (c[0] + c[1] + c[2]) / 3.0f; }
// Groups the cells of one finished read-back into lamps and moves the kept lamps towards them. vp = the camera the cells were made with.
static void EmitUpdateLamps(const float* cells, const float* vp) {
    static ULONGLONG last; ULONGLONG now = GetTickCount64(); float dt = std::min((now - last) / 1000.0f, 0.25f); last = now;
    const float* c0 = cells; const float* c1 = cells + kEmCW * kEmCH * 4; const int N = kEmCW * kEmCH;
    struct Clu { float p[3], c[3], w; bool border; }; Clu cl[32]; int n = 0; int idx[kEmCW * kEmCH], m = 0;
    for (int i = 0; i < N; i++) { bool ok = c0[i * 4 + 3] > 1.0f; for (int k = 0; k < 4 && ok; k++) ok = fabsf(c0[i * 4 + k]) < 1e12f && fabsf(c1[i * 4 + k]) < 1e12f; if (ok) idx[m++] = i; }
    std::sort(idx, idx + m, [&](int a, int b) { return c0[a * 4 + 3] > c0[b * 4 + 3]; });
    auto Merge = [&](const float* p) { return 90.0f + 0.10f * sqrtf(EmDist2(p, g_emEye)); };
    for (int j = 0; j < m; j++) {
        const float *a = c0 + idx[j] * 4, *p = c1 + idx[j] * 4; int cx = idx[j] % kEmCW, cy = idx[j] / kEmCW; bool border = !cx || cx == kEmCW - 1 || !cy || cy == kEmCH - 1;
        int best = -1; float bd = Merge(p); bd *= bd; for (int k = 0; k < n; k++) { float d = EmDist2(cl[k].p, p); if (d < bd) { bd = d; best = k; } }
        if (best < 0) { if (n == 32) continue; best = n++; memset(&cl[best], 0, sizeof(Clu)); memcpy(cl[best].p, p, 12); }
        Clu& q = cl[best]; float w = q.w + a[3]; for (int k = 0; k < 3; k++) { q.p[k] += (p[k] - q.p[k]) * a[3] / w; q.c[k] += a[k]; } q.w = w; q.border |= border;
    }
    bool hit[kEmLamps] = {}; const float kUp = 1 - expf(-dt / 0.25f), kDown = 1 - expf(-dt / 0.6f), kPos = 1 - expf(-dt / 0.12f);
    for (int j = 0; j < n; j++) {
        int best = -1, freeI = -1; float bd = Merge(cl[j].p) * 1.6f; bd *= bd;
        for (int k = 0; k < kEmLamps; k++) { if (!g_emLamp[k].used) { if (freeI < 0) freeI = k; continue; } float d = EmDist2(g_emLamp[k].p, cl[j].p); if (!hit[k] && d < bd) { bd = d; best = k; } }
        if (best < 0) { if (freeI < 0) continue; best = freeI; EmLamp& L = g_emLamp[best]; memset(&L, 0, sizeof L); L.used = true; memcpy(L.p, cl[j].p, 12); }
        EmLamp& L = g_emLamp[best]; hit[best] = true; L.seen = now; float g = EmLum(cl[j].c) > EmLum(L.c) ? kUp : cl[j].border ? 0.0f : kDown;   // cut by the edge of the picture: it did not get weaker
        for (int k = 0; k < 3; k++) { L.c[k] += (cl[j].c[k] - L.c[k]) * g; if (!cl[j].border || g > 0) L.p[k] += (cl[j].p[k] - L.p[k]) * kPos; }
    }
    for (int k = 0; k < kEmLamps; k++) {
        EmLamp& L = g_emLamp[k]; if (!L.used || hit[k]) continue;
        float q[4]; for (int r = 0; r < 4; r++) q[r] = vp[r] * L.p[0] + vp[4 + r] * L.p[1] + vp[8 + r] * L.p[2] + vp[12 + r];
        bool gone = false;
        if (q[3] > 1.0f && fabsf(q[0]) < 0.9f * q[3] && fabsf(q[1]) < 0.9f * q[3]) {   // it should be in the picture: covered by something (keep it) or no longer there (fade out)
            int cx = std::min(kEmCW - 1, (int)((q[0] / q[3] * 0.5f + 0.5f) * kEmCW)), cy = std::min(kEmCH - 1, (int)((q[1] / q[3] * 0.5f + 0.5f) * kEmCH));
            gone = c1[(cy * kEmCW + cx) * 4 + 3] > q[3] * 0.95f;
        }
        if (gone) for (float& c : L.c) c *= expf(-dt / 0.4f);
        if (EmLum(L.c) < 1.0f || now - L.seen > 120000 || EmDist2(L.p, g_emEye) > 6000.0f * 6000.0f) L.used = false;
    }
    static ULONGLONG lastLog; if (now - lastLog > 10000) { lastLog = now; int u = 0; for (auto& L : g_emLamp) u += L.used; logf("[emit] lamps: %d in this picture, %d kept, %d draws", n, u, (int)g_emitCount);
        int m2 = 0; for (auto& L : g_emLamp) if (L.used && m2++ < 6) logf("[emit]   lamp at %.0f,%.0f,%.0f size %.0f colour %.2f/%.2f/%.2f, camera %.0f away", L.p[0], L.p[1], L.p[2], sqrtf(EmLum(L.c)), L.c[0] / EmLum(L.c), L.c[1] / EmLum(L.c), L.c[2] / EmLum(L.c), sqrtf(EmDist2(L.p, g_emEye))); }
}

// Once per frame at the end of the opaque scene (after GI, before the fog): cells, read-back, lamps, light.
static void RunEmit(int w, int h) {
    if (!g_emitEnable || g_abOff || !g_haveVP || !EmitInit(w, h)) return;
    float invVP[16]; if (!Invert4(g_sceneVP, invVP) || fabsf(invVP[11]) < 1e-12f) return;
    const float* v = g_sceneVP; float eye[3] = {invVP[8] / invVP[11], invVP[9] / invVP[11], invVP[10] / invVP[11]};
    if (g_emEyeKnown && EmDist2(eye, g_emEye) > 3000.0f * 3000.0f) for (auto& L : g_emLamp) L.used = false;   // another place: level change, respawn
    memcpy(g_emEye, eye, sizeof eye); g_emEyeKnown = true;
    GLint prevFBO, prevRead, prevVP[4], prevVAO, prevProg, prevBS, prevBD, prevUnit, prevTex[2], prevPack; GLboolean prevCM[4], prevDM, blend, depth, cull, stencil, scissor;
    gx.GetIntegerv(0x8CA6, &prevFBO); gx.GetIntegerv(0x8CAA, &prevRead); gx.GetIntegerv(0x0BA2, prevVP); gx.GetIntegerv(0x85B5, &prevVAO); gx.GetIntegerv(0x8B8D, &prevProg); gx.GetIntegerv(0x88ED, &prevPack);
    gx.GetIntegerv(0x80C9, &prevBS); gx.GetIntegerv(0x80C8, &prevBD); gx.GetBooleanv(0x0C23, prevCM); gx.GetBooleanv(0x0B72, &prevDM); gx.GetIntegerv(0x84E0, &prevUnit);
    for (int i = 1; i >= 0; i--) { o_glActiveTexture(0x84C0 + i); gx.GetIntegerv(0x8069, &prevTex[i]); }
    blend = gx.IsEnabled(0x0BE2); depth = gx.IsEnabled(0x0B71); cull = gx.IsEnabled(0x0B44); stencil = gx.IsEnabled(0x0B90); scissor = gx.IsEnabled(0x0C11);
    gx.BindVertexArray(g_emitVao); o_glDisable(0x0B71); o_glDisable(0x0B44); o_glDisable(0x0B90); o_glDisable(0x0C11); o_glDisable(0x0BE2); o_glDepthMask(0); o_glColorMask(1, 1, 1, 1);
    auto U = [](GLuint p, const char* n) { return o_glGetUniformLocation(p, n); };
    // a finished read-back (at least 2 frames old, so asking for it does not wait for the graphics card)
    static float cells[kEmCW * kEmCH * 8];
    for (int i = 0; i < kEmRing; i++) if (g_emitPboUsed[i] && g_frame - g_emitPboFrame[i] >= 3) {
        emBindB(0x88EB, g_emitPbo[i]); emGetB(0x88EB, 0, sizeof cells, cells); g_emitPboUsed[i] = false; EmitUpdateLamps(cells, g_emitPboVP[i]); break; }
    if (g_emitComposed != g_frame && !g_emitPboUsed[g_emitPboNext]) {
        if (!g_emitCleared) {   // nothing glowed since the last time: an empty buffer, so that lamps can fade
            o_glBindFramebuffer(0x8D40, g_emitFbo); o_glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, g_emitTex, 0); o_glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, 0, 0);
            GLenum b0[1] = {0x8CE0}; emDrawBufs(1, b0); static const GLfloat zero[4] = {0, 0, 0, 0}; emClearBufv(0x1800, 0, zero); }
        float r3 = v[3] * v[3] + v[7] * v[7] + v[11] * v[11], A = (v[2] * v[3] + v[6] * v[7] + v[10] * v[11]) / r3, B = v[14] - A * v[15];
        float p00 = sqrtf((v[0] * v[0] + v[4] * v[4] + v[8] * v[8]) / r3), p11 = sqrtf((v[1] * v[1] + v[5] * v[5] + v[9] * v[9]) / r3);
        o_glBindFramebuffer(0x8D40, g_emitFbo); o_glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, g_emitCell[0], 0); o_glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, g_emitCell[1], 0);
        GLenum b2[2] = {0x8CE0, 0x8CE1}; emDrawBufs(2, b2); o_glViewport(0, 0, kEmCW, kEmCH);
        GLuint p = g_emitProgCell; o_glUseProgram(p); gx.Uniform1i(U(p, "u_em"), 0); gx.Uniform1i(U(p, "u_depth"), 1); gx.Uniform1i(U(p, "u_zMode"), g_aoZMode); o_glUniformMatrix4fv(U(p, "u_invVP"), 1, 0, invVP);
        gx.Uniform4f(U(p, "u_lens"), A, B, 1.0f / p00, 1.0f / p11); gx.Uniform2f(U(p, "u_cells"), (float)kEmCW, (float)kEmCH);
        o_glActiveTexture(0x84C1); o_glBindTexture(0x0DE1, g_sceneDepthTex); o_glActiveTexture(0x84C0); o_glBindTexture(0x0DE1, g_emitTex);
        o_glDrawArrays(4, 0, 3);
        int i = g_emitPboNext; g_emitPboNext = (i + 1) % kEmRing; emBindB(0x88EB, g_emitPbo[i]); emPS(0x0D05 /*PACK_ALIGNMENT*/, 4);
        const size_t half = kEmCW * kEmCH * 16;
        emReadBuf(0x8CE0); o_glReadPixels(0, 0, kEmCW, kEmCH, 0x1908, 0x1406, (void*)0); emReadBuf(0x8CE1); o_glReadPixels(0, 0, kEmCW, kEmCH, 0x1908, 0x1406, (void*)half); emReadBuf(0x8CE0);
        g_emitPboUsed[i] = true; g_emitPboFrame[i] = g_frame; memcpy(g_emitPboVP[i], v, 64);
        o_glFramebufferTexture2D(0x8D40, 0x8CE1, 0x0DE1, 0, 0);
    }
    emBindB(0x88EB, (GLuint)prevPack);
    g_emitComposed = g_frame; g_emitCleared = false; g_emitCount = 0;   // the next glowing draw starts a new cycle
    // the lamps that matter most here, eased in and out so that a change of rank is not a jump
    int ord[kEmLamps], n = 0; float key[kEmLamps];
    for (int k = 0; k < kEmLamps; k++) if (g_emLamp[k].used) { key[k] = EmLum(g_emLamp[k].c) / (EmDist2(g_emLamp[k].p, eye) + 40000.0f) * (g_emLamp[k].pick > 0.5f ? 1.3f : 1.0f); ord[n++] = k; }
    std::sort(ord, ord + n, [&](int a, int b) { return key[a] > key[b]; });
    static ULONGLONG lastT; ULONGLONG now = GetTickCount64(); float ease = 1 - expf(-std::min((now - lastT) / 1000.0f, 0.25f) / 0.2f), easeSh = 1 - expf(-std::min((now - lastT) / 1000.0f, 0.25f) / 0.5f); lastT = now;
    float up[kEmLit][4], uc[kEmLit][4], us[kEmLit] = {}; int lit = 0, shN = 0;
    for (int j = 0; j < n; j++) {
        EmLamp& L = g_emLamp[ord[j]]; L.pick += ((j < g_emitMax ? 1.0f : 0.0f) - L.pick) * ease; if (j >= kEmLit) continue;
        float ds = sqrtf(EmDist2(L.p, eye)) / g_emitShRange, near01 = std::min(std::max((1.0f - ds) * 3.0f, 0.0f), 1.0f); bool want = shN < g_emitShadows && near01 > 0; shN += want;
        L.sh += ((want ? 1.0f : 0.0f) - L.sh) * easeSh; us[lit] = L.sh * near01;   // by distance, and slowly when another lamp takes the place: nothing pops in
        memcpy(up[lit], L.p, 12); up[lit][3] = EmLum(L.c) * 0.35f + 900.0f; for (int c = 0; c < 3; c++) uc[lit][c] = L.c[c] * L.pick; uc[lit][3] = sqrtf(EmLum(L.c)); lit++;   // w: the lamp's own size, so nothing blows up close to it
    }
    if (lit && g_colorCopyTex) {
        o_glBindFramebuffer(0x8D40, 0); o_glViewport(0, 0, w, h); o_glColorMask(1, 1, 1, 0); o_glEnable(0x0BE2); o_glBlendFunc(1, 1);   // RGB only: alpha is the GI source mask
        GLuint p = g_emitProgLight; o_glUseProgram(p); gx.Uniform1i(U(p, "u_depth"), 0); gx.Uniform1i(U(p, "u_scene"), 1); gx.Uniform1i(U(p, "u_zMode"), g_aoZMode); gx.Uniform1i(U(p, "u_n"), lit);
        o_glUniformMatrix4fv(U(p, "u_invVP"), 1, 0, invVP); gx.Uniform2f(U(p, "u_fullSize"), (float)w, (float)h); gx.Uniform1f(U(p, "u_strength"), g_emitStrength); gx.Uniform1f(U(p, "u_reach"), 400.0f * g_emitSpread); gx.Uniform4f(U(p, "u_eye"), eye[0], eye[1], eye[2], 0.0f);
        float r3 = v[3] * v[3] + v[7] * v[7] + v[11] * v[11], A = (v[2] * v[3] + v[6] * v[7] + v[10] * v[11]) / r3;
        o_glUniformMatrix4fv(U(p, "u_VP"), 1, 0, v); gx.Uniform4f(U(p, "u_lens"), A, v[14] - A * v[15], 0.0f, 0.0f); emU4v(U(p, "u_sh"), 4, us);
        gx.Uniform1f(U(p, "u_noise"), g_jitterOn ? (float)(g_frame & 7) * 0.61803f : 0.0f);   // the noise only moves when the anti-aliasing averages it over frames
        emU4v(U(p, "u_p"), lit, &up[0][0]); emU4v(U(p, "u_c"), lit, &uc[0][0]);
        o_glActiveTexture(0x84C1); o_glBindTexture(0x0DE1, g_colorCopyTex); o_glActiveTexture(0x84C0); o_glBindTexture(0x0DE1, g_sceneDepthTex);
        o_glDrawArrays(4, 0, 3);
        g_sceneModified = true;   // bloom reads the engine's colour copy: it must include the emitted light
    }
    for (int i = 1; i >= 0; i--) { o_glActiveTexture(0x84C0 + i); o_glBindTexture(0x0DE1, (GLuint)prevTex[i]); } o_glActiveTexture((GLenum)prevUnit);
    o_glBindFramebuffer(0x8D40, (GLuint)prevFBO); o_glBindFramebuffer(0x8CA8, (GLuint)prevRead); o_glViewport(prevVP[0], prevVP[1], prevVP[2], prevVP[3]);
    o_glUseProgram((GLuint)prevProg); gx.BindVertexArray((GLuint)prevVAO);
    o_glBlendFunc((GLenum)prevBS, (GLenum)prevBD); if (blend) o_glEnable(0x0BE2); else o_glDisable(0x0BE2);
    if (depth) o_glEnable(0x0B71); if (cull) o_glEnable(0x0B44); if (stencil) o_glEnable(0x0B90); if (scissor) o_glEnable(0x0C11);
    o_glColorMask(prevCM[0], prevCM[1], prevCM[2], prevCM[3]); o_glDepthMask(prevDM);
}
