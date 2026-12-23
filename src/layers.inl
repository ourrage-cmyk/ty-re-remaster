// layers.inl - two extra buffers of the size of the picture (or half of it) that some draws go to, with a depth of their own. The window's alpha looked like a cheaper place for
// a mark, but in the game it does not survive until it is read (AMD, 2026-12-23), only in the stand-in.
//  Mark layer (half size): grass, water, glow and characters are drawn into it a second time. A pixel is marked where its depth equals the scene's,
//    so whatever stands in front of a marked thing is not. Used by the bounce light (gi2.inl). Its colour says whether the marked thing is a plant (white) or not (black):
//    a logic op writes that whatever the game's shader puts out. Used by contact shading (ao.inl).
//  Text layer (colour and depth): text in the world ("PRESS R TO ENTER", "TWO UP") goes only there and is laid over the picture after contact shading, bounce light, portal light
//    and fog. It stays as readable as in the original game, and nothing shades it or takes its flat cards for solid things. ini [text] Clear=1, 0 = as any other draw.
static unsigned g_textDraws; static bool g_textPending;
static struct { GLint fbo, vp[4], bs, bd, bsa, bda, df; GLboolean cm[4], dm, blend, scissor, depth, stencil; } lyS;
typedef void(WINAPI* ly_bfs_t)(GLenum, GLenum, GLenum, GLenum); typedef void(WINAPI* ly_db_t)(GLsizei, const GLenum*); typedef void(WINAPI* ly_cb_t)(GLenum, GLint, const GLfloat*); typedef void(WINAPI* ly_df_t)(GLenum); typedef void(WINAPI* ly_dt_t)(GLsizei, const GLuint*);
static ly_bfs_t lyBFS; static ly_db_t lyDrawBufs; static ly_cb_t lyClear; static ly_df_t lyDepthFunc; static ly_dt_t lyDelTex;

