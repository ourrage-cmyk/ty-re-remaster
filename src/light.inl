// light.inl — natural lighting for the engine's shaders (shadow tint, hemisphere ambient, foliage translucency) + shared per-program parameter block.
// LightRewriteFS(s): called in glShaderSource after the PBR + shadow-patch rewrites, on every fragment shader; returns true if modified.
//   * shadow tint:   the engine darkens shadowed pixels with a neutral `diffuse *= 1 - shadowAmount*0.5`. We multiply by a cool, saturated shade colour
//                    (derived from the level fog colour + sky blue) weighted by shadowAmount, and re-saturate, so shadows read as sky-lit shade instead of grey.
//   * hemisphere:    normal-based sky (cool, from above) / ground-bounce (warm, from below) modulation of the vertex/dynamic light on lit variants.
//   * foliage:       grass keeps its own saturated colour in shade and is lifted (light transmitted through leaves) instead of greying out.
// All values are uniforms (tyLt[6], set per program per frame by LightApply) -> live reload via tyrender\reload. See EnsureLtDecl in tyrender.cpp for the layout.
// Config tyrender.ini [light]: Enable=1 ShadowTint=1 ShadowTintAmount=0.45 TintFromFog=0.35 ShadowSaturation=0.25 Hemisphere=1 HemisphereAmount=0.30 HemisphereStatic=0.5
//                              Foliage=1 FoliageAmount=0.5
static int g_ltEnable = 1, g_ltShadowTint = 1, g_ltHemi = 1, g_ltFoliage = 1;
static float g_ltTintAmt = 1.0f, g_ltFogMix = 0.15f, g_ltResat = 0.0f, g_ltHemiAmt = 0.10f, g_ltHemiStatic = 0.5f, g_ltFoliageAmt = 0.10f, g_ltFill = 0.015f, g_ltCool = 0.22f, g_ltDepth = 0.12f; static int g_ltSkipSkin = 1;
static float g_shZOff = 0.0f, g_shSkinBias = 0.0f, g_shClose = 0.0f; static int g_ltView = 0, g_shPlane = 0; static float g_shPlaneClamp = 0.004f;
static std::unordered_map<GLuint, GLint> g_ltLoc; static std::unordered_map<GLuint, unsigned> g_ltStamp;
static float g_ltSky[3] = {0.50f, 0.66f, 1.0f}; static bool g_ltSkyInit;

static void LoadLightConfig() {
    char ini[MAX_PATH]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir); char b[32];
    g_ltEnable = GetPrivateProfileIntA("light", "Enable", 1, ini); g_ltShadowTint = GetPrivateProfileIntA("light", "ShadowTint", 1, ini);
    g_ltSkipSkin = GetPrivateProfileIntA("light", "SkipCharacters", 1, ini); g_ltHemi = GetPrivateProfileIntA("light", "Hemisphere", 1, ini); g_ltFoliage = GetPrivateProfileIntA("light", "Foliage", 1, ini);
#define LF(key, def, var) GetPrivateProfileStringA("light", key, def, b, sizeof b, ini); var = (float)atof(b);
    LF("ShadowTintAmount", "1.0", g_ltTintAmt) LF("TintFromFog", "0.15", g_ltFogMix) LF("ShadowSaturation", "0.0", g_ltResat) LF("ShadeCool", "0.22", g_ltCool) LF("ShadowDepth", "0.12", g_ltDepth)
    LF("HemisphereAmount", "0.10", g_ltHemiAmt) LF("HemisphereStatic", "0.5", g_ltHemiStatic) LF("FoliageAmount", "0.10", g_ltFoliageAmt) LF("ShadowFill", "0.015", g_ltFill)
