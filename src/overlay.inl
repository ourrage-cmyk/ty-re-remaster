// overlay.inl - in-game settings panel (issue #12). F10 opens it ([overlay] Key= takes F1..F24 or a virtual-key number, 0 = off).
// It lists the settings that take effect live, grouped by effect, and scrolls. Keys while it is open:
//   Up / Down = choose, Left / Right = change (hold to repeat), Enter or the toggle key = keep and close, Esc = undo everything changed since it was opened.
// Every change is written to tyrender.ini at once and the owning Load*Config() runs again, so the effect is visible immediately.
// Undo writes each touched key back to its value from when the panel opened (a key that was absent is removed again).
// The panel only reads keys while the game window is in front. Known limit: the arrow keys also reach the game while it is open.
// It is drawn with GDI into a DIB and uploaded with glDrawPixels.
#include "build_id.h"
#include "testset.inl"

static int g_ovVk = 0x79;                       // [overlay] Key=, F10 when the key is missing, 0 = off
static bool g_ovOpen;
static int g_ovSel, g_ovTop;                    // selected row, first visible row
static bool g_ovKeyDown[8];                     // edge detect: 0 toggle, 1 up, 2 down, 3 left, 4 right, 5 enter, 6 esc
static ULONGLONG g_ovKeyNext[8];                // held key: time of the next repeat
static HDC g_ovDc;
static HBITMAP g_ovBmp;
static HFONT g_ovFont, g_ovFontB;
static unsigned char* g_ovPix;                  // BGRA, bottom-up (the order glDrawPixels wants)
static int g_ovW, g_ovH;                        // bitmap size at the current scale
static const int OV_W = 500, OV_LH = 25, OV_PAD = 12, OV_FIXED = 3;   // fixed rows: title and two hint lines

enum { OV_FLOAT, OV_INT, OV_ONOFF, OV_HEAD, OV_ACT, OV_ALL };   // OV_ALL: every effect at once, for a comparison with the original game; not written to the ini
// def must match the default in the owning Load*Config(): it is what the renderer uses, and what is shown, while the key is missing from the ini.
struct OvItem { int type; const char* label; const char* sec; const char* key; float def, lo, hi, step; };
static const OvItem g_ovItems[] = {
    {OV_ALL,   "All effects (off = original)", "", "all", 1, 0, 1, 1},
    {OV_HEAD,  "Fog"},
    {OV_ONOFF, "Volumetric fog",        "atmos", "Enable",       1, 0, 1, 1},
    {OV_FLOAT, "Fog strength",          "atmos", "Intensity",    2.5f, 0, 12, 0.25f},
    {OV_FLOAT, "Extra fog looking down","atmos", "DownDensity",  1, 1, 20, 0.5f},
    {OV_FLOAT, "Sun shafts",            "atmos", "ShaftContrast",0.5f, 0, 1, 0.05f},
    {OV_ONOFF, "Fog on fire and water", "fog",   "LateVolume",   1, 0, 1, 1},
    {OV_FLOAT, "Fog distance (game)",   "fog",   "Distance",     1, 0.25f, 4, 0.05f},
    {OV_FLOAT, "Fog amount (game)",     "fog",   "Amount",       1, 0, 2, 0.05f},
    {OV_HEAD,  "Shadows and light"},
    {OV_FLOAT, "Shadow darkness",       "shadows", "Strength",   0.5f, 0, 1, 0.05f},
    {OV_FLOAT, "Shadow softness",       "shadows", "Radius",     1.4f, 0.5f, 4, 0.1f},
    {OV_INT,   "Shadow samples",        "shadows", "Taps",       16, 4, 32, 4},
    {OV_FLOAT, "Grass shadow darkness", "shadows", "GrassStrength", 0.35f, 0, 1, 0.05f},
    {OV_ONOFF, "Cool shade, sky light", "light", "Enable",       1, 0, 1, 1},
    {OV_FLOAT, "Shade colour",          "light", "ShadeCool",    0.22f, 0, 1, 0.02f},
    {OV_HEAD,  "Contact shading (AO)"},
    {OV_ONOFF, "Contact shading",       "ao", "Enable",          1, 0, 1, 1},
    {OV_FLOAT, "Strength",              "ao", "Strength",        0.6f, 0, 1.5f, 0.05f},
    {OV_FLOAT, "Size",                  "ao", "Radius",          60, 10, 200, 5},
    {OV_FLOAT, "Wide strength",         "ao", "WideStrength",    1, 0, 2, 0.1f},
    {OV_HEAD,  "Bounce light (GI)"},
    {OV_ONOFF, "Bounce light",          "gi", "Enable",          1, 0, 1, 1},
    {OV_FLOAT, "Strength",              "gi", "Strength",        0.7f, 0, 2, 0.05f},
    {OV_FLOAT, "Reach",                 "gi", "Radius",          400, 100, 1500, 50},
    {OV_HEAD,  "Portal and fire light"},
    {OV_ONOFF, "Glowing things give light", "emit", "Enable",    0, 0, 1, 1},
    {OV_FLOAT, "Strength",              "emit", "Strength",      2.5f, 0, 6, 0.25f},
    {OV_FLOAT, "Reach",                 "emit", "Spread",        3, 0.25f, 4, 0.25f},
    {OV_INT,   "Lights with shadows",   "emit", "Shadows",       4, 0, 8, 1},
    {OV_HEAD,  "Surfaces and water"},
    {OV_FLOAT, "Surface relief",        "pbr", "DetailStrength", 1, 0, 2, 0.1f},
    {OV_FLOAT, "Bump strength",         "pbr", "NormalStrength", 1, 0, 2, 0.1f},
    {OV_FLOAT, "Shine",                 "pbr", "Specular",       0.5f, 0, 1.5f, 0.05f},
    {OV_ONOFF, "Steady water colour",   "pbr", "WaterStable",    1, 0, 1, 1},
    {OV_HEAD,  "Picture"},
    {OV_ONOFF, "Final picture pass",    "post", "Enable",        1, 0, 1, 1},
    {OV_FLOAT, "Brightness",            "post", "Brightness",    1, 0.5f, 1.5f, 0.02f},
    {OV_FLOAT, "Contrast",              "post", "Contrast",      1, 0.5f, 1.5f, 0.02f},
    {OV_FLOAT, "Saturation",            "post", "Saturation",    1, 0, 2, 0.05f},
    {OV_FLOAT, "Sharpness",             "post", "Sharpen",       0.35f, 0, 1, 0.05f},
    {OV_FLOAT, "Vignette",              "post", "Vignette",      0, 0, 1, 0.05f},
    {OV_HEAD,  "Test tools"},
    {OV_ACT,   "Take comparison pictures", "", "set"},
    {OV_ACT,   "Record light changes (15 s)", "", "light"},
};
static const int OV_NITEMS = (int)(sizeof g_ovItems / sizeof g_ovItems[0]);
static float g_ovVal[OV_NITEMS];                // current value, mirrors the ini
static std::string g_ovOrig[OV_NITEMS];         // raw ini text at open ("\x01" = key absent)
static const char* OV_MISSING = "\x01";
static bool OvIsSetting(int i) { return g_ovItems[i].type <= OV_ONOFF; }