static bool LayerInit(DrawLayer& L, int w, int h, bool colour, const char* name) {
    if (L.failed || !LoadGX() || w < 32 || h < 32) return false;
    if (!lyBFS) {
        lyBFS = (ly_bfs_t)o_wglGetProcAddress("glBlendFuncSeparate"); lyDrawBufs = (ly_db_t)GLProc("glDrawBuffers"); lyClear = (ly_cb_t)GLProc("glClearBufferfv"); lyDelTex = (ly_dt_t)GLProc("glDeleteTextures");
        lyDepthFunc = (ly_df_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glDepthFunc");
        if (!lyBFS || !lyDrawBufs || !lyClear || !lyDepthFunc || !lyDelTex) { L.failed = true; logf("[layers] GL entry points missing, %s off", name); return false; }
    }
    if (L.w == w && L.h == h) return true;
    GLint prevTex = 0, prevFbo = 0, prevRead = 0; gx.GetIntegerv(0x8069, &prevTex); gx.GetIntegerv(0x8CA6, &prevFbo); gx.GetIntegerv(0x8CAA, &prevRead);
    if (L.dep) lyDelTex(1, &L.dep); if (L.col) lyDelTex(1, &L.col); L.dep = L.col = 0;
    if (!L.fbo) gx.GenFramebuffers(1, &L.fbo);
    auto Tex = [&](GLint ifmt, GLenum fmt, GLenum ty) { GLuint t; gx.GenTextures(1, &t); o_glBindTexture(0x0DE1, t); o_glTexImage2D(0x0DE1, 0, ifmt, w, h, 0, fmt, ty, nullptr);
        gx.TexParameteri(0x0DE1, 0x2801, 0x2600); gx.TexParameteri(0x0DE1, 0x2800, 0x2600); gx.TexParameteri(0x0DE1, 0x2802, 0x812F); gx.TexParameteri(0x0DE1, 0x2803, 0x812F); return t; };
    L.dep = Tex(0x81A6 /*DEPTH24*/, 0x1902, 0x1405); if (colour) L.col = Tex(0x8058 /*RGBA8*/, 0x1908, 0x1401);
    o_glBindFramebuffer(0x8D40, L.fbo); o_glFramebufferTexture2D(0x8D40, 0x8D00 /*DEPTH_ATTACHMENT*/, 0x0DE1, L.dep, 0); o_glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, L.col, 0);
    GLenum b[1] = {colour ? 0x8CE0u : 0u}; lyDrawBufs(1, b);
    typedef void(WINAPI* rb_t)(GLenum); static rb_t rb = (rb_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glReadBuffer"); if (rb) rb(colour ? 0x8CE0 : 0);
    bool ok = gx.CheckFramebufferStatus(0x8D40) == 0x8CD5;
    o_glBindFramebuffer(0x8D40, (GLuint)prevFbo); o_glBindFramebuffer(0x8CA8, (GLuint)prevRead); o_glBindTexture(0x0DE1, (GLuint)prevTex);
    if (!ok) { L.failed = true; logf("[layers] framebuffer incomplete, %s off", name); return false; }
    L.w = w; L.h = h; L.frame = ~0u; logf("[layers] %s %dx%d", name, w, h); return true;
}
// Directs the next draw into the layer. The game's program, uniforms and textures stay as they are.
static void LayerBegin(DrawLayer& L) {
    gx.GetIntegerv(0x8CA6, &lyS.fbo); gx.GetIntegerv(0x0BA2, lyS.vp); gx.GetIntegerv(0x80C9, &lyS.bs); gx.GetIntegerv(0x80C8, &lyS.bd); gx.GetIntegerv(0x80CB, &lyS.bsa); gx.GetIntegerv(0x80CA, &lyS.bda); gx.GetIntegerv(0x0B74, &lyS.df);
    gx.GetBooleanv(0x0C23, lyS.cm); gx.GetBooleanv(0x0B72, &lyS.dm); lyS.blend = gx.IsEnabled(0x0BE2); lyS.scissor = gx.IsEnabled(0x0C11); lyS.depth = gx.IsEnabled(0x0B71); lyS.stencil = gx.IsEnabled(0x0B90);
    o_glBindFramebuffer(0x8D40, L.fbo); o_glViewport(0, 0, L.w, L.h); o_glDisable(0x0C11); o_glDisable(0x0B90); o_glColorMask(1, 1, 1, 1); o_glDepthMask(1); o_glEnable(0x0B71); lyDepthFunc(0x0203 /*LEQUAL*/);
    if (L.frame != g_frame) { L.frame = g_frame; static const GLfloat one = 1.0f, zero[4] = {0, 0, 0, 0}; lyClear(0x1801 /*DEPTH*/, 0, &one); if (L.col) lyClear(0x1800 /*COLOR*/, 0, zero); }
}
static void LayerEnd() {
    o_glBindFramebuffer(0x8D40, (GLuint)lyS.fbo); o_glViewport(lyS.vp[0], lyS.vp[1], lyS.vp[2], lyS.vp[3]);
    lyBFS((GLenum)lyS.bs, (GLenum)lyS.bd, (GLenum)lyS.bsa, (GLenum)lyS.bda); if (lyS.blend) o_glEnable(0x0BE2); else o_glDisable(0x0BE2);
    if (lyS.scissor) o_glEnable(0x0C11); if (lyS.stencil) o_glEnable(0x0B90); if (lyS.depth) o_glEnable(0x0B71); else o_glDisable(0x0B71);   // both ways: the engine remembers its own state and does not set the depth test again each frame
    lyDepthFunc((GLenum)lyS.df);
    o_glColorMask(lyS.cm[0], lyS.cm[1], lyS.cm[2], lyS.cm[3]); o_glDepthMask(lyS.dm);
}

// The game's fonts are uncompressed pictures of white letters (Font_*.wtx): mostly white, and see-through between the letters. No other texture is like that.
static void TextOnUpload(GLuint id, int lvl, int w, int h, GLenum fmt, GLenum ty, const void* px) {
    if (lvl != 0 || !id || id >= kTexArr || !g_texSurfArr || !px || w < 128 || h < 64 || ty != 0x1401) return;
    int bpp = fmt == 0x1908 || fmt == 0x80E1 ? 4 : fmt == 0x190A /*LUMINANCE_ALPHA*/ ? 2 : fmt == 0x1906 /*ALPHA*/ ? 1 : 0; int n = 0, clear = 0, solid = 0, white = 0;
    if (bpp) for (int y = 1; y < h; y += 3) for (int x = 1; x < w; x += 3) { const uint8_t* q = (const uint8_t*)px + ((size_t)y * w + x) * bpp; int a = q[bpp - 1]; bool wh = true; for (int c = 0; c + 1 < bpp; c++) wh = wh && q[c] >= 235;
        n++; clear += a < 8; solid += a > 200; white += a > 200 && wh; }
    bool font = n && clear > n / 4 && solid > n / 100 && white > solid * 0.4;   // 60 to 69 percent in the game: the fonts also hold coloured gamepad buttons. Other textures: 0
    if (font) g_texSurfArr[id] = SURF_TEXT;
    static int logs; if (logs < 60) { logs++; logf("[text] uncompressed texture id=%u %dx%d fmt=%#x clear=%d%% solid=%d%% white=%d%%%s", id, w, h, fmt, n ? clear * 100 / n : 0, n ? solid * 100 / n : 0, solid ? white * 100 / solid : 0, font ? " -> font" : ""); }
}
static bool TexIsText(GLuint tex) { return g_textClear && g_texSurfArr && tex < kTexArr && g_texSurfArr[tex] == SURF_TEXT; }
static bool DrawIsText() { return g_textClear && !g_abOff && g_curProg && g_curProg < 8192 && TexIsText(g_bound2D[g_progDiffUnit[g_curProg] & 31]); }
// True: the draw now goes to the text layer instead of the picture; call LayerEnd after it. Only for text with a depth test in the 3D picture, never for menus and the HUD.
static bool TextBegin() {
    if (!g_textClear || !DrawIsText() || g_curFBO != 0 || g_sceneDepthFrame == g_frame || g_sceneDepthFrame + 1 != g_frame || g_screenW < 64 || !g_colorCopyTex || !gx.IsEnabled || !gx.IsEnabled(0x0B71)) return false;
    if (!LayerInit(g_textLayer, g_screenW, g_screenH, true, "text")) return false;
    LayerBegin(g_textLayer); o_glEnable(0x0BE2);
    if (lyS.blend) lyBFS((GLenum)lyS.bs, (GLenum)lyS.bd, 1, 0x0303); else lyBFS(1, 0, 1, 0);
    g_textDraws++; g_textPending = true; return true;
}
static const char* kTextComp = R"(
in vec2 uv; out vec4 o; uniform sampler2D u_col; uniform sampler2D u_td; uniform int u_far;
void main() {
  vec4 c = texture(u_col, uv); if (c.a <= 0.002 && max(c.r, max(c.g, c.b)) <= 0.002) discard;
  float t = texture(u_td, uv).r, s = texture(u_depth, uv).r; if (u_far == 0 && t > s + 0.003 * (1.0 - s) + 1e-6) discard;   // behind something
  o = c;
}
)";
// Lays the text over the picture. depthTex 0 = no scene depth this frame (then nothing is tested, the text is only not lost).
static void TextComposite(GLuint depthTex, int w, int h) {
    if (!g_textPending) return; g_textPending = false; if (g_textLayer.frame != g_frame) return;
    static GLuint prog, vao; static bool failed; if (failed) return;
    if (!prog) { prog = CompileProg("text_layer", kVS, "#version 330\n", kCommon, kTextComp); if (!prog) { failed = true; g_textClear = 0; logf("[text] shader failed, text drawn as any other"); return; } gx.GenVertexArrays(1, &vao); }
    GLint prevProg, prevVao, prevUnit, prevTex[3]; gx.GetIntegerv(0x8B8D, &prevProg); gx.GetIntegerv(0x85B5, &prevVao); gx.GetIntegerv(0x84E0, &prevUnit);
    for (int i = 0; i < 3; i++) { o_glActiveTexture(0x84C0 + i); gx.GetIntegerv(0x8069, &prevTex[i]); }
    GLboolean cull = gx.IsEnabled(0x0B44); LayerBegin(g_textLayer);   // saves the state; the layer is not drawn to
    o_glBindFramebuffer(0x8D40, 0); o_glViewport(0, 0, w, h); o_glDisable(0x0B71); o_glDisable(0x0B44); o_glDepthMask(0); o_glColorMask(1, 1, 1, 0); o_glEnable(0x0BE2); o_glBlendFunc(1, 0x0303);
    o_glUseProgram(prog); gx.BindVertexArray(vao); auto U = [&](const char* n) { return o_glGetUniformLocation(prog, n); };
    gx.Uniform1i(U("u_depth"), 0); gx.Uniform1i(U("u_col"), 1); gx.Uniform1i(U("u_td"), 2); gx.Uniform1i(U("u_far"), depthTex ? 0 : 1);
    o_glActiveTexture(0x84C2); o_glBindTexture(0x0DE1, g_textLayer.dep); o_glActiveTexture(0x84C1); o_glBindTexture(0x0DE1, g_textLayer.col); o_glActiveTexture(0x84C0); o_glBindTexture(0x0DE1, depthTex);
    o_glDrawArrays(4, 0, 3);
    for (int i = 2; i >= 0; i--) { o_glActiveTexture(0x84C0 + i); o_glBindTexture(0x0DE1, (GLuint)prevTex[i]); } o_glActiveTexture((GLenum)prevUnit);
    o_glUseProgram((GLuint)prevProg); gx.BindVertexArray((GLuint)prevVao); LayerEnd(); if (cull) o_glEnable(0x0B44);
    g_sceneModified = true;
    static unsigned last; if (g_frame - last > 600) { last = g_frame; logf("[text] %u text draws so far kept clear of the effects", g_textDraws); }
}
// The flat cards of a text cast a solid box as shadow on whatever is behind it. Left out of the game's shadow maps when the shadow shader reads the font itself
// (otherwise the texture on that unit is a leftover and says nothing about this draw).
static bool TextShadowSkip() {
    if (!g_curFBO || !DrawIsText() || !gx.GetIntegerv) return false;
    GLint db = 1; gx.GetIntegerv(0x0C01 /*DRAW_BUFFER*/, &db); if (db != 0) return false;
    static std::unordered_map<GLuint, bool> has; auto it = has.find(g_curProg);
    if (it == has.end()) it = has.emplace(g_curProg, o_glGetUniformLocation(g_curProg, "diffuseTexture") >= 0).first;
    static bool once; if (!once) { once = true; logf("[text] shadow draw with a font bound, shader reads it: %d", (int)it->second); }
    return it->second;
}