#undef LF
    g_ltWaterShade = GetPrivateProfileIntA("light", "WaterShade", 0, ini);   // 0 = water keeps the engine's own shadow colour (#82: the tint turned shaded water blue next to the lilies), 1 = tint it like the ground
    g_ltFoliageShade = GetPrivateProfileIntA("light", "PlantShade", 1, ini);   // 1 = shadows on flowers and leaves never get darker than in the original game
    g_ltView = GetPrivateProfileIntA("debug", "ShadowView", 0, ini);   // restart-only: 1 = show the shadow term alone (white = lit, black = shadow)
    g_shPlane = GetPrivateProfileIntA("shadows", "PlaneBias", 1, ini);   // #103: receiver-plane bias on by default (set 0 to revert)
    GetPrivateProfileStringA("shadows", "PlaneClamp", "0.004", b, sizeof b, ini); g_shPlaneClamp = (float)atof(b);
    logf("[light] config (%s): view=%d plane=%d clamp=%.4f slices=%d mapscale=%d", ini, g_ltView, g_shPlane, g_shPlaneClamp, GetPrivateProfileIntA("ao", "Slices", -1, ini), GetPrivateProfileIntA("shadows", "MapScale", -1, ini));
    GetPrivateProfileStringA("shadows", "SlopeBias", "1.0", b, sizeof b, ini); g_shZOff = (float)atof(b);
    GetPrivateProfileStringA("shadows", "SkinBias", "0", b, sizeof b, ini); g_shSkinBias = (float)atof(b);
    GetPrivateProfileStringA("shadows", "CloseCracks", "0", b, sizeof b, ini); g_shClose = (float)atof(b);   // live, optional: 1 = fill 1-3 texel light gaps between casters (grid filter only); not needed for S1
    g_ltStamp.clear();
}

static bool LightRewriteFS(std::string& s) {
    if (!g_ltEnable) return false;
    if (g_dbgForce & 16) { static int once; if (!once++) logf("[fallback] FORCED invalid light shader rewrite -> must fall back"); s += "\n#error forced fallback test\n"; return true; }
    bool grass = s.find("uniform float alphaRef;") != std::string::npos && s.find("lightDirMatrix") == std::string::npos && s.find("diffuseColour.w = 1.0;") != std::string::npos;
    const char* kRecv = "diffuseColour.xyz *= lightReceive;";
    // debug view (live, [debug] ShadowView=1 + reload): shows the shadow term alone. Marker is consumed below (tint) or here (characters / no tint).
    const char* kView = " if (tyLt[6].y > 0.5) diffuseColour.xyz = vec3(1.0 - shadowAmount * 2.0);";
    if (s.find(kRecv) != std::string::npos && s.find("float shadowAmount") != std::string::npos) {
        EnsureLtDecl(s); ReplaceAll(s, kRecv, std::string(kRecv) + kView); }
    bool doTint = g_ltShadowTint && s.find(kRecv) != std::string::npos && s.find("float shadowAmount") != std::string::npos;
    bool doHemi = g_ltHemi && s.find("diffuseColour *= light;") != std::string::npos && s.find("P_IN lowp vec3 v_normal;") != std::string::npos && !grass;
    if (g_ltSkipSkin && PbrDefine(s, "SKIN", 1)) { doTint = false; doHemi = false; }
    if (g_dbgWater & 8) { doTint = false; doHemi = false; }   // DebugWater bit 8 (issue #5 bisect): all programs   // characters keep the engine shading (no tint)
    if (!doTint && !doHemi) return s.find(kView) != std::string::npos;
    EnsureLtDecl(s);
    std::string h = "const vec3 TY_LUM = vec3(0.2126, 0.7152, 0.0722);\n";
    if (doTint) {
        h += "uniform float tyShadeOff;   // 1 = water draw ([light] WaterShade=0): plain engine shadow, no cool tint, extra depth or sky fill; 2 = plant; 3 = text in the world\n"
             "uniform vec4 tyBed[4]; uniform sampler2D tyBedTex; uniform sampler2D tyBedZ; float tySa = 0.0;   // pond bed pass, see BedFixGLSL\n"
             "vec3 TyShade(vec3 c, float sa, float lr) {\n"
             "  sa = clamp(sa, 0.0, 1.0); float off = tyShadeOff;\n"
             "  if (off > 1.5) { lr = max(lr, 1.0 - 0.5 * sa); off = off > 2.5 ? 1.0 : 0.6; }   // petals and leaves let light through: never darker than the original game's shadow, less tint\n"
             "  tySa = sa * (1.0 - off);\n"
             "  sa = tySa;\n"
             "  c *= vec3(max(lr - sa * tyLt[5].w, 0.0)) * mix(vec3(1.0), tyLt[1].rgb, sa * tyLt[1].w);          // cool, sky-lit shade\n"
             "  float l = dot(c, TY_LUM);\n"
             "  c = max(mix(vec3(l), c, 1.0 + tyLt[3].w * sa), 0.0);                  // shade keeps (gains) saturation\n  return c + tyLt[5].rgb * sa;                                          // cool sky fill light (red surfaces get a violet-blue shade)\n"
             "}\n"
             "vec3 TyShadeFoliage(vec3 c, float sa, float lr) {\n"
             "  sa = clamp(sa, 0.0, 1.0) * (tyShadeOff > 1.5 ? 1.0 : 1.0 - tyShadeOff); float f = tyLt[4].x;   // grass is not tagged\n"
             "  c *= vec3(mix(lr, 1.0, 0.25 * f)) * mix(vec3(1.0), tyLt[1].rgb, sa * tyLt[1].w * 0.5);   // leaves transmit light: shade is lifted\n"
             "  float l = dot(c, TY_LUM);\n"
             "  c = mix(vec3(l), c, 1.0 + tyLt[3].w * sa);\n"
             "  return max(c, 0.0);\n"
             "}\n";
    }
    if (doHemi) {
        h += "vec3 TyHemi(vec3 n, float k) {\n"
             "  float u = clamp(n.y, -1.0, 1.0);\n"
             "  vec3 hc = mix(tyLt[3].rgb, tyLt[2].rgb, u * 0.5 + 0.5) * (1.0 + 0.12 * u);\n"
             "  return mix(vec3(1.0), hc, tyLt[2].w * k);\n"
             "}\n";
    }
    s.insert(s.rfind("void main"), h);
    if (doTint) ReplaceAll(s, kRecv, grass && g_ltFoliage ? "diffuseColour.xyz = TyShadeFoliage(diffuseColour.xyz, shadowAmount, lightReceive);"
                                                          : "diffuseColour.xyz = TyShade(diffuseColour.xyz, shadowAmount, lightReceive);");
    if (doHemi) {
        const char* nrm = s.find("vec3 tyN = normalize(v_normal);") != std::string::npos ? "tyN" : "normalize(v_normal)";   // PBR-bumped normal when present
        std::string blk = std::string("#if (LIT == 1) || (SHADOWNORMS == 1)\n  light.xyz *= TyHemi(") + nrm + ", LIT == 1 ? 1.0 : tyLt[4].y);\n#endif\n  diffuseColour *= light;";
        size_t p = s.find("diffuseColour *= light;"); if (p != std::string::npos) s.replace(p, strlen("diffuseColour *= light;"), blk);
    }
    return true;
}