static int OvParseVk(const char* s) {
    if ((s[0] == 'F' || s[0] == 'f') && isdigit((unsigned char)s[1])) { int n = atoi(s + 1); if (n >= 1 && n <= 24) return 0x70 + n - 1; }
    int n = atoi(s); return (n > 0 && n < 256) ? n : 0;
}
static void LoadOverlayConfig() {
    char ini[MAX_PATH], b[32]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    GetPrivateProfileStringA("overlay", "Key", "F10", b, sizeof b, ini);
    g_ovVk = OvParseVk(b);
}
static std::string OvIniRaw(const OvItem& it) {
    char ini[MAX_PATH], b[64]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    GetPrivateProfileStringA(it.sec, it.key, OV_MISSING, b, sizeof b, ini);
    return b;
}
static void OvReload(const OvItem& it) {
    if (!strcmp(it.sec, "post")) LoadFXConfig();
    else if (!strcmp(it.sec, "atmos")) LoadAtmosConfig();
    else if (!strcmp(it.sec, "fog")) LoadFogConfig();
    else if (!strcmp(it.sec, "ao")) LoadAOConfig();
    else if (!strcmp(it.sec, "gi")) LoadGIConfig();
    else if (!strcmp(it.sec, "emit")) LoadEmitConfig();
    else if (!strcmp(it.sec, "pbr")) LoadPbrConfig();
    else if (!strcmp(it.sec, "shadows")) LoadShadowConfig();
    else if (!strcmp(it.sec, "light")) LoadLightConfig();
    PushLiveUniforms();
}
static void OvWriteIni(const OvItem& it, const char* text) {
    char ini[MAX_PATH]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    WritePrivateProfileStringA(it.sec, it.key, text, ini);
    SessIniCheck("F10 overlay");
}
static void OvSetVal(int i, float v) {
    const OvItem& it = g_ovItems[i];
    if (v < it.lo) v = it.lo;
    if (v > it.hi) v = it.hi;
    if (it.type != OV_FLOAT) v = floorf(v + 0.5f);
    if (v == g_ovVal[i]) return;                 // at the end of the range: nothing to write
    g_ovVal[i] = v;
    char t[32]; if (it.type != OV_FLOAT) snprintf(t, sizeof t, "%d", (int)v); else snprintf(t, sizeof t, "%.2f", v);
    OvWriteIni(it, t);
    OvReload(it);
}
static void OvSetAll(bool on) {                  // all effects on or off at once; the settings stay as they are
    if (on == !g_userOff) return;
    g_userOff = !on; g_abOff = g_userOff; g_tsLive = on ? 1.0f : 0.0f; PushLiveUniforms(); logf("[overlay] everything %s", on ? "on" : "off (original game)");
}
static bool g_ovAllAtOpen = true, g_ovReopen;    // g_ovReopen: the panel comes back when the pictures or the recording are done
static void OvMove(int dir) {                    // next row that can be selected; headings are skipped, the ends wrap around
    int i = g_ovSel; do i = (i + dir + OV_NITEMS) % OV_NITEMS; while (g_ovItems[i].type == OV_HEAD); g_ovSel = i;
}
static void OvOpen() {
    for (int i = 0; i < OV_NITEMS; i++) {
        const OvItem& it = g_ovItems[i]; if (!OvIsSetting(i)) continue;
        g_ovOrig[i] = OvIniRaw(it);
        g_ovVal[i] = g_ovOrig[i] == OV_MISSING || g_ovOrig[i].empty() ? it.def : (float)atof(g_ovOrig[i].c_str());
    }
    if (g_ovItems[g_ovSel].type == OV_HEAD) OvMove(1);
    g_ovAllAtOpen = !g_userOff; g_ovOpen = true;
    logf("[overlay] opened (build %s)", TY_BUILD_ID_A); SessEvent("F10 overlay opened");
}
static void OvRevertAndClose() {
    char ini[MAX_PATH]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    for (int i = 0; i < OV_NITEMS; i++) {
        const OvItem& it = g_ovItems[i];
        if (!OvIsSetting(i) || OvIniRaw(it) == g_ovOrig[i]) continue;
        WritePrivateProfileStringA(it.sec, it.key, g_ovOrig[i] == OV_MISSING ? NULL : g_ovOrig[i].c_str(), ini);
        OvReload(it);
    }
    OvSetAll(g_ovAllAtOpen); g_ovOpen = false; logf("[overlay] discarded");
}
static void OvKeep() { g_ovOpen = false; logf("[overlay] kept (written to tyrender.ini)"); }
static void OvAction(int i) { OvKeep(); g_ovReopen = true; if (!strcmp(g_ovItems[i].key, "set")) TestSetStart(); else LightLogStart(); }

// Text size follows the window height (1 at 720 px, 2 at 1440p, 3 at 4K). Rows that do not fit scroll; only a very small or narrow window shrinks the text.
static float OvScaleFor(int w, int h) {
    float s = h / 720.0f;
    if (s > 3.5f) s = 3.5f;
    float fitW = (w - 2 * OV_PAD) / (float)OV_W, fitH = h / (float)((OV_FIXED + 5) * OV_LH + 4 * OV_PAD);
    if (s > fitW) s = fitW;
    if (s > fitH) s = fitH;
    return s < 0.3f ? 0.3f : s;
}
static int OvVisibleRows(float s, int h) {
    int n = (int)((h / s - 4 * OV_PAD) / OV_LH) - OV_FIXED;
    return n < 1 ? 1 : n > OV_NITEMS ? OV_NITEMS : n;
}

// Draws the panel into g_ovPix at scale s with GDI, then sets alpha: the background lets a little of the game through, everything drawn on it is solid.
static void OvRender(float s, int rows) {
    int W = (int)(OV_W * s + 0.5f), H = (int)(((rows + OV_FIXED) * OV_LH + 2 * OV_PAD) * s + 0.5f);
    if (!g_ovDc) g_ovDc = CreateCompatibleDC(NULL);
    if (!g_ovBmp || W != g_ovW || H != g_ovH) {
        BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        unsigned char* pix = NULL;
        HBITMAP nb = CreateDIBSection(g_ovDc, &bi, DIB_RGB_COLORS, (void**)&pix, NULL, 0);
        if (!nb) return;
        SelectObject(g_ovDc, nb);                  // the old bitmap is deselected before it is deleted
        if (g_ovBmp) DeleteObject(g_ovBmp);
        g_ovBmp = nb; g_ovPix = pix; g_ovW = W; g_ovH = H;
        HFONT nf = CreateFontA(-(int)(17 * s + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, "Segoe UI");
        HFONT nb2 = CreateFontA(-(int)(17 * s + 0.5f), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, "Segoe UI");
        SelectObject(g_ovDc, nf);
        if (g_ovFont) DeleteObject(g_ovFont);
        if (g_ovFontB) DeleteObject(g_ovFontB);
        g_ovFont = nf; g_ovFontB = nb2;
        SetBkMode(g_ovDc, TRANSPARENT);
    }
    if (!g_ovPix) return;
    const COLORREF BG = RGB(16, 17, 22);
    auto P = [&](float v) { return (int)(v * s + 0.5f); };
    auto fill = [&](float x0, float y0, float x1, float y1, COLORREF c) { RECT r = {P(x0), P(y0), P(x1), P(y1)}; SetBkColor(g_ovDc, c); ExtTextOutA(g_ovDc, 0, 0, ETO_OPAQUE, &r, "", 0, NULL); SetBkMode(g_ovDc, TRANSPARENT); };
    auto text = [&](float x0, float x1, float y, COLORREF c, UINT align, const char* t) { RECT r = {P(x0), P(y), P(x1), P(y + OV_LH)}; SetTextColor(g_ovDc, c); DrawTextA(g_ovDc, t, -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); };
    { RECT all = {0, 0, g_ovW, g_ovH}; SetBkColor(g_ovDc, BG); ExtTextOutA(g_ovDc, 0, 0, ETO_OPAQUE, &all, "", 0, NULL); SetBkMode(g_ovDc, TRANSPARENT); }
    const float L = OV_PAD, R = OV_W - OV_PAD; char line[96];
    SelectObject(g_ovDc, g_ovFontB); text(L, R, OV_PAD, RGB(255, 190, 90), DT_LEFT, "Graphics settings");
    SelectObject(g_ovDc, g_ovFont); snprintf(line, sizeof line, "build %s", TY_BUILD_ID_A); text(L, R, OV_PAD, RGB(130, 134, 145), DT_RIGHT, line);
    if (g_ovSel < g_ovTop) g_ovTop = g_ovSel;
    if (g_ovTop > 0 && g_ovItems[g_ovTop - 1].type == OV_HEAD && g_ovTop == g_ovSel) g_ovTop--;   // bring the heading along when scrolling up
    if (g_ovSel >= g_ovTop + rows) g_ovTop = g_ovSel - rows + 1;
    if (g_ovTop > OV_NITEMS - rows) g_ovTop = OV_NITEMS - rows;
    if (g_ovTop < 0) g_ovTop = 0;
    const float y0 = OV_PAD + OV_LH;
    for (int r = 0; r < rows; r++) {
        int i = g_ovTop + r; const OvItem& it = g_ovItems[i]; float y = y0 + r * OV_LH; bool sel = i == g_ovSel;
        if (it.type == OV_HEAD) { SelectObject(g_ovDc, g_ovFontB); text(L, R, y, RGB(150, 200, 255), DT_LEFT, it.label); SelectObject(g_ovDc, g_ovFont); continue; }
        if (sel) fill(L - 4, y + 1, R - 8, y + OV_LH - 1, RGB(52, 66, 98));
        COLORREF c = sel ? RGB(255, 255, 255) : RGB(214, 216, 222);
        text(L + 10, 270, y, c, DT_LEFT, it.label);
        if (it.type == OV_ACT) { text(270, R - 16, y, sel ? RGB(255, 220, 90) : RGB(150, 154, 165), DT_RIGHT, sel ? "press Enter" : "start"); continue; }
        if (it.type == OV_ONOFF || it.type == OV_ALL) { bool on = it.type == OV_ALL ? !g_userOff : g_ovVal[i] > 0.5f; text(270, R - 16, y, on ? RGB(120, 220, 130) : RGB(225, 120, 110), DT_RIGHT, on ? "On" : "Off"); continue; }
        float f = (g_ovVal[i] - it.lo) / (it.hi - it.lo); f = f < 0 ? 0 : f > 1 ? 1 : f;
        fill(278, y + 10, 408, y + 15, RGB(62, 66, 78)); fill(278, y + 10, 278 + 130 * f, y + 15, sel ? RGB(255, 200, 90) : RGB(150, 160, 185));
        if (it.type == OV_INT || it.step >= 5) snprintf(line, sizeof line, "%d", (int)(g_ovVal[i] + 0.5f)); else snprintf(line, sizeof line, "%.2f", g_ovVal[i]);
        text(410, R - 16, y, c, DT_RIGHT, line);
    }
    if (rows < OV_NITEMS) {   // scroll bar
        float h = (float)rows * OV_LH, a = h * g_ovTop / OV_NITEMS, b = h * (g_ovTop + rows) / OV_NITEMS;
        fill(R - 4, y0, R, y0 + h, RGB(40, 43, 52)); fill(R - 4, y0 + a, R, y0 + b, RGB(130, 136, 150));
    }
    const float yh = y0 + rows * OV_LH;
    text(L, R, yh, RGB(160, 164, 175), DT_LEFT, "Up/Down: choose    Left/Right: change");
    text(L, R, yh + OV_LH, RGB(160, 164, 175), DT_LEFT, "Enter: keep    Esc: undo all changes");
    GdiFlush();
    for (int p = 0; p < g_ovW * g_ovH; p++) { unsigned char* px = g_ovPix + p * 4; px[3] = px[0] == 22 && px[1] == 17 && px[2] == 16 ? 222 : 255; }
}
// Log-only GL state dump for the first frames the panel draws (TEST uses it to find what differs before and after a draw).
typedef void(WINAPI* ov_gi_t)(GLenum, GLint*);
typedef GLboolean(WINAPI* ov_isen_t)(GLenum);
typedef GLenum(WINAPI* ov_err_t)(void);
static void OvDumpState(const char* tag) {
    static ov_gi_t getI = (ov_gi_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glGetIntegerv");
    static ov_isen_t isEn = (ov_isen_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glIsEnabled");
    static ov_err_t getErr = (ov_err_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glGetError");
    if (!getI) return;
    struct { const char* n; GLenum e; } ints[] = {
        {"program", 0x8B8D}, {"drawFB", 0x8CA6}, {"readFB", 0x8CAA}, {"vao", 0x85B5}, {"arrayBuf", 0x8894}, {"elemBuf", 0x8895},
        {"packBuf", 0x88ED}, {"unpackBuf", 0x88EF}, {"activeTex", 0x84E0}, {"tex2D", 0x8069}, {"drawBuf", 0x0C01}, {"readBuf", 0x0C02},
        {"matrixMode", 0x0BA0}, {"unpackAlign", 0x0CF5}, {"unpackRowLen", 0x0CF2}, {"blendSrc", 0x0BE1}, {"blendDst", 0x0BE0}, {"depthFunc", 0x0B74}};
    GLint v = 0; char line[640]; int n = snprintf(line, sizeof line, "[overlay-state] %s", tag);
    for (auto& i : ints) { getI(i.e, &v); n += snprintf(line + n, sizeof line - n, " %s=%d", i.n, v); }
    GLint vp[4] = {0, 0, 0, 0}, sc[4] = {0, 0, 0, 0}; getI(0x0BA2, vp); getI(0x0C10, sc);
    n += snprintf(line + n, sizeof line - n, " viewport=%d,%d,%d,%d scissor=%d,%d,%d,%d", vp[0], vp[1], vp[2], vp[3], sc[0], sc[1], sc[2], sc[3]);
    if (isEn) n += snprintf(line + n, sizeof line - n, " depth=%d stencil=%d scissorOn=%d blend=%d cull=%d alphaTest=%d",
        isEn(0x0B71), isEn(0x0B90), isEn(0x0C11), isEn(0x0BE2), isEn(0x0B44), isEn(0x0BC0));
    if (getErr) n += snprintf(line + n, sizeof line - n, " glError=%#x", (unsigned)getErr());
    logf("%s", line);
}

static void OvBlit(const unsigned char* pix, int W, int H, int X, int Y) {   // BGRA, bottom-up, onto the back buffer
    typedef void(WINAPI* wp_t)(GLint, GLint); typedef void(WINAPI* pd_t)(GLsizei, GLsizei, GLenum, GLenum, const void*);
    typedef void(WINAPI* up_t)(GLenum); typedef void(WINAPI* pa_t)(GLbitfield); typedef void(WINAPI* pca_t)(GLbitfield); typedef void(WINAPI* v_t)(void);
    typedef void(WINAPI* gi_t)(GLenum, GLint*); typedef void(WINAPI* fb_t)(GLenum, GLuint); typedef void(WINAPI* en_t)(GLenum);
    typedef void(WINAPI* bva_t)(GLuint); typedef void(WINAPI* bb_t)(GLenum, GLuint); typedef void(WINAPI* at_t)(GLenum);
    static wp_t wp = (wp_t)GLProc("glWindowPos2i");
    static pd_t pd = (pd_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glDrawPixels");
    // The raw entry points, not GLProc(): GLProc returns the DLL hooks. h_glUseProgram runs PbrApply/LightApply and rewrites g_curProg,
    // and h_glActiveTexture / h_glBindTexture rewrite the g_activeUnit / g_bound2D caches. Raw calls leave those caches alone.
    static up_t up = (up_t)o_glUseProgram;
    static fb_t bindFb = o_glBindFramebuffer;
    static bva_t bindVao = (bva_t)GLProc("glBindVertexArray");
    static bb_t bindBuf = (bb_t)GLProc("glBindBuffer");
    static at_t activeTex = (at_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glActiveTexture");
    static pa_t pushA = (pa_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPushAttrib");
    static v_t popA = (v_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPopAttrib");
    static pca_t pushC = (pca_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPushClientAttrib");
    static v_t popC = (v_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPopClientAttrib");
    static gi_t getI = (gi_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glGetIntegerv");
    static en_t enable = (en_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glEnable");
    static en_t disable = (en_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glDisable");
    typedef void(WINAPI* cm_t)(GLboolean, GLboolean, GLboolean, GLboolean); typedef void(WINAPI* db_t)(GLenum);
    typedef void(WINAPI* pz_t)(GLfloat, GLfloat); typedef void(WINAPI* bf_t)(GLenum, GLenum);
    typedef void(WINAPI* ps_t)(GLenum, GLint);
    static cm_t colorMask = (cm_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glColorMask");
    static db_t drawBuffer = (db_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glDrawBuffer");
    static pz_t pixelZoom = (pz_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPixelZoom");
    static bf_t blendFunc = (bf_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glBlendFunc");
    static ps_t ps = (ps_t)GetProcAddress(GetModuleHandleA("opengl32.dll"), "glPixelStorei");
    if (!wp || !pd || !pushA || !popA || !pushC || !popC || !getI || !enable || !disable) {
        static bool logged; if (!logged) { logged = true; logf("[overlay] draw skipped: missing GL entry point (wp=%p pd=%p)", (void*)wp, (void*)pd); }
        return;
    }
    static int dumped;                             // log the state before and after the first three draws
    bool dump = dumped < 3;
    if (dump) OvDumpState("before draw");
    // Everything the draw can touch. GL_ALL_ATTRIB_BITS covers enables, colour, pixel, depth, blend, scissor, viewport, texture-env and
    // current state, and the client bit covers pixel-store and client vertex arrays. Bindings that the attribute stack does not save
    // (program, FBO, VAO, buffers, active texture) are saved by hand below. Matrices are not touched: glWindowPos2i and glDrawPixels ignore them.
    GLint prog = 0, drawFb = 0, readFb = 0, vao = 0, arrBuf = 0, elemBuf = 0, packBuf = 0, unpackBuf = 0, activeT = 0;
    getI(0x8B8D, &prog); getI(0x8CA6, &drawFb); getI(0x8CAA, &readFb); getI(0x85B5, &vao); getI(0x8894, &arrBuf); getI(0x8895, &elemBuf);
    getI(0x88ED, &packBuf); getI(0x88EF, &unpackBuf); getI(0x84E0, &activeT);
    pushA(0xFFFFFFFF /*GL_ALL_ATTRIB_BITS*/);
    pushC(0xFFFFFFFF /*GL_CLIENT_ALL_CLIENT_ATTRIB_BITS*/);
    if (up) up(0);
    if (bindFb) { bindFb(0x8CA9 /*GL_DRAW_FRAMEBUFFER*/, 0); bindFb(0x8CAA /*GL_READ_FRAMEBUFFER*/, 0); }
    if (bindVao) bindVao(0);
    if (bindBuf) { bindBuf(0x8894, 0); bindBuf(0x8895, 0); bindBuf(0x88EF /*PIXEL_UNPACK*/, 0); bindBuf(0x88ED /*PIXEL_PACK*/, 0); }
    if (activeTex) activeTex(0x84C0 /*GL_TEXTURE0*/);      // glDrawPixels samples no textures; the unit is set back below
    disable(0x0B71 /*DEPTH_TEST*/); disable(0x0B90 /*STENCIL_TEST*/); disable(0x0C11 /*SCISSOR_TEST*/); disable(0x0BC0 /*ALPHA_TEST*/); enable(0x0BE2 /*BLEND*/);
    if (colorMask) colorMask(1, 1, 1, 1);          // a leftover colour mask would hide the panel
    if (drawBuffer) drawBuffer(0x0405 /*GL_BACK*/);
    if (pixelZoom) pixelZoom(1.0f, 1.0f);
    if (blendFunc) blendFunc(0x0302 /*SRC_ALPHA*/, 0x0303 /*ONE_MINUS_SRC_ALPHA*/);
    if (ps) { ps(0x0CF5 /*UNPACK_ALIGNMENT*/, 4); ps(0x0CF2 /*UNPACK_ROW_LENGTH*/, 0); ps(0x0CF3 /*UNPACK_SKIP_ROWS*/, 0); ps(0x0CF4 /*UNPACK_SKIP_PIXELS*/, 0); }
    if (up) up(0);                                 // program 0 for the fixed-function path; restored from prog below
    wp(X, Y);
    pd(W, H, 0x80E1 /*GL_BGRA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, pix);
    // restore: hand-saved bindings first, then the attribute stacks
    if (up) up((GLuint)prog);
    if (bindFb) { bindFb(0x8CA9, (GLuint)drawFb); bindFb(0x8CAA, (GLuint)readFb); }
    if (bindVao) bindVao((GLuint)vao);
    if (bindBuf) { bindBuf(0x8894, (GLuint)arrBuf); bindBuf(0x8895, (GLuint)elemBuf); bindBuf(0x88EF, (GLuint)unpackBuf); bindBuf(0x88ED, (GLuint)packBuf); }
    if (activeTex) activeTex((GLenum)activeT);
    popC(); popA();
    if (dump) { OvDumpState("after draw"); dumped++; }
}

static void OvDraw(HDC dc) {
    HWND wnd = WindowFromDC(dc); RECT rc;
    if (!wnd || !GetClientRect(wnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
    float s = OvScaleFor(rc.right, rc.bottom);
    OvRender(s, OvVisibleRows(s, rc.bottom)); if (g_ovPix) OvBlit(g_ovPix, g_ovW, g_ovH, 12, rc.bottom - (int)(OV_PAD * s + 0.5f) - g_ovH);
}
// One line of text at the top right: which effect the comparison picture being taken shows.
static void OvLabel(HDC dc, const char* t) {
    HWND wnd = WindowFromDC(dc); RECT rc;
    if (!wnd || !GetClientRect(wnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
    static HDC mem; static HBITMAP bmp; static HFONT font; static unsigned char* pix; static int W, H; static std::string last;
    float s = OvScaleFor(rc.right, rc.bottom); int h = (int)(34 * s + 0.5f);
    if (!mem) { mem = CreateCompatibleDC(NULL); SetBkMode(mem, TRANSPARENT); }
    if (last != t || h != H) {
        if (h != H || !font) { HFONT f = CreateFontA(-(int)(19 * s + 0.5f), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, "Segoe UI"); SelectObject(mem, f); if (font) DeleteObject(font); font = f; }
        SIZE sz = {}; GetTextExtentPoint32A(mem, t, (int)strlen(t), &sz); int w = std::min((int)(sz.cx + 28 * s), (int)rc.right);
        BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        unsigned char* np = NULL; HBITMAP nb = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, (void**)&np, NULL, 0); if (!nb) return;
        SelectObject(mem, nb); if (bmp) DeleteObject(bmp); bmp = nb; pix = np; W = w; H = h; last = t;
        RECT r = {0, 0, W, H}; SetBkColor(mem, RGB(16, 17, 22)); ExtTextOutA(mem, 0, 0, ETO_OPAQUE, &r, "", 0, NULL); SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(255, 200, 90)); DrawTextA(mem, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); GdiFlush();
        for (int p = 0; p < W * H; p++) { unsigned char* q = pix + p * 4; q[3] = q[0] == 22 && q[1] == 17 && q[2] == 16 ? 222 : 255; }
    }
    int pad = (int)(OV_PAD * s + 0.5f); OvBlit(pix, W, H, std::max(0, (int)rc.right - pad - W), rc.bottom - pad - H);
}

// Windows treats F10 (and a lone Alt) as "open the window menu": DefWindowProc then sits in its own menu loop and the game draws nothing until the key is
// pressed again. The game window has no menu, so both are dropped here. Alt+F4 and Alt+Space keep working. GetAsyncKeyState still sees the key.
static WNDPROC g_ovOldProc; static bool g_ovWndUni;
// While the panel is open its keys must not reach the game as well: Esc also opened the pause menu, arrows moved Ty. Only presses are held back, releases
// always pass, so no key can get stuck. The block ends when the key that closed the panel is up again.
static volatile bool g_ovBlockKeys;
static bool OvIsPanelKey(int vk) { return vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_RETURN || vk == VK_ESCAPE || vk == g_ovVk; }
static void OvUpdateBlock() {
    if (g_ovOpen) { g_ovBlockKeys = true; return; }
    if (!g_ovBlockKeys) return;
    const int k[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE}; for (int v : k) if (GetAsyncKeyState(v) & 0x8000) return;
    g_ovBlockKeys = false;
}
// the same for a game that polls the keyboard (only the game's own imports are redirected; this DLL still sees the real state)
static SHORT(WINAPI* o_GetAsyncKeyState)(int); static SHORT(WINAPI* o_GetKeyState)(int); static BOOL(WINAPI* o_GetKeyboardState)(PBYTE);
static SHORT WINAPI h_GetAsyncKeyState(int vk) { return g_ovBlockKeys && OvIsPanelKey(vk) ? 0 : o_GetAsyncKeyState(vk); }
static SHORT WINAPI h_GetKeyState(int vk) { return g_ovBlockKeys && OvIsPanelKey(vk) ? 0 : o_GetKeyState(vk); }
static BOOL WINAPI h_GetKeyboardState(PBYTE s) { BOOL r = o_GetKeyboardState(s); if (r && g_ovBlockKeys) for (int v = 0; v < 256; v++) if (OvIsPanelKey(v)) s[v] = 0; return r; }
static void OvInstallInput(HMODULE exe) {
    PatchIAT(exe, "USER32.dll", "GetAsyncKeyState", (void*)h_GetAsyncKeyState, (void**)&o_GetAsyncKeyState);
    PatchIAT(exe, "USER32.dll", "GetKeyState", (void*)h_GetKeyState, (void**)&o_GetKeyState);
    PatchIAT(exe, "USER32.dll", "GetKeyboardState", (void*)h_GetKeyboardState, (void**)&o_GetKeyboardState);
}
static LRESULT CALLBACK OvWndProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if ((m == WM_SYSKEYDOWN || m == WM_SYSKEYUP) && wp == VK_F10) return 0;
    if (m == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_KEYMENU && lp == 0) return 0;
    if (g_ovBlockKeys && m == WM_KEYDOWN && OvIsPanelKey((int)wp)) return 0;
    if (g_ovBlockKeys && m == WM_CHAR && (wp == VK_ESCAPE || wp == VK_RETURN)) return 0;
    if (g_ovBlockKeys && m == WM_INPUT) {
        RAWINPUT ri; UINT sz = sizeof ri;
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != (UINT)-1 && ri.header.dwType == RIM_TYPEKEYBOARD && !(ri.data.keyboard.Flags & RI_KEY_BREAK) && OvIsPanelKey(ri.data.keyboard.VKey))
            return g_ovWndUni ? DefWindowProcW(w, m, wp, lp) : DefWindowProcA(w, m, wp, lp);
    }
    return g_ovWndUni ? CallWindowProcW(g_ovOldProc, w, m, wp, lp) : CallWindowProcA(g_ovOldProc, w, m, wp, lp);
}
static void OvHookWindow(HWND w) {
    static HWND done; if (!w || w == done) return;
    done = w; g_ovWndUni = IsWindowUnicode(w) != 0;
    WNDPROC cur = (WNDPROC)(g_ovWndUni ? GetWindowLongPtrW(w, GWLP_WNDPROC) : GetWindowLongPtrA(w, GWLP_WNDPROC));
    if (!cur || cur == OvWndProc) return;
    g_ovOldProc = cur;                             // set before the switch: a message can arrive in between
    if (g_ovWndUni) SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)OvWndProc); else SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)OvWndProc);
    logf("[overlay] F10 window-menu key blocked");
}

// Keys are read while the game window is in front, once per frame before the swap. A held arrow key repeats.
static void OverlayFrame(HDC dc) {
    char label[128]; if (TestSetLabel(label, sizeof label)) OvLabel(dc, label);   // drawn after the picture was read: the files stay clean
    if (TestSetBusy()) return;                     // the pictures must not show the panel
    if (g_ovReopen && !g_llFile && !g_ovOpen) { g_ovReopen = false; OvOpen(); }
    if (!g_ovVk) { if (g_ovOpen) OvRevertAndClose(); OvUpdateBlock(); return; }
    HWND wnd = WindowFromDC(dc); OvHookWindow(wnd);
    bool front = wnd && GetForegroundWindow() == wnd; ULONGLONG now = GetTickCount64();
    auto edge = [&](int idx, int vk, bool repeat) {
        bool d = front && (GetAsyncKeyState(vk) & 0x8000) != 0, f = d && !g_ovKeyDown[idx]; g_ovKeyDown[idx] = d;
        if (f) g_ovKeyNext[idx] = now + 400; else if (d && repeat && now >= g_ovKeyNext[idx]) { g_ovKeyNext[idx] = now + 70; f = true; }
        return f; };
    bool tog = edge(0, g_ovVk, false);
    bool up = edge(1, VK_UP, true), dn = edge(2, VK_DOWN, true), lf = edge(3, VK_LEFT, true), rt = edge(4, VK_RIGHT, true), en = edge(5, VK_RETURN, false), es = edge(6, VK_ESCAPE, false);
    if (!g_ovOpen) { if (tog) OvOpen(); }
    else {
        bool act = g_ovItems[g_ovSel].type == OV_ACT;
        if (es) OvRevertAndClose();
        else if (en && act) OvAction(g_ovSel);
        else if (en || tog) OvKeep();
        else {
            if (up) OvMove(-1);
            if (dn) OvMove(1);
            const OvItem& it = g_ovItems[g_ovSel];
            if (it.type == OV_ALL) { if (lf || rt) OvSetAll(rt); }
            else if (!act && lf) OvSetVal(g_ovSel, g_ovVal[g_ovSel] - it.step);
            if (it.type != OV_ALL && !act && rt) OvSetVal(g_ovSel, g_ovVal[g_ovSel] + it.step);
        }
    }
    OvUpdateBlock();
    if (g_ovOpen) {
        OvDraw(dc);
        static int frames; if (++frames == 1 || frames == 120) logf("[overlay] drawn frame %d (front=%d)", frames, (int)front);
    }
}