static void LightOnLink(GLuint p) {
    GLint l = o_glGetUniformLocation(p, "tyLt");
    if (l >= 0) g_ltLoc[p] = l;
    if (p < kTexProgs) { g_progShadeOffLoc[p] = o_glGetUniformLocation(p, "tyShadeOff"); g_progShadeOffLast[p] = -1.0f; g_progBedLoc[p] = o_glGetUniformLocation(p, "tyBed");
        static lfU1i_t u1i = (lfU1i_t)o_wglGetProcAddress("glProgramUniform1i"); GLint sa = o_glGetUniformLocation(p, "tyBedTex"), sz = o_glGetUniformLocation(p, "tyBedZ");
        if (u1i && sa >= 0) u1i(p, sa, kBedUnit); if (u1i && sz >= 0) u1i(p, sz, kBedZUnit); }
}
// per-frame parameter block (same for all programs); smoothed sky colour follows the engine's fog colour
static float g_ltBlock[8][4];
static unsigned g_ltBlockFrame = ~0u;
static void LightFrame() {
    if (g_ltBlockFrame == g_frame) return; g_ltBlockFrame = g_frame;
    float tgt[3] = {0.50f, 0.66f, 1.0f};
    if (g_haveFog && g_ltFogMix > 0.0f) {
        float f[3] = {g_fogColour[0], g_fogColour[1], g_fogColour[2]}, fl = 0.2126f * f[0] + 0.7152f * f[1] + 0.0722f * f[2];
        float fs[3]; for (int i = 0; i < 3; i++) fs[i] = std::min(std::max(fl + (f[i] - fl) * 1.8f, 0.05f), 1.0f);
        float mx = std::max(fs[0], std::max(fs[1], fs[2])); for (int i = 0; i < 3; i++) fs[i] /= mx;
        if (fs[2] < fs[0] * 1.1f) fs[2] = fs[0] * 1.1f;   // shade is never warmer than the sky
        for (int i = 0; i < 3; i++) tgt[i] = tgt[i] + (fs[i] - tgt[i]) * g_ltFogMix;
    }
    if (!g_ltSkyInit) { for (int i = 0; i < 3; i++) g_ltSky[i] = tgt[i]; g_ltSkyInit = true; }
    else for (int i = 0; i < 3; i++) g_ltSky[i] += (tgt[i] - g_ltSky[i]) * 0.05f;
    float lum = 0.2126f * g_ltSky[0] + 0.7152f * g_ltSky[1] + 0.0722f * g_ltSky[2];
    float T[3], skyM[3], gndM[3];
    for (int i = 0; i < 3; i++) { T[i] = 1.0f + (std::min(g_ltSky[i] / lum, 1.55f) - 1.0f) * g_ltCool; skyM[i] = 1.0f + (T[i] - 1.0f) * 0.40f; }
    float gl = 0.2126f * (1.0f / skyM[0]) + 0.7152f * (1.0f / skyM[1]) + 0.0722f * (1.0f / skyM[2]);
    gndM[0] = (1.0f / skyM[0]) / gl * 1.04f; gndM[1] = (1.0f / skyM[1]) / gl; gndM[2] = (1.0f / skyM[2]) / gl * 0.94f;   // complementary warm bounce
    bool taa = g_jitterOn;
    int taps = (taa && g_shTemporal) ? std::max(4, g_shTaps / 2) : g_shTaps;   // stable noise (Temporal=0) cannot be integrated by TAA -> keep full taps
    const bool ltOn = g_ltEnable && !g_abOff;   // A/B off frame (abshot.inl): the light features read as Enable=0
    g_ltBlock[0][0] = g_shRadius; g_ltBlock[0][1] = (taa && g_shTemporal) ? (float)(g_frame % 8) * 5.588238f : 0.0f; g_ltBlock[0][2] = (float)taps; g_ltBlock[0][3] = 0.8f;
    for (int i = 0; i < 3; i++) { g_ltBlock[1][i] = T[i]; g_ltBlock[2][i] = skyM[i]; g_ltBlock[3][i] = gndM[i]; }
    g_ltBlock[1][3] = ltOn && g_ltShadowTint ? g_ltTintAmt : 0.0f;
    g_ltBlock[2][3] = ltOn && g_ltHemi ? g_ltHemiAmt : 0.0f;
    g_ltBlock[3][3] = ltOn && g_ltShadowTint ? g_ltResat : 0.0f;
    g_ltBlock[4][0] = ltOn && g_ltFoliage ? g_ltFoliageAmt : 0.0f; g_ltBlock[4][1] = g_ltHemiStatic; g_ltBlock[4][2] = g_shGrid ? 0.0f : 1.0f; g_ltBlock[4][3] = g_shClose;
    for (int i = 0; i < 3; i++) g_ltBlock[5][i] = ltOn && g_ltShadowTint ? g_ltFill * g_ltSky[i] : 0.0f; g_ltBlock[5][3] = ltOn && g_ltShadowTint ? g_ltDepth : 0.0f;
    g_ltBlock[7][0] = g_shSkinBias; g_ltBlock[6][0] = g_shPlane ? 1.0f : 0.0f; g_ltBlock[6][1] = g_ltView ? 1.0f : 0.0f; g_ltBlock[6][2] = g_shPlaneClamp; g_ltBlock[6][3] = g_shZOff;
    static bool once; if (!once && g_haveFog) { once = true; logf("[light] fog=%.2f,%.2f,%.2f -> shade tint %.2f,%.2f,%.2f", g_fogColour[0], g_fogColour[1], g_fogColour[2], T[0], T[1], T[2]); }
}
// Shader end of the pond bed pass, appended to the wrapped main (latefog.inl). tyBed[0]: x shadow strength (0 = normal draw), yz 1 / screen size, w 1 = alpha 0 marks characters;
// [1]: x A, y B of ndc z = A + B / view depth, z 1 = depth is 0..1 in ndc; [2], [3]: the camera in the space of shadow map 1 and 2.
// The bed lies on the same view ray as the water pixel, and shadow map coordinates are linear along that ray, so the bed's own shadow comes from the water's coordinate and the
// ratio of the two depths. Writes gain - 1, the inverse of the two factors in TyShade.
static std::string BedFixGLSL(const std::string& s, const char* out, const char* tex2d) {
    std::string o = out, T = tex2d; bool c1 = s.find("float TyPCF(") != std::string::npos && s.find("v_shadowCoord1") != std::string::npos, c2 = c1 && s.find("v_shadowCoord2") != std::string::npos;
    std::string r = "\n if (tyBed[0].x > 0.0) { vec2 q = gl_FragCoord.xy * tyBed[0].yz; float s = tySa;\n";
    if (c1) {
        r += "#if (SHADOW > 0)\n  float zn = " + T + "(tyBedZ, q).r; if (tyBed[1].z < 0.5) zn = zn * 2.0 - 1.0;\n"
             "  float t = clamp(tyBed[1].y / min(zn - tyBed[1].x, -1e-7) * gl_FragCoord.w, 1.0, 100.0) - 1.0;   // bed depth / water depth - 1\n"
             "  vec3 c = v_shadowCoord1 + (v_shadowCoord1 - tyBed[2].xyz) * t; vec2 e = abs(c.xy - 0.5);\n"
             "  if (max(e.x, e.y) < 0.49) s = TyPCF(shadowTexture1, c);\n";
        if (c2) r += "#if (SHADOW > 1)\n  else { c = v_shadowCoord2 + (v_shadowCoord2 - tyBed[3].xyz) * t; e = abs(c.xy - 0.5); if (max(e.x, e.y) < 0.49) s = TyPCF(shadowTexture2, c); }\n#endif\n";
        r += "#endif\n";
    }
    return r + "  if (tyBed[0].w > 0.5 && " + T + "(tyBedTex, q).a < 0.1) s = 0.0;\n"
               "  float lr = max(1.0 - s * tyBed[0].x, 0.05); vec3 g = vec3(lr) / max(vec3(lr - s * tyLt[5].w) * mix(vec3(1.0), tyLt[1].rgb, s * tyLt[1].w), vec3(0.02));\n  " + o + " = vec4(clamp(g, 1.0, 2.0) - 1.0, 1.0); }\n";
}
// Pond bed (#82): the ground under see-through water already carries the cool shade when the water is drawn, so shaded water still looked blue from close up.
// Right before a water draw the same geometry multiplies what lies behind it by the inverse of the shade. The shade is that of the bed, not of the water surface: with the water's
// own shadow a strip of sunlit shore came out too bright. (Tagging the shade in the picture's alpha while the ground is drawn worked in the stand-in but not in the game.)
// Stencil bit 7 keeps water made of several overlapping layers from doing it twice. Skipped when the window has no stencil or the engine is using it.
static unsigned g_bedFrame = ~0u, g_bedDraws, g_bedTagFrame = ~0u; static GLuint g_bedTex[2]; static int g_bedW, g_bedH; static bool g_bedMask; static float g_bedU[4][4];
static struct { GLint func, ref, mask, sfail, zfail, zpass, wmask, clear; GLboolean cm[4], dm; } bedS;
typedef void(WINAPI* bed3_t)(GLenum, GLint, GLuint); typedef void(WINAPI* bedOp_t)(GLenum, GLenum, GLenum); typedef void(WINAPI* bedU_t)(GLuint); typedef void(WINAPI* bedI_t)(GLint); typedef void(WINAPI* bedP_t)(GLuint, GLint, GLsizei, const GLfloat*);
static bed3_t bedFunc; static bedOp_t bedOp; static bedU_t bedMask; static bedI_t bedClear; static bedP_t bedPU;
static bool WaterBedReady() {
    static int ok = -1; if (ok >= 0) return ok == 1;
    typedef void(WINAPI* att_t)(GLenum, GLenum, GLenum, GLint*); att_t att = (att_t)GLProc("glGetFramebufferAttachmentParameteriv");
    bedFunc = (bed3_t)GLProc("glStencilFunc"); bedOp = (bedOp_t)GLProc("glStencilOp"); bedMask = (bedU_t)GLProc("glStencilMask"); bedClear = (bedI_t)GLProc("glClearStencil"); bedPU = (bedP_t)GLProc("glProgramUniform4fv");
    GLint bits = 0; if (att) { att(0x8CA9, 0x1802 /*STENCIL*/, 0x8217 /*STENCIL_SIZE*/, &bits); }
    ok = LoadGX() && bedFunc && bedOp && bedMask && bedClear && bedPU && bits >= 8;
    logf("[light] pond bed pass: %s (stencil bits %d)", ok ? "available" : "not available", bits);
    return ok == 1;
}
// Depth and alpha behind the water, copied right before the first water draw of a frame.
static void WaterBedCopy() {
    GLint vp[4] = {}; gx.GetIntegerv(0x0BA2, vp); int w = vp[0] + vp[2], h = vp[1] + vp[3]; if (w <= 0 || h <= 0) return;
    typedef void(WINAPI* cts_t)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei); static cts_t sub = (cts_t)GLProc("glCopyTexSubImage2D"); if (!sub) return;
    GLint prev = 0; const bool fresh = g_bedW != w || g_bedH != h; g_bedMask = false;   // the window's alpha is not reliable (layers.inl); the depth behind the water is enough
    for (int i = 0; i < 2; i++) {   // 0 = depth, 1 = alpha (characters, see GIMaskBegin)
        o_glActiveTexture(0x84C0 + (i ? kBedUnit : kBedZUnit)); gx.GetIntegerv(0x8069, &prev);
        if (!g_bedTex[i]) gx.GenTextures(1, &g_bedTex[i]);
        o_glBindTexture(0x0DE1, g_bedTex[i]);
        if (fresh) {
            if (i) o_glTexImage2D(0x0DE1, 0, 0x8058, w, h, 0, 0x1908, 0x1401, nullptr); else o_glCopyTexImage2D(0x0DE1, 0, 0x1902 /*DEPTH_COMPONENT*/, 0, 0, w, h, 0);
            gx.TexParameteri(0x0DE1, 0x2801, 0x2600); gx.TexParameteri(0x0DE1, 0x2800, 0x2600); gx.TexParameteri(0x0DE1, 0x2802, 0x812F); gx.TexParameteri(0x0DE1, 0x2803, 0x812F);
        }
        if (i ? g_bedMask : !fresh) sub(0x0DE1, 0, 0, 0, 0, 0, w, h);
        o_glBindTexture(0x0DE1, (GLuint)prev);
    }
    g_bedW = w; g_bedH = h; g_bedTagFrame = g_frame; o_glActiveTexture(0x84C0 + g_activeUnit);
    const float* m = g_sceneVP; float inv[16]; memset(g_bedU, 0, sizeof g_bedU);
    if (g_haveVP && Invert4(m, inv) && fabsf(inv[11]) > 1e-12f) {
        float eye[4] = {inv[8] / inv[11], inv[9] / inv[11], inv[10] / inv[11], 1.0f};   // the point every view ray starts from
        float A = (m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) / (m[3] * m[3] + m[7] * m[7] + m[11] * m[11]);
        g_bedU[1][0] = A; g_bedU[1][1] = m[14] - A * m[15]; g_bedU[1][2] = g_aoZMode ? 1.0f : 0.0f;
        for (int k = 0; k < 2; k++) for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) g_bedU[2 + k][r] += g_shadowVP[k][c * 4 + r] * eye[c];
        g_bedU[0][0] = std::max(g_shPatch ? g_shStrength : 0.5f, 0.001f); g_bedU[0][1] = 1.0f / w; g_bedU[0][2] = 1.0f / h; g_bedU[0][3] = g_bedMask ? 1.0f : 0.0f;
    }
}
static GLint g_bedPrev[2];
static bool WaterBedBegin() {
    GLuint p = g_curProg;
    if (p >= kTexProgs || g_progBedLoc[p] < 0 || g_progShadeOffLast[p] != 1.0f || g_curFBO != 0 || !g_blendOn || g_blendS != 0x0302 || g_blendD != 0x0303) return false;
    if (!g_ltEnable || g_abOff || !g_ltShadowTint || g_ltTintAmt <= 0.0f || !WaterBedReady() || gx.IsEnabled(0x0B90)) return false;
    if (g_bedTagFrame != g_frame) WaterBedCopy();
    if (g_bedTagFrame != g_frame || g_bedU[0][0] <= 0.0f) return false;
    for (int i = 0; i < 2; i++) { o_glActiveTexture(0x84C0 + (i ? kBedUnit : kBedZUnit)); gx.GetIntegerv(0x8069, &g_bedPrev[i]); o_glBindTexture(0x0DE1, g_bedTex[i]); }
    o_glActiveTexture(0x84C0 + g_activeUnit);
    gx.GetIntegerv(0x0B92, &bedS.func); gx.GetIntegerv(0x0B97, &bedS.ref); gx.GetIntegerv(0x0B93, &bedS.mask); gx.GetIntegerv(0x0B94, &bedS.sfail); gx.GetIntegerv(0x0B95, &bedS.zfail); gx.GetIntegerv(0x0B96, &bedS.zpass); gx.GetIntegerv(0x0B98, &bedS.wmask);
    gx.GetBooleanv(0x0C23, bedS.cm); gx.GetBooleanv(0x0B72, &bedS.dm);
    bedMask(0x80);
    if (g_bedFrame != g_frame) {
        g_bedFrame = g_frame; gx.GetIntegerv(0x0B91, &bedS.clear); GLboolean sc = gx.IsEnabled(0x0C11);
        if (sc) o_glDisable(0x0C11); bedClear(0); o_glClear(0x0400); bedClear(bedS.clear); if (sc) o_glEnable(0x0C11);
    }
    o_glEnable(0x0B90); bedFunc(0x0205 /*NOTEQUAL*/, 0x80, 0x80); bedOp(0x1E00 /*KEEP*/, 0x1E00, 0x1E01 /*REPLACE*/);
    o_glDepthMask(0); o_glColorMask(1, 1, 1, 0); o_glBlendFunc(0x0306 /*DST_COLOR*/, 1);   // dst + dst * (gain - 1)
    bedPU(p, g_progBedLoc[p], 4, &g_bedU[0][0]);
    if (!g_bedDraws++) logf("[light] pond bed pass first run");
    return true;
}
static void WaterBedEnd() {
    static const float off[4] = {}; bedPU(g_curProg, g_progBedLoc[g_curProg], 1, off);
    for (int i = 0; i < 2; i++) { o_glActiveTexture(0x84C0 + (i ? kBedUnit : kBedZUnit)); o_glBindTexture(0x0DE1, (GLuint)g_bedPrev[i]); }
    o_glActiveTexture(0x84C0 + g_activeUnit);
    o_glBlendFunc(g_blendS, g_blendD); o_glColorMask(bedS.cm[0], bedS.cm[1], bedS.cm[2], bedS.cm[3]); o_glDepthMask(bedS.dm);
    bedFunc(bedS.func, bedS.ref, (GLuint)bedS.mask); bedOp(bedS.sfail, bedS.zfail, bedS.zpass); bedMask((GLuint)bedS.wmask); o_glDisable(0x0B90);
}
static void LightApply(GLuint p) {
    auto it = g_ltLoc.find(p); if (it == g_ltLoc.end()) return;
    unsigned& st = g_ltStamp[p]; if (st == g_frame + 1) return; st = g_frame + 1;
    typedef void(WINAPI* pu4v_t)(GLuint, GLint, GLsizei, const GLfloat*);
    static pu4v_t pu = (pu4v_t)o_wglGetProcAddress("glProgramUniform4fv"); if (!pu) return;
    LightFrame();
    pu(p, it->second, 8, &g_ltBlock[0][0]);
}



