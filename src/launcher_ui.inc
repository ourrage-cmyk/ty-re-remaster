// ------------------------------------------------------------ settings model (included by TYLauncher.c)
// Switches/selectors map to tyrender.ini; sliders map to float keys. While the game runs, every change is written immediately and
// tyrender\reload is created, so the DLL re-reads the ini on the fly (live balancing).
typedef struct { int ao, aoSlices, aoSteps, atmos, atmosSteps, tess, tessAll, tessLevel, post, aa, shScale, shTaps, gi, giRays, contact; } Settings;
#define NPRESET 4   // Low, Medium, High, Ultra ; no button selected = custom mix
static const wchar_t* kPresets[NPRESET] = { L"Low", L"Medium", L"High", L"Ultra" };
static const float kPresetHaze[NPRESET] = { 2.5f, 1.2f, 1.2f, 1.0f };
static const float kPresetGrade[NPRESET][2] = { { 1.00f, 1.03f }, { 0.94f, 1.18f }, { 0.94f, 1.18f }, { 0.94f, 1.18f } };   // brightness, saturation: Medium+ match the original game (measured vs vanilla A/B shots)   // [atmos] Intensity written by the preset
static const Settings kPresetVals[NPRESET] = {
    // ao sl st atm st  tes all lvl post aa shS taps gi rays contact     (measured on the merged build, RX 7600 XT, 2560x1440: stock 5.7 ms, Low 6.0, Medium 11.1, High 17.2, Ultra 32.1)
    {  0, 2, 4,  0, 12,  0, 0,  4,  1,  1,  1,  8,  0, 1, 0 },
    {  1, 3, 6,  1, 24,  1, 0,  8,  1,  2,  2, 16,  0, 1, 0 },
    {  1, 3, 6,  1, 24,  1, 0,  8,  1,  2,  2, 16,  1, 1, 1 },
    {  1, 4, 8,  1, 32,  1, 1, 24,  1,  2,  4, 32,  1, 2, 1 },
};
typedef struct { const wchar_t* sec; const wchar_t* key; const wchar_t* label; float mn, mx, def; const wchar_t* tip; } Slider;
static Slider g_sl[] = {
    { L"post",    L"Brightness",    L"Brightness",          0.70f, 1.50f, 0.94f, L"Overall picture brightness." },
    { L"post",    L"Contrast",      L"Contrast",            0.80f, 1.30f, 1.00f, L"Difference between dark and light." },
    { L"post",    L"Saturation",    L"Colour intensity",    0.60f, 1.60f, 1.18f, L"How strong colours are." },
    { L"ao",      L"Strength",      L"Crevice shadows",     0.00f, 1.50f, 0.60f, L"Darkness in small gaps. Needs Contact shading." },
    { L"ao",      L"WideStrength",  L"Corner darkness",     0.00f, 2.00f, 1.00f, L"Darkness where walls meet the ground. Needs Contact shading." },
    { L"shadows", L"Strength",      L"Shadow darkness",     0.00f, 1.00f, 0.50f, L"How dark shadows are." },
    { L"shadows", L"GrassStrength", L"Shadows on grass",    0.00f, 1.00f, 0.35f, L"How dark shadows on grass are." },
    { L"gi",      L"Strength",      L"Bounce light",        0.00f, 3.00f, 0.70f, L"Strength of light bouncing between surfaces. Needs Bounce light." },
    { L"fog",     L"Amount",        L"Fog amount",          0.00f, 3.00f, 1.00f, L"Strength of the game's own fog." },
    { L"fog",     L"Distance",      L"Fog distance",        0.30f, 4.00f, 1.00f, L"How far away the game's own fog starts." },
    { L"atmos",   L"Intensity",     L"Distance haze",       0.00f, 12.00f, 1.20f, L"Dust and haze over far-away scenery. Needs Fog and sun beams." },
    { L"atmos",   L"SunIntensity",  L"Sun beams",        0.00f, 8.00f, 2.00f, L"Brightness of sun beams. Needs Fog and sun beams." },
    { L"atmos",   L"ContactShadows",L"Contact shadows",     0.00f, 1.00f, 0.00f, L"Small sharp shadows where things touch the ground. Slower." },
    { L"tess",    L"ReliefDepth",   L"Surface relief",      0.00f, 10.00f, 3.00f, L"Depth of cracks and grain. Needs Surface detail." },
    { L"post",    L"Sharpen",       L"Sharpening",          0.00f, 1.00f, 0.35f, L"Crispness of edges." },
};
#define NSL (int)(sizeof g_sl / sizeof g_sl[0])
#define SL_CONTACT 12   // index of the slider that has a performance cost

// ------------------------------------------------------------ performance cost model
// ms of GPU frame time added by each effect at 2560x1440, measured with the renderer's GPU timestamp queries on an AMD RX 7600 XT
// (stock engine = about 4.6 ms there). Fitted points: AO 7.4 (4 slices x 8 steps), GI 13.1 (3 rays) / 32.4 (8 rays), atmosphere 10.2 (48 steps, half-res),
// tessellation env relief 3.3 (level 8) / 5.6 (level 24), shadows 3.4 (4096) / 7.2 (8192) at 32 taps, TAA 0.8. PBR 0.0. See PERFORMANCE.md.
static float Rf(const wchar_t* sec, const wchar_t* key, float def);
enum { C_AO, C_GI, C_ATM, C_TESS, C_POST, C_SHADOW, C_N };
static float g_cost[C_N], g_costTotal, g_pixScale = 1.0f; static int g_resW = 2560, g_resH = 1440;
static float CostEstimate(const Settings* s, float* out) {
    // fitted to the merged build (default view, 2560x1440, RX 7600 XT, stock 5.4-5.7 ms): AO v2 +1.42 at 3x6; froxel fog +2.1, contact shadows +1.6; detail layer +0.3 (Scope=skin), world tessellation (Scope=all) ~+4.2;
    // shadows 4096/16 taps +1.06, 8192/32 taps ~+5.7; TAA +0.8; Hi-Z GI +4.7 for 1 ray (+0.8 per extra). Preset totals measured: Medium 6.8, Balanced 5.4, High 17.9, Ultra 26.4 ms over stock.
    float px = g_pixScale, hx = 0.5f + 0.5f * px, t = 0; float c[C_N];
    c[C_AO]     = s->ao ? (0.5f + 0.051f * (s->aoSlices * s->aoSteps)) * px : 0;
    c[C_GI]     = s->gi ? (4.7f + 0.8f * (s->giRays - 1)) * px : 0;
    c[C_ATM]    = s->atmos ? (2.1f + (s->contact ? 1.6f : 0.0f)) * px : (s->contact ? 1.6f * px : 0.0f);
    c[C_TESS]   = s->tess ? (s->tessAll ? 4.2f + 0.02f * (s->tessLevel - 8) : 0.3f) * hx : 0;
    c[C_POST]   = s->post ? (s->aa == 0 ? 0.3f : s->aa == 1 ? 0.5f : 0.8f) * px : 0;
    c[C_SHADOW] = (s->shScale == 4 ? 5.7f * (0.6f + 0.4f * s->shTaps / 32.0f) : s->shScale == 2 ? 1.06f * (0.6f + 0.4f * s->shTaps / 16.0f) : 0.6f) * hx;
    for (int i = 0; i < C_N; i++) { t += c[i]; if (out) out[i] = c[i]; }
    return t * (1.0f + 0.0075f * (t > 7.0f ? t - 7.0f : 0.0f));   // effects interact: High/Ultra measure 7-18% above the sum of single costs
}
static void W(const wchar_t* sec, const wchar_t* key, int v) { wchar_t b[32]; swprintf(b, 32, L"%d", v); WritePrivateProfileStringW(sec, key, b, g_ini); }
static void Wf(const wchar_t* sec, const wchar_t* key, float v) { wchar_t b[32]; swprintf(b, 32, L"%.3f", v); WritePrivateProfileStringW(sec, key, b, g_ini); }
static int R(const wchar_t* sec, const wchar_t* key, int def) { return GetPrivateProfileIntW(sec, key, def, g_ini); }
static float Rf(const wchar_t* sec, const wchar_t* key, float def) { wchar_t b[32], d[32]; swprintf(d, 32, L"%.3f", def); GetPrivateProfileStringW(sec, key, d, b, 32, g_ini); return (float)_wtof(b); }
static void SaveSettings(const Settings* s) {
    W(L"ao", L"Enable", s->ao); W(L"ao", L"Legacy", 0); W(L"ao", L"Slices", s->aoSlices); W(L"ao", L"Steps", s->aoSteps);
    W(L"atmos", L"Enable", s->atmos); W(L"atmos", L"Froxel", 1); W(L"atmos", L"Steps", s->atmosSteps);
    W(L"tess", L"Enable", s->tess); WritePrivateProfileStringW(L"tess", L"Scope", s->tessAll ? L"all" : L"skin", g_ini); W(L"tess", L"MaxLevel", s->tessLevel); W(L"tess", L"Debug", 0);
    W(L"post", L"Enable", s->post); W(L"post", L"AA", s->aa);
    W(L"shadows", L"Patch", 1); W(L"shadows", L"MapScale", s->shScale); W(L"shadows", L"Taps", s->shTaps);
    W(L"gi", L"Enable", s->gi); W(L"gi", L"Mode", 1); W(L"gi", L"Rays", s->giRays);
    W(L"debug", L"CaptureFrame", 0); W(L"debug", L"CaptureFrame2", 0);
}
static void LoadSettings(Settings* s) {
    wchar_t b[16];
    s->ao = R(L"ao", L"Enable", 1); s->aoSlices = R(L"ao", L"Slices", 3); s->aoSteps = R(L"ao", L"Steps", 6);
    s->atmos = R(L"atmos", L"Enable", 1); s->atmosSteps = R(L"atmos", L"Steps", 24);
    s->tess = R(L"tess", L"Enable", 1); GetPrivateProfileStringW(L"tess", L"Scope", L"skin", b, 16, g_ini); s->tessAll = !_wcsicmp(b, L"all"); s->tessLevel = R(L"tess", L"MaxLevel", 8);
    s->post = R(L"post", L"Enable", 1); s->aa = R(L"post", L"AA", 2);
    s->shScale = R(L"shadows", L"MapScale", 2); s->shTaps = R(L"shadows", L"Taps", 16);
    s->gi = R(L"gi", L"Enable", 0); s->giRays = R(L"gi", L"Rays", 1); s->contact = Rf(L"atmos", L"ContactShadows", 0.0f) > 0.0f;
}

// The game's own settings.ini (Documents\TY the Tasmanian Tiger) uses "Key = value"; rewrite values in place, keeping the format.
static void GameSettingsPath(wchar_t* out) { wchar_t docs[MAX_PATH] = L""; SHGetFolderPathW(NULL, 0x0005 /*CSIDL_PERSONAL*/, NULL, 0, docs); swprintf(out, MAX_PATH, L"%ls\\TY the Tasmanian Tiger\\settings.ini", docs); }
static void SetGameDetail(int high) {
    wchar_t path[MAX_PATH]; GameSettingsPath(path);
    FILE* f = _wfopen(path, L"rb"); if (!f) return;
    static char buf[16384]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    wchar_t bak[MAX_PATH + 8]; swprintf(bak, MAX_PATH + 8, L"%ls.tyhd_backup", path);
    if (GetFileAttributesW(bak) == INVALID_FILE_ATTRIBUTES) CopyFileW(path, bak, TRUE);       // keep the user's original once
    static const char* keys[] = { "DetailLevel", "Props", "PropDetailLevel", "Grass", "Anisotropic", "Detail", "ReflectionDetail" };
    static char out[20000]; out[0] = 0; char* line = strtok(buf, "\n");
    while (line) {
        char l2[512]; strncpy(l2, line, 511); l2[511] = 0; size_t L = strlen(l2); if (L && l2[L - 1] == '\r') l2[--L] = 0;
        char key[64] = ""; sscanf(l2, " %63[^= ]", key);
        int hit = 0; for (int i = 0; i < 7; i++) if (!strcmp(key, keys[i])) hit = 1;
        if (hit) { char nl[128]; snprintf(nl, sizeof nl, "%s = %s", key, high ? "high" : (!strcmp(key, "Props") || !strcmp(key, "Anisotropic") || !strcmp(key, "ReflectionDetail")) ? "low" : "mid"); strcat(out, nl); }
        else strcat(out, l2);
        strcat(out, "\r\n"); line = strtok(NULL, "\n");
    }
    f = _wfopen(path, L"wb"); if (f) { fwrite(out, 1, strlen(out), f); fclose(f); }
}
static int GameDetailIsHigh(void) { wchar_t path[MAX_PATH]; GameSettingsPath(path); FILE* f = _wfopen(path, L"rb"); if (!f) return 0; char b[16384]; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; return strstr(b, "Props = high") != NULL; }

// ------------------------------------------------------------ clash guard (issue #13)
// tyrender.ini is the single source of truth. The game's own settings.ini has SSAO and MSAA switches of its own that duplicate
// what tyrender does (the DLL's AO, its Edge smoothing). This warns in the status line; the button next to it (GameClashFix) turns them off when pressed.
// Rules mirror CheckGameSettingsClash in tyrender.cpp (which logs the same warning). Config tyrender.ini [clash] Check=0 turns it off.
static int GameDisplayValue(const char* key, char* val, int vn) {   // [Display] key of the game's settings.ini; 0 = not found
    wchar_t path[MAX_PATH]; GameSettingsPath(path); FILE* f = _wfopen(path, L"rb"); if (!f) return 0;
    static char b[16384]; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
    int in = 0, found = 0;
    for (char* p = b; *p && !found; ) {
        char* e = strchr(p, '\n'); size_t L = e ? (size_t)(e - p) : strlen(p);
        char line[256]; if (L > 255) L = 255; memcpy(line, p, L); line[L] = 0;
        char* q = line; while (*q == ' ' || *q == '\t') q++;
        if (*q == '[') in = !_strnicmp(q, "[Display]", 9);
        else if (in) { char k[64] = "", v[64] = ""; if (sscanf(q, " %63[^= ] = %63s", k, v) == 2 && !_stricmp(k, key)) { strncpy(val, v, vn - 1); val[vn - 1] = 0; found = 1; } }
        p = e ? e + 1 : p + L;
    }
    return found;
}
// Turns both off in the game's settings.ini, only when the button is pressed. Every other byte of the file stays as it is; the first original is kept as .tyhd_backup.
static int GameClashFix(void) {
    wchar_t path[MAX_PATH], bak[MAX_PATH + 16]; GameSettingsPath(path); FILE* f = _wfopen(path, L"rb"); if (!f) return 0;
    static char b[16384], o[17000]; size_t n = fread(b, 1, sizeof b, f), w = 0; fclose(f); if (n >= sizeof b) return 0;   // larger than expected: leave it alone
    swprintf(bak, MAX_PATH + 16, L"%ls.tyhd_backup", path); if (GetFileAttributesW(bak) == INVALID_FILE_ATTRIBUTES && !CopyFileW(path, bak, TRUE)) return 0;
    int in = 0, hits = 0;
    for (size_t p = 0; p < n; ) {
        size_t e = p; while (e < n && b[e] != '\n') e++;
        size_t t = e; if (t > p && b[t - 1] == '\r') t--;          // text ends before the line break
        char line[256], k[64] = ""; size_t L = t - p; if (L > 255) L = 255; memcpy(line, b + p, L); line[L] = 0;
        char* q = line; while (*q == ' ' || *q == '\t') q++;
        const char* nv = NULL;
        if (*q == '[') in = !_strnicmp(q, "[Display]", 9);
        else if (in && strchr(q, '=') && sscanf(q, " %63[^= ]", k) == 1) nv = !_stricmp(k, "SSAO") ? "false" : !_stricmp(k, "MSAA") ? "off" : NULL;
        if (nv && hits < 8) { hits++; w += (size_t)snprintf(o + w, 128, "%s = %s", k, nv); } else { memcpy(o + w, b + p, t - p); w += t - p; }
        if (e < n) e++;
        memcpy(o + w, b + t, e - t); w += e - t; p = e;
    }
    if (!hits || !(f = _wfopen(path, L"wb"))) return 0;
    size_t done = fwrite(o, 1, w, f); fclose(f); return done == w;
}
// Warning text for the status line; empty when the game and tyrender agree or the check is off.
static void GameClashText(wchar_t* out, int n) {
    out[0] = 0; if (!GetPrivateProfileIntW(L"clash", L"Check", 1, g_ini)) return;
    char v[64] = "";
    int ssao = GameDisplayValue("SSAO", v, sizeof v) && !_stricmp(v, "true");
    int msaa = GameDisplayValue("MSAA", v, sizeof v) && atoi(v) >= 2;   // "off", "2x", "4x", "8x"
    int aa = R(L"post", L"AA", 2);                                      // tyrender Edge smoothing: 0 off, 1 FXAA, 2 TAA, 3 TAA + FXAA
    if (!ssao && !(msaa && aa != 0)) return;
    swprintf(out, n, L"The game's own %ls%ls%ls can halve the frame rate, and this mod already does that job.",
        ssao ? L"SSAO" : L"", (ssao && msaa && aa) ? L" and " : L"", (msaa && aa) ? L"MSAA" : L"");
}

// ------------------------------------------------------------ window
// The window is drawn by the launcher itself (GDI+ shapes, GDI text) so it looks the same on every Windows version and scales with the display.
// One layout: a header with the two views, the view itself, and a footer with graphics quality and Play that never moves.
// Everything that can be clicked is an Item; mouse, keyboard and gamepad all work on that list.
// All coordinates are in logical units (960 x 620); S() turns them into pixels.

// GDI+ flat API (gdiplus.dll), declared here because its headers are C++ only.
typedef struct { UINT32 ver; void* cb; BOOL noThread, noCodecs; } GpStartupIn;
int WINAPI GdiplusStartup(ULONG_PTR*, const GpStartupIn*, void*);
int WINAPI GdipCreateFromHDC(HDC, void**); int WINAPI GdipDeleteGraphics(void*); int WINAPI GdipSetSmoothingMode(void*, int);
int WINAPI GdipCreateSolidFill(DWORD, void**); int WINAPI GdipDeleteBrush(void*);
int WINAPI GdipCreateLineBrushI(const POINT*, const POINT*, DWORD, DWORD, int, void**);
int WINAPI GdipCreatePath(int, void**); int WINAPI GdipDeletePath(void*); int WINAPI GdipClosePathFigure(void*);
int WINAPI GdipAddPathArcI(void*, int, int, int, int, float, float);
int WINAPI GdipFillPath(void*, void*, void*); int WINAPI GdipDrawPath(void*, void*, void*);
int WINAPI GdipCreatePen1(DWORD, float, int, void**); int WINAPI GdipDeletePen(void*);
int WINAPI GdipFillRectangleI(void*, void*, int, int, int, int);
int WINAPI GdipFillEllipseI(void*, void*, int, int, int, int);
int WINAPI GdipFillPolygonI(void*, void*, const POINT*, int, int);

#define WIN_W 960
#define WIN_H 620
#define HDR_H 56
#define FOOT_Y 500
#define SIDE_W 200

// Colours of the game's menus: orange words, yellow for the chosen one, gold edges on brown rock.
#define C_CARD    RGB(52, 26, 10)
#define C_HOVER   RGB(112, 62, 26)
#define C_TEXT    RGB(255, 248, 236)
#define C_MUTED   RGB(226, 198, 164)
#define C_DIM     RGB(156, 128, 100)
#define C_ORANGE  RGB(246, 146, 20)
#define C_YELLOW  RGB(255, 228, 28)
#define C_GOLD    RGB(214, 160, 56)
#define C_ACCENT  RGB(232, 124, 10)
#define C_ACCENT2 RGB(255, 160, 40)
#define C_ONACC   RGB(40, 18, 2)
#define C_GOOD    RGB(132, 224, 110)
#define C_WARN    RGB(255, 206, 60)
#define C_BAD     RGB(255, 112, 84)

enum { W_NAV = 1, W_SIDE, W_PRESET, W_PLAY, W_STOCK, W_CLASH, W_TOGGLE, W_SEG, W_SLIDER, W_BUTTON, W_DLGCOPY, W_DLGDONE, W_CLOSE };
enum { TG_AO, TG_GI, TG_ATM, TG_TESS, TG_TESSALL, TG_POST, TG_AA, TG_SHADOW, TG_DETAIL, TG_EMIT, TG_N };
enum { BT_RESET, BT_STEAM, BT_REPORT, BT_ADV };
enum { PG_EFFECTS, PG_LIGHT, PG_AIR, PG_PICTURE, PG_TOOLS, PG_N };

typedef struct { int type, arg, sub; RECT r; int on; } Item;   // r is logical; sub = segment number; on = 0 when greyed out
static Item g_it[96]; static int g_ni;
static HWND g_hw; static Settings g_s;
static int g_view, g_page, g_dialog;                 // view: 0 home, 1 settings
static int g_hover = -1, g_down = -1, g_drag = -1, g_focusVis, g_tracking;
static Item g_focus = { W_PLAY };                    // identity of the focused item (type, arg, sub), kept across layouts
static float g_slVal[64];                            // the exact value in the ini behind each slider position
static int g_slPos[64], g_detail, g_emit, g_presetSel = -1, g_overallLv, g_tagLv[TG_N], g_slLv[64];
static wchar_t g_status[400], g_clash[300], g_note[300];
static float g_scale = 1.0f;
static HFONT g_fBold, g_fText, g_fSmall;
static HBITMAP g_back[2];
static int g_ox, g_oy;   // where the layout sits in the window: centred when the window is larger than it
static const wchar_t* kLvName[4] = { L"", L"Low", L"Medium", L"High" };
static const wchar_t* kTotName[4] = { L"Low", L"Medium", L"High", L"Very high" };
static const wchar_t* kPageName[PG_N] = { L"Effects", L"Light & shadow", L"Fog & air", L"Picture", L"Tools" };
static const wchar_t* kPageSub[PG_N] = {
    L"Switch whole effects on or off.", L"How strong shadows and light are.", L"Haze, sun beams and the game's fog.",
    L"Colour, sharpness and smooth edges.", L"Steam, bug reports and resets. Press F10 in the game for live settings." };
static const wchar_t* kPresetNote[NPRESET] = {
    L"Close to the original look. For laptops and older graphics cards.",
    L"Recommended. Runs well on most graphics cards.",
    L"Adds bounce light and contact shadows. For fast graphics cards.",
    L"Everything on. For the fastest graphics cards." };
static const int kSlPage[NSL] = { PG_PICTURE, PG_PICTURE, PG_PICTURE, PG_LIGHT, PG_LIGHT, PG_LIGHT, PG_LIGHT, PG_LIGHT, PG_AIR, PG_AIR, PG_AIR, PG_AIR, PG_LIGHT, PG_PICTURE, PG_PICTURE };
static const struct { int tg; const wchar_t* label; const wchar_t* help; } kEffects[] = {
    { TG_ATM,     L"Fog and sun beams",                 L"Haze over far-away scenery, with sun beams." },
    { TG_AO,      L"Contact shading",                   L"Soft darkness under rocks, in corners and at Ty's feet." },
    { TG_GI,      L"Bounce light",                      L"Surfaces tint what is next to them. Turn off first if the game is slow." },
    { TG_EMIT,    L"Light from portals and fire (new)", L"Portals, fire and crystals light up what is around them." },
    { TG_TESS,    L"Surface detail",                    L"Gives cracks, wood grain and rope real depth." },
    { TG_TESSALL, L"Extra surface geometry",            L"Real geometry for the ground. Heavy, small difference." },
    { TG_POST,    L"Final picture pass",                L"Needed for colour, sharpening and edge smoothing." } };
static const struct { const wchar_t* label; const wchar_t* help; const wchar_t* button; } kTools[] = {
    { L"Reset sliders",       L"Sets every slider back to its default.",                        L"Reset" },
    { L"Start from Steam",    L"Make Steam's Play button start this version.",                  L"Show steps" },
    { L"Bug report folder",   L"Send the newest file with a screenshot. No names or folders in it.", L"Open folder" },
    { L"All settings (file)", L"Opens tyrender.ini in Notepad.",                                L"Edit file" } };
static const wchar_t* kShadowName[3] = { L"Original", L"Sharp", L"Very sharp" };
static const wchar_t* kAaName[4] = { L"Off", L"Fast", L"Best", L"Softest" };

static int Lvl(float ms) { return ms < 0.2f ? 0 : ms < 1.5f ? 1 : ms < 3.5f ? 2 : 3; }   // thresholds on the measured GPU frame-time cost
static int TotLvl(float ms) { return ms < 1.5f ? 0 : ms < 7.0f ? 1 : ms < 14.0f ? 2 : 3; }
static COLORREF LvColor(int lv) { return lv <= 0 ? C_MUTED : lv == 1 ? C_GOOD : lv == 2 ? C_WARN : C_BAD; }

static int GameRunning(void) { return FindWindowW(NULL, L"TY the Tasmanian Tiger") != NULL; }
static void LiveReload(void) {   // tell a running tyrender to re-read the ini
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lstyrender\\reload", g_dir);
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}
static void Redraw(void) { InvalidateRect(g_hw, NULL, FALSE); }

static void GameResolution(void) {
    wchar_t path[MAX_PATH]; GameSettingsPath(path); FILE* f = _wfopen(path, L"rb"); if (!f) return;
    char b[16384]; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
    int full = strstr(b, "Fullscreen = true") != NULL, w = 0, h = 0; const char* kw = full ? "FullscreenWidth" : "WindowWidth"; const char* kh = full ? "FullscreenHeight" : "WindowHeight";
    char* p = strstr(b, kw); if (p) sscanf(p + strlen(kw), " = %d", &w); p = strstr(b, kh); if (p) sscanf(p + strlen(kh), " = %d", &h);
    if (w > 200 && h > 200) { g_resW = w; g_resH = h; }
    g_pixScale = (float)g_resW * g_resH / (2560.0f * 1440.0f);
}

// ------------------------------------------------------------ settings <-> screen
static int SliderPos(int i, float v) { int pos = (int)((v - g_sl[i].mn) / (g_sl[i].mx - g_sl[i].mn) * 100.0f + 0.5f); return pos < 0 ? 0 : pos > 100 ? 100 : pos; }
// The exact ini value while the slider still stands where it was loaded (1.00 must not show as 0.99), else the position's value.
static float SliderValue(int i) { return SliderPos(i, g_slVal[i]) == g_slPos[i] ? g_slVal[i] : g_sl[i].mn + (g_sl[i].mx - g_sl[i].mn) * g_slPos[i] / 100.0f; }
static void SliderToIni(int i) {
    if (SliderPos(i, Rf(g_sl[i].sec, g_sl[i].key, g_sl[i].def)) == g_slPos[i]) return;   // not moved: keep the exact value (0.70 must not turn into 0.69)
    Wf(g_sl[i].sec, g_sl[i].key, SliderValue(i));
}
static void SlidersFromIni(void) { for (int i = 0; i < NSL; i++) g_slPos[i] = SliderPos(i, g_slVal[i] = Rf(g_sl[i].sec, g_sl[i].key, g_sl[i].def)); }
static int* TgValue(int tg) {
    switch (tg) { case TG_AO: return &g_s.ao; case TG_GI: return &g_s.gi; case TG_ATM: return &g_s.atmos; case TG_TESS: return &g_s.tess;
        case TG_TESSALL: return &g_s.tessAll; case TG_POST: return &g_s.post; case TG_EMIT: return &g_emit; default: return &g_detail; }
}
static int SegValue(int tg) { return tg == TG_AA ? g_s.aa : g_s.shScale == 4 ? 2 : g_s.shScale == 2 ? 1 : 0; }
static int SliderLive(int i) {   // a slider is greyed out while the effect it needs is off
    static const int kDep[NSL] = { 5, 5, 5, 1, 1, 0, 0, 2, 0, 0, 3, 3, 0, 4, 5 };   // 1 AO, 2 GI, 3 fog, 4 surface detail, 5 post; 0 = always live
    int on[6] = { 1, g_s.ao, g_s.gi, g_s.atmos, g_s.tess, g_s.post };
    return on[kDep[i]] != 0;
}
static int MatchPreset(void) {
    for (int p = 0; p < NPRESET; p++) { const Settings* k = &kPresetVals[p];
        if (g_s.ao == k->ao && g_s.aoSlices == k->aoSlices && g_s.aoSteps == k->aoSteps && g_s.atmos == k->atmos && g_s.atmosSteps == k->atmosSteps && g_s.tess == k->tess &&
            g_s.tessAll == k->tessAll && g_s.tessLevel == k->tessLevel && g_s.post == k->post && g_s.aa == k->aa && g_s.shScale == k->shScale && g_s.shTaps == k->shTaps &&
            g_s.gi == k->gi && g_s.giRays == k->giRays && g_s.contact == k->contact) return p; }
    return -1;
}
static void RefreshCosts(void) {
    g_s.contact = Rf(L"atmos", L"ContactShadows", 0.0f) > 0.0f;   // follows the Contact shadows slider
    g_costTotal = CostEstimate(&g_s, g_cost);
    // what each option WOULD cost if it were on (so the label is useful before switching it on)
    Settings t = g_s; float c[C_N]; t.ao = t.gi = t.atmos = t.tess = t.post = 1; t.contact = 0; t.tessAll = 0; CostEstimate(&t, c);
    g_tagLv[TG_AO] = Lvl(c[C_AO]); g_tagLv[TG_GI] = Lvl(c[C_GI]); g_tagLv[TG_ATM] = Lvl(c[C_ATM]); g_tagLv[TG_TESS] = Lvl(c[C_TESS]); g_tagLv[TG_POST] = Lvl(0.3f * g_pixScale);
    g_tagLv[TG_SHADOW] = Lvl(c[C_SHADOW]); g_tagLv[TG_AA] = Lvl(g_s.aa == 0 ? 0.0f : g_s.aa == 1 ? 0.5f * g_pixScale : 0.8f * g_pixScale); g_tagLv[TG_DETAIL] = 1; g_tagLv[TG_EMIT] = 1;   // portal light: 0.1 to 0.35 ms measured at 2560x1440 (RX 7600 XT)
    t.tessAll = 1; CostEstimate(&t, c); g_tagLv[TG_TESSALL] = Lvl(c[C_TESS]);
    for (int i = 0; i < NSL; i++) g_slLv[i] = 0;
    g_slLv[SL_CONTACT] = g_slPos[SL_CONTACT] > 0 ? Lvl(1.6f * g_pixScale) : 0;
    g_overallLv = TotLvl(g_costTotal);
    int mp = MatchPreset(); g_presetSel = mp;
    if (GetFileAttributesW(g_ini) != INVALID_FILE_ATTRIBUTES) WritePrivateProfileStringW(L"shots", L"Preset", mp >= 0 ? kPresets[mp] : L"Custom", g_ini);   // names the A/B screenshots (abshot.inl)
}
static void LoadAll(void) { LoadSettings(&g_s); SlidersFromIni(); g_emit = R(L"emit", L"Enable", 0); RefreshCosts(); }
static void SaveAll(void) { RefreshCosts(); SaveSettings(&g_s); for (int i = 0; i < NSL; i++) SliderToIni(i); if (GameRunning()) LiveReload(); }
static void ApplyPreset(int p) {
    g_s = kPresetVals[p];
    Wf(L"atmos", L"ContactShadows", g_s.contact ? 0.35f : 0.0f); Wf(L"atmos", L"Intensity", kPresetHaze[p]); Wf(L"atmos", L"Desaturation", p == 0 ? 0.8f : 0.3f);
    Wf(L"atmos", L"HazeLift", p == 0 ? 0.35f : 0.15f); Wf(L"post", L"Brightness", kPresetGrade[p][0]); Wf(L"post", L"Saturation", kPresetGrade[p][1]);
    SlidersFromIni(); SaveAll();
}
// Status line and the warning about the game's own SSAO/MSAA. A note (result of the last button press) wins until the next tick.
static void UpdateStatus(const wchar_t* note) {
    wchar_t clash[300], m[400];
    GameClashText(clash, 300);   // re-read every timer tick, so a change in the game's settings.ini shows up within 2 s
    int running = GameRunning();
    if (running || note) clash[0] = 0;   // a running game writes its settings.ini back when it closes
    if (note) swprintf(m, 400, L"%ls", note); else swprintf(m, 400, L"%ls", running ? L"Game running. Changes apply live." : L"");
    if (wcscmp(m, g_status) || wcscmp(clash, g_clash)) { wcscpy(g_status, m); wcscpy(g_clash, clash); Redraw(); }
}

// ------------------------------------------------------------ layout
static void Add(int type, int arg, int sub, int x, int y, int w, int h, int on) {
    if (g_ni >= 96) return;
    Item* i = &g_it[g_ni++]; i->type = type; i->arg = arg; i->sub = sub; SetRect(&i->r, x, y, x + w, y + h); i->on = on;
}
static int RowY(int row) { return 134 + row * 45; }
#define ROW_X (SIDE_W + 28)
#define ROW_R (WIN_W - 28)
static int PageSlider(int page, int n) { for (int i = 0; i < NSL; i++) if (kSlPage[i] == page && n-- == 0) return i; return -1; }
static int ClashY(void) { return g_view ? 450 : 436; }
static void Layout(void) {
    g_ni = 0;
    Add(W_CLOSE, 0, 0, WIN_W - 44, (HDR_H - 32) / 2, 32, 32, 1);   // our own: a full-screen window (Proton, game mode) has no title bar
    if (g_dialog) { Add(W_DLGCOPY, 0, 0, 508, 394, 140, 38, 1); Add(W_DLGDONE, 0, 0, 660, 394, 100, 38, 1); return; }
    Add(W_NAV, 0, 0, 268, 0, 92, HDR_H, 1); Add(W_NAV, 1, 0, 360, 0, 104, HDR_H, 1);
    if (g_view == 1) {
        for (int p = 0; p < PG_N; p++) Add(W_SIDE, p, 0, 12, 76 + p * 44, SIDE_W - 24, 40, 1);
        if (g_page == PG_EFFECTS) for (int k = 0; k < 7; k++) Add(W_TOGGLE, kEffects[k].tg, 0, ROW_R - 46, RowY(k) + 9, 46, 24, 1);
        if (g_page == PG_LIGHT) for (int s = 0; s < 3; s++) Add(W_SEG, TG_SHADOW, s, ROW_R - 312 + s * 104, RowY(0) + 7, 104, 30, 1);
        if (g_page == PG_PICTURE) for (int s = 0; s < 4; s++) Add(W_SEG, TG_AA, s, ROW_R - 312 + s * 78, RowY(0) + 7, 78, 30, 1);
        if (g_page != PG_EFFECTS && g_page != PG_TOOLS) {
            int first = g_page == PG_AIR ? 0 : 1, i;
            for (int n = 0; (i = PageSlider(g_page, n)) >= 0; n++) Add(W_SLIDER, i, 0, ROW_R - 242, RowY(n + first) + 7, 190, 30, SliderLive(i));
        }
        if (g_page == PG_TOOLS) {
            Add(W_TOGGLE, TG_DETAIL, 0, ROW_R - 46, RowY(0) + 9, 46, 24, 1);
            for (int k = 0; k < 4; k++) Add(W_BUTTON, k, 0, ROW_R - 130, RowY(k + 1) + 6, 130, 32, 1);
        }
    }
    if (g_clash[0]) Add(W_CLASH, 0, 0, ROW_R - 142, ClashY() + 7, 130, 30, 1);
    for (int p = 0; p < NPRESET; p++) Add(W_PRESET, p, 0, 32 + p * 108, FOOT_Y + 38, 108, 40, 1);
    Add(W_PLAY, 0, 0, WIN_W - 28 - 232, FOOT_Y + 22, 232, 58, 1);
    Add(W_STOCK, 0, 0, WIN_W - 28 - 232, FOOT_Y + 86, 232, 24, 1);
}
static int SameItem(const Item* a, const Item* b) { return a->type == b->type && a->arg == b->arg && a->sub == b->sub; }
static int FocusIndex(void) { for (int i = 0; i < g_ni; i++) if (SameItem(&g_it[i], &g_focus)) return i; return -1; }

// ------------------------------------------------------------ drawing
static int S(int v) { return (int)(v * g_scale + (v < 0 ? -0.5f : 0.5f)); }
static DWORD Argb(COLORREF c, int a) { return ((DWORD)a << 24) | (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c); }
static void* RoundPath(int x, int y, int w, int h, int rad) {
    void* p; GdipCreatePath(0, &p); int d = rad * 2; if (d > h) d = h; if (d > w) d = w; if (d < 1) d = 1;
    GdipAddPathArcI(p, x, y, d, d, 180, 90); GdipAddPathArcI(p, x + w - d, y, d, d, 270, 90);
    GdipAddPathArcI(p, x + w - d, y + h - d, d, d, 0, 90); GdipAddPathArcI(p, x, y + h - d, d, d, 90, 90);
    GdipClosePathFigure(p); return p;
}
#include "launcher_art.inc"
#include "launcher_font.inc"
#include "launcher_logo.inc"
static void Box(HDC dc, int x, int y, int w, int h, int rad, COLORREF fill, int alpha) {
    void *g, *b, *p; GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, 4); GdipCreateSolidFill(Argb(fill, alpha), &b);
    if (rad) { p = RoundPath(S(x), S(y), S(w), S(h), S(rad)); GdipFillPath(g, b, p); GdipDeletePath(p); }
    else GdipFillRectangleI(g, b, S(x), S(y), S(x + w) - S(x), S(y + h) - S(y));
    GdipDeleteBrush(b); GdipDeleteGraphics(g);
}
static void Ring(HDC dc, int x, int y, int w, int h, int rad, COLORREF col, int width) {
    void *g, *pen, *p; GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, 4); GdipCreatePen1(Argb(col, 255), width * g_scale, 2, &pen);
    p = RoundPath(S(x), S(y), S(w), S(h), S(rad)); GdipDrawPath(g, pen, p); GdipDeletePath(p); GdipDeletePen(pen); GdipDeleteGraphics(g);
}
static void Dot(HDC dc, int cx, int cy, int r, COLORREF col, int alpha) {
    void *g, *b; GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, 4); GdipCreateSolidFill(Argb(col, alpha), &b);
    GdipFillEllipseI(g, b, S(cx - r), S(cy - r), S(2 * r), S(2 * r)); GdipDeleteBrush(b); GdipDeleteGraphics(g);
}
static void Text(HDC dc, const wchar_t* t, HFONT f, COLORREF col, int x, int y, int w, int h, UINT fmt) {
    RECT r = { S(x), S(y), S(x + w), S(y + h) };
    SelectObject(dc, f); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, col); DrawTextW(dc, t, -1, &r, fmt | DT_NOPREFIX);
}
static int TextW(HDC dc, const wchar_t* t, HFONT f) { SIZE sz; SelectObject(dc, f); GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz); return (int)(sz.cx / g_scale + 0.5f); }
#define LINE1 (DT_SINGLELINE | DT_VCENTER)

// The game's menu highlight: a boomerang lying under the chosen word, its other arm hanging down to the left. size = its width.
static void Boomerang(HDC dc, int x, int cy, int size) { Picture(dc, A_RANG, x - size * 14 / 100, cy - size * 16 / 100, size, size); }

static int Hot(int i) { return g_hover == i && g_it[i].on; }
static int Find(int type, int arg, int sub) { for (int i = 0; i < g_ni; i++) if (g_it[i].type == type && g_it[i].arg == arg && g_it[i].sub == sub) return i; return -1; }
static void Button(HDC dc, int i, const wchar_t* label, int primary) {
    Item* it = &g_it[i]; int x = it->r.left, y = it->r.top, w = it->r.right - x, h = it->r.bottom - y;
    Box(dc, x, y, w, h, 10, primary ? (Hot(i) ? C_ACCENT2 : C_ACCENT) : (Hot(i) ? C_HOVER : C_CARD), 255);
    Ring(dc, x, y, w, h, 10, C_GOLD, 1);
    GameText(dc, label, 14, C_TEXT, x, y, w, h, 1, 1);
}
static void CostLabel(HDC dc, int lv, int on, int right, int y) {
    if (lv <= 0) return;
    wchar_t m[40]; swprintf(m, 40, L"%ls cost", kLvName[lv]); int w = TextW(dc, m, g_fSmall);
    Dot(dc, right - w - 10, y + 22, 4, on ? LvColor(lv) : C_DIM, 255);
    Text(dc, m, g_fSmall, on ? C_MUTED : C_DIM, right - w - 1, y, w + 2, 44, LINE1);
}
static void Row(HDC dc, int row, const wchar_t* label, const wchar_t* help, int on, int helpW) {
    int y = RowY(row);
    Box(dc, ROW_X, y + 44, ROW_R - ROW_X, 1, 0, C_GOLD, 45);
    Text(dc, label, g_fBold, on ? C_TEXT : C_DIM, ROW_X, y + 3, helpW, 20, LINE1);
    Text(dc, help, g_fSmall, on ? C_MUTED : C_DIM, ROW_X, y + 23, helpW, 18, LINE1 | DT_END_ELLIPSIS);
}
static void Segments(HDC dc, int tg, const wchar_t* const* names, int n) {
    int i0 = Find(W_SEG, tg, 0); if (i0 < 0) return;
    RECT r = g_it[i0].r; int w = r.right - r.left, h = r.bottom - r.top, sel = SegValue(tg);
    Box(dc, r.left - 3, r.top - 3, w * n + 6, h + 6, 10, C_CARD, 255); Ring(dc, r.left - 3, r.top - 3, w * n + 6, h + 6, 10, C_GOLD, 1);
    for (int s = 0; s < n; s++) {
        int i = i0 + s, x = r.left + s * w;
        if (s == sel) Box(dc, x, r.top, w, h, 8, C_ACCENT, 255); else if (Hot(i)) Box(dc, x, r.top, w, h, 8, C_HOVER, 255);
        Text(dc, names[s], s == sel ? g_fBold : g_fText, s == sel ? C_ONACC : C_TEXT, x, r.top, w, h, LINE1 | DT_CENTER);
    }
}
static void DrawToggle(HDC dc, int i, int val) {
    RECT r = g_it[i].r;
    Box(dc, r.left, r.top, 46, 24, 12, val ? (Hot(i) ? C_ACCENT2 : C_ACCENT) : (Hot(i) ? C_HOVER : C_CARD), 255);
    Ring(dc, r.left, r.top, 46, 24, 12, val ? C_YELLOW : C_GOLD, 1);
    Dot(dc, val ? r.left + 34 : r.left + 12, r.top + 12, 8, val ? C_YELLOW : C_MUTED, 255);
}
static void DrawSettings(HDC dc) {
    int sel = Find(W_SIDE, g_page, 0); if (sel >= 0) Boomerang(dc, 14, (g_it[sel].r.top + g_it[sel].r.bottom) / 2, 196);
    for (int p = 0; p < PG_N; p++) {
        int i = Find(W_SIDE, p, 0); if (i < 0) continue;
        RECT r = g_it[i].r;
        GameText(dc, kPageName[p], 17, p == g_page ? C_YELLOW : Hot(i) ? C_TEXT : C_ORANGE, r.left + 20, r.top, 180, 40, 0, 1);
    }
    GameText(dc, kPageName[g_page], 27, C_TEXT, ROW_X, 68, 500, 36, 0, 1);
    Text(dc, kPageSub[g_page], g_fText, C_MUTED, ROW_X, 104, ROW_R - ROW_X, 22, LINE1);
    if (g_page == PG_EFFECTS) for (int k = 0; k < 7; k++) {
        int tg = kEffects[k].tg, i = Find(W_TOGGLE, tg, 0);
        Row(dc, k, kEffects[k].label, kEffects[k].help, 1, 500);
        CostLabel(dc, g_tagLv[tg], 1, ROW_R - 66, RowY(k));
        if (i >= 0) DrawToggle(dc, i, *TgValue(tg));
    }
    if (g_page == PG_LIGHT) {
        Row(dc, 0, L"Shadow sharpness", L"Changes after the game restarts.", 1, 280);
        CostLabel(dc, g_tagLv[TG_SHADOW], 1, ROW_R - 330, RowY(0));
        Segments(dc, TG_SHADOW, kShadowName, 3);
    }
    if (g_page == PG_PICTURE) {
        Row(dc, 0, L"Edge smoothing", L"Removes jagged edges.", g_s.post, 280);
        CostLabel(dc, g_tagLv[TG_AA], g_s.post, ROW_R - 330, RowY(0));
        Segments(dc, TG_AA, kAaName, 4);
    }
    if (g_page != PG_EFFECTS && g_page != PG_TOOLS) {
        int first = g_page == PG_AIR ? 0 : 1, i;
        for (int n = 0; (i = PageSlider(g_page, n)) >= 0; n++) {
            int it = Find(W_SLIDER, i, 0), live = SliderLive(i); if (it < 0) continue;
            RECT r = g_it[it].r; int cy = (r.top + r.bottom) / 2, x0 = r.left + 9, len = r.right - r.left - 18, kx = x0 + len * g_slPos[i] / 100;
            Row(dc, n + first, g_sl[i].label, g_sl[i].tip, live, r.left - ROW_X - (g_slLv[i] ? 100 : 12));
            CostLabel(dc, g_slLv[i], live, r.left - 14, RowY(n + first));
            Box(dc, x0, cy - 4, len, 8, 4, C_HOVER, 255);
            if (kx > x0) Box(dc, x0, cy - 4, kx - x0, 8, 4, live ? C_ACCENT : C_DIM, 255);
            Dot(dc, kx, cy, (Hot(it) || g_drag == it) && live ? 11 : 9, live ? C_GOLD : C_DIM, 255);
            Dot(dc, kx, cy, (Hot(it) || g_drag == it) && live ? 8 : 6, live ? C_YELLOW : C_DIM, 255);
            wchar_t v[32]; swprintf(v, 32, L"%.2f", SliderValue(i));
            Text(dc, v, g_fText, live ? C_TEXT : C_DIM, ROW_R - 46, r.top, 46, r.bottom - r.top, LINE1 | DT_RIGHT);
        }
    }
    if (g_page == PG_TOOLS) {
        int i = Find(W_TOGGLE, TG_DETAIL, 0);
        Row(dc, 0, L"Highest game detail", L"Props, grass and reflections in the game's own settings. Backed up first.", 1, 520);
        CostLabel(dc, g_tagLv[TG_DETAIL], 1, ROW_R - 66, RowY(0));
        if (i >= 0) DrawToggle(dc, i, g_detail);
        for (int k = 0; k < 4; k++) { Row(dc, k + 1, kTools[k].label, kTools[k].help, 1, 540); if ((i = Find(W_BUTTON, k, 0)) >= 0) Button(dc, i, kTools[k].button, 0); }
    }
}
// Home, like the game's title screen: the title over the sky on the left, Ty on the right (both part of the background art).
static void DrawHome(HDC dc) {
    if (g_art[A_TITLE].img) Picture(dc, A_TITLE, 94, 66, 352, 352 * LOGO_H / LOGO_W);
    else {   // without the game's logo model: the name in the menu font
        Picture(dc, A_RANG, 118, 58, 300, 300);
        GameText(dc, L"TY", 118, C_ORANGE, 40, 112, 450, 150, 1, 2);
        if (g_art[A_LOGO].img) Picture(dc, A_LOGO, 88, 240, 356, 356 * g_art[A_LOGO].h / g_art[A_LOGO].w);
        else GameText(dc, L"the Tasmanian Tiger", 26, C_TEXT, 40, 250, 450, 40, 1, 1);
    }
    GameText(dc, L"HD Renderer", 36, C_YELLOW, 40, 388, 450, 50, 1, 2);
}
static void DrawFooter(HDC dc) {
    wchar_t cost[80]; swprintf(cost, 80, L"%ls", g_note);
    GameText(dc, L"Graphics quality", 15, C_TEXT, 32, FOOT_Y + 12, 200, 20, 0, 1);
    Dot(dc, 470 - TextW(dc, cost, g_fSmall), FOOT_Y + 23, 4, g_overallLv == 0 ? C_GOOD : g_overallLv == 1 ? C_WARN : C_BAD, 255);
    Text(dc, cost, g_fSmall, C_MUTED, 184, FOOT_Y + 13, 296, 20, LINE1 | DT_RIGHT);
    for (int p = 0; p < NPRESET; p++) {
        int i = Find(W_PRESET, p, 0); if (i < 0) continue;
        RECT r = g_it[i].r;
        if (p == g_presetSel || Hot(i)) {   // the chosen quality sits on a wooden plate
            Box(dc, r.left + 4, r.top + 2, 100, 36, 18, p == g_presetSel ? C_ACCENT : C_HOVER, 255);
            if (p == g_presetSel) Ring(dc, r.left + 4, r.top + 2, 100, 36, 18, C_GOLD, 2);
        }
        GameText(dc, kPresets[p], 17, p == g_presetSel ? C_YELLOW : Hot(i) ? C_TEXT : C_ORANGE, r.left, r.top, 108, 40, 1, 1);
    }
    Text(dc, g_presetSel >= 0 ? kPresetNote[g_presetSel] : L"Custom settings. Pick a quality to start over.", g_fSmall, C_MUTED, 32, FOOT_Y + 92, 440, 20, LINE1);
    if (g_status[0]) Text(dc, g_status, g_fSmall, C_TEXT, 490, FOOT_Y + 36, 184, 48, DT_WORDBREAK | DT_RIGHT);
    int i = Find(W_PLAY, 0, 0);
    if (i >= 0) { RECT r = g_it[i].r; int big = Hot(i) ? 2 : 0, x = r.left - big, y = r.top - big, w = r.right - r.left + 2 * big, h = r.bottom - r.top + 2 * big;
        Box(dc, x, y + 3, w, h, h / 2, RGB(20, 9, 2), 140);
        Box(dc, x, y, w, h, h / 2, Hot(i) ? C_ACCENT2 : C_ACCENT, 255);
        Ring(dc, x, y, w, h, h / 2, C_GOLD, 3);
        GameText(dc, L"Play", 40, Hot(i) ? C_TEXT : C_YELLOW, x, y - 1, w, h, 1, 2); }
    i = Find(W_STOCK, 0, 0);
    if (i >= 0) { RECT r = g_it[i].r; GameText(dc, L"Play the original game", 14, Hot(i) ? C_TEXT : C_ORANGE, r.left, r.top, r.right - r.left, r.bottom - r.top, 1, 1); }
}
#define STEAM_LINE(o) swprintf(o, MAX_PATH + 64, L"\"%lsTYLauncher.exe\" --play %%command%%", g_dir)
static int g_gpUsed;   // the last input was from a pad, so the header shows its buttons
static void Paint(HDC dc) {
    swprintf(g_note, 300, L"Performance cost: %ls", kTotName[g_overallLv]);
    int dlg = g_dialog; g_dialog = 0; Layout();   // the page under a dialog is drawn with its own items
    HDC m = CreateCompatibleDC(dc); HGDIOBJ old = SelectObject(m, g_back[g_view]);
    BitBlt(dc, 0, 0, S(WIN_W), S(WIN_H), m, 0, 0, SRCCOPY); SelectObject(m, old); DeleteDC(m);
    DrawFooter(dc);   // first: the boomerang behind Play reaches up and must stay under the page
    if (g_view == 0) DrawHome(dc); else DrawSettings(dc);
    // header
    GameText(dc, L"TY", 24, C_ORANGE, 28, 0, 46, HDR_H, 0, 1);
    GameText(dc, L"HD Renderer", 16, C_TEXT, 78, 1, 176, HDR_H, 0, 1);
    for (int v = 0; v < 2; v++) {
        int i = Find(W_NAV, v, 0); if (i < 0) continue;
        RECT r = g_it[i].r; int sel = v == g_view;
        GameText(dc, v ? L"Settings" : L"Home", 19, sel ? C_YELLOW : Hot(i) ? C_TEXT : C_ORANGE, r.left, 0, r.right - r.left, HDR_H, 1, 1);
        if (sel) Box(dc, r.left + 16, HDR_H - 12, r.right - r.left - 32, 3, 1, C_YELLOW, 255);
    }
    Text(dc, g_gpUsed ? L"A Select   \x00B7   B Back   \x00B7   LB / RB Pages   \x00B7   Start Play" : TY_VERSION L"  \x00B7  build " TY_BUILD_ID, g_fSmall, C_MUTED, WIN_W - 476, 0, 420, HDR_H, LINE1 | DT_RIGHT);
    if (g_clash[0]) {
        int y = ClashY(), x = g_view ? ROW_X : 32, w = ROW_R - x, i = Find(W_CLASH, 0, 0);
        Box(dc, x, y, w, 44, 10, RGB(46, 22, 6), 240); Ring(dc, x, y, w, 44, 10, C_GOLD, 2);
        int two = TextW(dc, g_clash, g_fSmall) > w - 170;
        Text(dc, g_clash, g_fSmall, RGB(255, 225, 160), x + 14, y + (two ? 6 : 0), w - 166, two ? 36 : 44, two ? DT_WORDBREAK : LINE1);
        if (i >= 0) Button(dc, i, L"Turn them off", 1);
    }
    if (dlg) {
        g_dialog = 1;
        Box(dc, 0, 0, WIN_W, WIN_H, 0, RGB(10, 4, 0), 180);
        Layout();
        Box(dc, 180, 160, 600, 296, 16, RGB(78, 40, 16), 255); Ring(dc, 180, 160, 600, 296, 16, C_GOLD, 3);
        GameText(dc, L"Start from Steam", 26, C_TEXT, 208, 176, 500, 40, 0, 1);
        Text(dc, L"1.  In Steam, right-click TY the Tasmanian Tiger and choose Properties.\n2.  Paste the line below into Launch options. It is already copied.\n3.  Press Play in Steam. Leave out --play to see this window first, for example with a controller.", g_fText, C_TEXT, 208, 222, 550, 84, DT_WORDBREAK);
        wchar_t opt[MAX_PATH + 64]; STEAM_LINE(opt);
        Box(dc, 208, 308, 544, 62, 8, RGB(30, 14, 4), 255);
        Text(dc, opt, g_fSmall, C_YELLOW, 222, 316, 516, 48, DT_WORDBREAK | DT_EDITCONTROL);
        Button(dc, Find(W_DLGCOPY, 0, 0), L"Copy again", 0); Button(dc, Find(W_DLGDONE, 0, 0), L"Done", 1);
    }
    { int i = Find(W_CLOSE, 0, 0);   // close: above the dialog's shade, so it works there too
      if (i >= 0) { RECT r = g_it[i].r; int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        Box(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 8, Hot(i) ? RGB(190, 52, 24) : C_CARD, 255);
        Ring(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 8, C_GOLD, 1);
        void* g = Canvas(dc); void* pen; GdipCreatePen1(Argb(C_TEXT, 255), 2.5f * g_scale, 2, &pen);
        for (int d = -1; d <= 1; d += 2) { POINT p[2] = { { S(cx - 6), S(cy - 6 * d) }, { S(cx + 6), S(cy + 6 * d) } }; GdipDrawLinesI(g, pen, p, 2); }
        GdipDeletePen(pen); GdipDeleteGraphics(g); } }
    int f = FocusIndex();
    if (g_focusVis && f >= 0) { RECT r = g_it[f].r; int in = g_it[f].type == W_NAV ? 8 : -4; Ring(dc, r.left + in, r.top + in, r.right - r.left - 2 * in, r.bottom - r.top - 2 * in, 10, RGB(255, 255, 255), 2); }
}

// ------------------------------------------------------------ actions
static int EnsurePatched(void) {
    wchar_t in[MAX_PATH], out[MAX_PATH], err[300] = L""; swprintf(in, MAX_PATH, L"%lsTY.exe", g_dir); swprintf(out, MAX_PATH, L"%lsTY_tyrender.exe", g_dir);
    if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) return 1;
    if (PatchExe(in, out, err, 300)) return 1;
    MessageBoxW(g_hw, err, L"TYLauncher - could not create TY_tyrender.exe (will try DLL injection)", MB_ICONWARNING); return 0;
}
static void CopySteamLine(void) {
    wchar_t opt[MAX_PATH + 64]; STEAM_LINE(opt);
    if (!OpenClipboard(g_hw)) return;
    EmptyClipboard(); size_t n = (wcslen(opt) + 1) * sizeof(wchar_t); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n); memcpy(GlobalLock(g), opt, n); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); CloseClipboard();
}
static void SliderMoved(int s) { SliderToIni(s); RefreshCosts(); if (GameRunning()) LiveReload(); Redraw(); }
static void SliderStep(int s, int d) { int p = g_slPos[s] + d; p = p < 0 ? 0 : p > 100 ? 100 : p; if (p != g_slPos[s]) { g_slPos[s] = p; SliderMoved(s); } }
static void SetView(int view, int page) { g_view = view; g_page = page; g_hover = -1; Layout(); Redraw(); }
static void CloseDialog(void) { g_dialog = 0; g_hover = -1; g_focus.type = W_BUTTON; g_focus.arg = BT_STEAM; g_focus.sub = 0; Layout(); Redraw(); }
static void PlayGame(int inject) {   // Play and Play original: one game at a time, however fast the button is pressed
    static DWORD last;
    if (GameRunning() || (last && GetTickCount() - last < 8000)) { UpdateStatus(L"The game is already running."); return; }
    SaveAll(); if (inject) EnsurePatched(); StartGame(inject); last = GetTickCount();
    if (inject) UpdateStatus(L"Started. Changes here apply live.");
}
static void Activate(int i) {
    Item it = g_it[i]; if (!it.on) return;
    switch (it.type) {
    case W_NAV: SetView(it.arg, g_page); return;
    case W_SIDE: SetView(1, it.arg); return;
    case W_PRESET: ApplyPreset(it.arg); break;
    case W_PLAY: PlayGame(1); break;
    case W_STOCK: PlayGame(0); break;
    case W_CLASH: { int ok = GameClashFix(); UpdateStatus(ok ? L"Turned off. It applies the next time the game starts." : L"Could not change the game's settings.ini."); break; }
    case W_TOGGLE: {
        int* v = TgValue(it.arg); *v = !*v;
        if (it.arg == TG_DETAIL) SetGameDetail(g_detail);
        else if (it.arg == TG_EMIT) { W(L"emit", L"Enable", g_emit); if (GameRunning()) LiveReload(); }
        else SaveAll();
        break; }
    case W_SEG: if (it.arg == TG_AA) g_s.aa = it.sub; else g_s.shScale = it.sub == 2 ? 4 : it.sub == 1 ? 2 : 1; SaveAll(); break;
    case W_BUTTON:
        if (it.arg == BT_RESET) { for (int k = 0; k < NSL; k++) Wf(g_sl[k].sec, g_sl[k].key, g_sl[k].def); SlidersFromIni(); RefreshCosts(); if (GameRunning()) LiveReload(); UpdateStatus(L"Sliders are back to their defaults."); }
        else if (it.arg == BT_STEAM) { EnsurePatched(); CopySteamLine(); g_dialog = 1; g_hover = -1; g_focus.type = W_DLGDONE; g_focus.arg = g_focus.sub = 0; }
        else if (it.arg == BT_REPORT) { wchar_t d[MAX_PATH]; swprintf(d, MAX_PATH, L"%lstyrender\\logs", g_dir); CreateDirectoryW(d, NULL); ShellExecuteW(g_hw, L"open", d, NULL, NULL, SW_SHOWNORMAL); UpdateStatus(L"Send the newest TYHD_report file with a screenshot."); }
        else { SaveAll(); ShellExecuteW(g_hw, L"open", L"notepad.exe", g_ini, NULL, SW_SHOWNORMAL); }
        break;
    case W_DLGCOPY: CopySteamLine(); break;
    case W_DLGDONE: CloseDialog(); return;
    case W_CLOSE: PostMessageW(g_hw, WM_CLOSE, 0, 0); return;   // settings are already saved
    }
    Layout(); Redraw();
}

// ------------------------------------------------------------ keyboard and gamepad
enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_N };
static void FocusOn(int i) { g_focus = g_it[i]; g_focusVis = 1; Redraw(); }
static int CurrentFocus(void) {   // the focused item; with none on this screen, the first press only picks a starting point
    Layout(); int f = FocusIndex(); if (f >= 0 && g_focusVis) return f;
    if (f < 0) f = Find(g_dialog ? W_DLGDONE : W_PLAY, 0, 0);
    if (f >= 0) FocusOn(f);
    return -1;
}
static void Move(int dir) {
    int f = CurrentFocus(); if (f < 0) return;
    Item* a = &g_it[f];
    if (a->type == W_SLIDER && (dir == DIR_LEFT || dir == DIR_RIGHT)) { SliderStep(a->arg, dir == DIR_LEFT ? -2 : 2); return; }
    int ax = (a->r.left + a->r.right) / 2, ay = (a->r.top + a->r.bottom) / 2, best = -1; long score = 0x7fffffffL;
    for (int i = 0; i < g_ni; i++) {
        if (i == f || !g_it[i].on) continue;
        int dx = (g_it[i].r.left + g_it[i].r.right) / 2 - ax, dy = (g_it[i].r.top + g_it[i].r.bottom) / 2 - ay, p, s;   // p = distance in the wanted direction, s = sideways
        switch (dir) { case DIR_UP: p = -dy; s = abs(dx); break; case DIR_DOWN: p = dy; s = abs(dx); break; case DIR_LEFT: p = -dx; s = abs(dy); break; default: p = dx; s = abs(dy); break; }
        if (p <= 0 || ((dir == DIR_LEFT || dir == DIR_RIGHT) && s > p)) continue;
        long sc = p + 2L * s; if (sc < score) { score = sc; best = i; }
    }
    if (best >= 0) FocusOn(best);
}
static void Step(int d) {   // Tab / Shift+Tab
    int f = CurrentFocus(); if (f < 0) return;
    for (int k = 0; k < g_ni; k++) { f = (f + d + g_ni) % g_ni; if (g_it[f].on) break; }
    FocusOn(f);
}
static void NextPage(int d) {   // LB/RB, Ctrl+Tab, PageUp/PageDown
    if (g_dialog) return;
    if (!g_view) { SetView(1, g_page); } else SetView(1, (g_page + d + PG_N) % PG_N);
    g_focus.type = W_SIDE; g_focus.arg = g_page; g_focus.sub = 0; g_focusVis = 1;
    for (int i = 0; i < g_ni; i++) { int t = g_it[i].type;   // start on the page's first control, ready to change it
        if (g_it[i].on && (t == W_TOGGLE || t == W_SEG || t == W_SLIDER || t == W_BUTTON)) { g_focus = g_it[i]; break; } }
    Redraw();
}
static void Back(void) {
    if (g_dialog) CloseDialog();
    else if (g_view) { SetView(0, g_page); g_focus.type = W_PLAY; g_focus.arg = g_focus.sub = 0; Redraw(); }
}
static void Accept(void) { int f = CurrentFocus(); if (f >= 0) Activate(f); }
// XInput is loaded at run time, so the build needs no extra library. Steam Input presents its pads as XInput.
typedef struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } GpPad;
typedef struct { DWORD dwPacketNumber; GpPad Gamepad; } GpState;
typedef DWORD (WINAPI* GpGetStateFn)(DWORD, GpState*);
static GpGetStateFn g_gpGet;
static int g_gpTried, g_gpDirOn[DIR_N], g_gpRep[DIR_N]; static WORD g_gpLast;
// Called every 30 ms by the timer. Pad input is ignored while another window (the game) is in front.
static void GamepadTick(void) {
    if (!g_gpTried) { HMODULE x; g_gpTried = 1; x = LoadLibraryW(L"xinput1_4.dll"); if (!x) x = LoadLibraryW(L"xinput1_3.dll");
        if (x) g_gpGet = (GpGetStateFn)GetProcAddress(x, "XInputGetState"); }
    GpState st, one; int pads = 0; memset(&st, 0, sizeof st);
    for (DWORD k = 0; g_gpGet && k < 4; k++) {   // any of the four pads: a controller is not always the first one
        if (g_gpGet(k, &one) != ERROR_SUCCESS) continue;
        pads++; st.Gamepad.wButtons |= one.Gamepad.wButtons;
        if (abs(one.Gamepad.sThumbLX) > abs(st.Gamepad.sThumbLX)) st.Gamepad.sThumbLX = one.Gamepad.sThumbLX;
        if (abs(one.Gamepad.sThumbLY) > abs(st.Gamepad.sThumbLY)) st.Gamepad.sThumbLY = one.Gamepad.sThumbLY;
    }
    if (!pads || GetForegroundWindow() != g_hw) { g_gpLast = 0; memset(g_gpDirOn, 0, sizeof g_gpDirOn); return; }
    WORD b = st.Gamepad.wButtons, fresh = b & ~g_gpLast; g_gpLast = b;
    int on[DIR_N];
    on[DIR_UP] = (b & 0x0001) || st.Gamepad.sThumbLY > 12000;
    on[DIR_DOWN] = (b & 0x0002) || st.Gamepad.sThumbLY < -12000;
    on[DIR_LEFT] = (b & 0x0004) || st.Gamepad.sThumbLX < -12000;
    on[DIR_RIGHT] = (b & 0x0008) || st.Gamepad.sThumbLX > 12000;
    if (!g_gpUsed && (fresh || on[DIR_UP] || on[DIR_DOWN] || on[DIR_LEFT] || on[DIR_RIGHT])) { g_gpUsed = 1; Redraw(); }
    for (int d = 0; d < DIR_N; d++) {   // a held direction repeats: first after about 0.4 s, then about 8 times a second
        if (!on[d]) { g_gpDirOn[d] = 0; continue; }
        if (!g_gpDirOn[d]) { g_gpDirOn[d] = 1; g_gpRep[d] = 14; Move(d); }
        else if (--g_gpRep[d] <= 0) { g_gpRep[d] = 4; Move(d); }
    }
    if (fresh & 0x1000) Accept();          // A
    if (fresh & 0x2000) Back();            // B
    if ((fresh & 0x0010) && !g_dialog) PlayGame(1);   // Start = Play
    if (fresh & 0x0100) NextPage(-1);      // LB
    if (fresh & 0x0200) NextPage(1);       // RB
}

// ------------------------------------------------------------ window procedure
static int HitItem(LPARAM lp) {
    POINT p = { (int)floorf(((short)LOWORD(lp) - g_ox) / g_scale), (int)floorf(((short)HIWORD(lp) - g_oy) / g_scale) };
    Layout(); for (int i = 0; i < g_ni; i++) if (PtInRect(&g_it[i].r, p)) return i;
    return -1;
}
static void DragSlider(int i, LPARAM lp) {
    RECT r = g_it[i].r; int x = (int)(((short)LOWORD(lp) - g_ox) / g_scale), len = r.right - r.left - 18;
    int pos = (x - r.left - 9) * 100 / len; pos = pos < 0 ? 0 : pos > 100 ? 100 : pos;
    if (pos != g_slPos[g_it[i].arg]) { g_slPos[g_it[i].arg] = pos; SliderMoved(g_it[i].arg); }
}
static HFONT Font(int size, int weight, const wchar_t* face) { return CreateFontW(-S(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face); }
static LPARAM g_lastMouse;
static void MakeFonts(void) {
    g_fBold = Font(14, FW_SEMIBOLD, L"Segoe UI Semibold"); g_fText = Font(14, FW_NORMAL, L"Segoe UI");
    g_fSmall = Font(12, FW_NORMAL, L"Segoe UI");
}
static void MakeBacks(HWND h) { HDC dc = GetDC(h); for (int v = 0; v < 2; v++) { if (g_back[v]) DeleteObject(g_back[v]); g_back[v] = MakeBack(dc, v); } ReleaseDC(h, dc); }
// A window manager can make the window fill the screen (Proton, game mode): the layout then grows to fit and stays centred.
static void Fit(HWND h, int cw, int ch) {
    float f = cw / (float)WIN_W, fh = ch / (float)WIN_H; if (fh < f) f = fh;
    if (f < 0.5f) return;
    if (fabsf(f - g_scale) > 0.004f) {
        g_scale = f;
        DeleteObject(g_fBold); DeleteObject(g_fText); DeleteObject(g_fSmall); MakeFonts(); MakeBacks(h);
    }
    g_ox = (cw - S(WIN_W)) / 2; g_oy = (ch - S(WIN_H)) / 2;
    Redraw();
}
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hw = h; GameResolution();
        MakeFonts();
        LoadArt(); LoadGameFont(); LoadTitleLogo(); if (g_art[A_ROCK].px) Tint(&g_art[A_ROCK], 80, 58, 40);
        MakeBacks(h);
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");   // dark title bar on Windows 10 and 11
        if (dwm) { typedef HRESULT (WINAPI* Fn)(HWND, DWORD, const void*, DWORD); Fn set = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute"); BOOL on = TRUE; if (set) set(h, 20, &on, sizeof on); }
        LoadAll(); g_detail = GameDetailIsHigh(); UpdateStatus(NULL); Layout();
        SetTimer(h, 1, 2000, NULL); SetTimer(h, 3, 30, NULL);
        return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: if (wp != SIZE_MINIMIZED && g_fText) Fit(h, LOWORD(lp), HIWORD(lp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc);
        HDC m = CreateCompatibleDC(dc); HBITMAP bm = CreateCompatibleBitmap(dc, S(WIN_W), S(WIN_H)); HGDIOBJ old = SelectObject(m, bm);
        Paint(m);
        if (g_ox > 0 || g_oy > 0) {   // the margins around a centred layout, painted around it so nothing flickers
            HBRUSH br = CreateSolidBrush(RGB(28, 12, 3)); int saved = SaveDC(dc);
            ExcludeClipRect(dc, g_ox, g_oy, g_ox + S(WIN_W), g_oy + S(WIN_H)); FillRect(dc, &rc, br); RestoreDC(dc, saved); DeleteObject(br);
        }
        BitBlt(dc, g_ox, g_oy, S(WIN_W), S(WIN_H), m, 0, 0, SRCCOPY);
        SelectObject(m, old); DeleteObject(bm); DeleteDC(m); EndPaint(h, &ps);
        return 0; }
    case WM_ACTIVATE:   // the F10 panel in the game writes the same file: show its values, or the next click here would write the old ones back
        if (LOWORD(wp) != WA_INACTIVE && g_fText) { LoadAll(); Redraw(); }
        break;
    case WM_TIMER: if (wp == 3) GamepadTick(); else UpdateStatus(NULL); return 0;
    case WM_MOUSEMOVE: {
        if (g_gpUsed && lp != g_lastMouse) { g_gpUsed = 0; Redraw(); }
        g_lastMouse = lp;
        if (!g_tracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); g_tracking = 1; }
        if (g_drag >= 0) { Layout(); DragSlider(g_drag, lp); return 0; }
        int i = HitItem(lp); if (i != g_hover) { g_hover = i; Redraw(); }
        return 0; }
    case WM_MOUSELEAVE: g_tracking = 0; if (g_hover >= 0) { g_hover = -1; Redraw(); } return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursor(NULL, g_hover >= 0 && g_hover < g_ni && g_it[g_hover].on ? IDC_HAND : IDC_ARROW)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: {
        int i = HitItem(lp); g_down = i; g_focusVis = 0; SetCapture(h);
        if (i >= 0 && g_it[i].on) { g_focus = g_it[i]; if (g_it[i].type == W_SLIDER) { g_drag = i; DragSlider(i, lp); } }
        Redraw(); return 0; }
    case WM_LBUTTONUP: {
        int i = HitItem(lp), was = g_down, drag = g_drag; g_down = g_drag = -1; ReleaseCapture();
        if (drag < 0 && i >= 0 && i == was) Activate(i); else Redraw();
        return 0; }
    case WM_CAPTURECHANGED: g_drag = -1; return 0;
    case WM_MOUSEWHEEL: {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) }; ScreenToClient(h, &p);
        int i = HitItem(MAKELPARAM(p.x, p.y)); if (i >= 0 && g_it[i].type == W_SLIDER && g_it[i].on) SliderStep(g_it[i].arg, (short)HIWORD(wp) > 0 ? 2 : -2);
        return 0; }
    case WM_KEYDOWN:
        switch (wp) {
        case VK_UP: Move(DIR_UP); break; case VK_DOWN: Move(DIR_DOWN); break; case VK_LEFT: Move(DIR_LEFT); break; case VK_RIGHT: Move(DIR_RIGHT); break;
        case VK_TAB: if (GetKeyState(VK_CONTROL) < 0) NextPage(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); else Step(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); break;
        case VK_PRIOR: NextPage(-1); break; case VK_NEXT: NextPage(1); break;
        case VK_RETURN: case VK_SPACE:
            if (!(lp & (1 << 30))) { if (!g_focusVis && wp == VK_RETURN) { Layout(); int f = Find(g_dialog ? W_DLGDONE : W_PLAY, 0, 0); if (f >= 0) Activate(f); } else Accept(); }   // Enter = Play, like any launcher
            break;
        case VK_ESCAPE: Back(); break;
        }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show) {
    GetModuleFileNameW(NULL, g_dir, MAX_PATH); wchar_t* s = wcsrchr(g_dir, L'\\'); if (s) s[1] = 0;
    swprintf(g_ini, MAX_PATH, L"%lstyrender.ini", g_dir);
    EnsurePayload();
    int play = 0, inject = 1, argc; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--wait")) { g_wait = 1; continue; }
        if (!wcscmp(argv[i], L"--noinject")) { inject = 0; play = 1; continue; }
        if (!wcscmp(argv[i], L"--play")) { play = 1; continue; }
        size_t L = wcslen(argv[i]);
        if (L >= 6 && !_wcsicmp(argv[i] + L - 6, L"TY.exe")) continue;   // Steam's %command% = path of TY.exe -> not a game argument
        wcscat(g_args, L" "); wcscat(g_args, argv[i]);
    }
    if (play) { if (inject) { wchar_t in[MAX_PATH], out[MAX_PATH], err[300]; swprintf(in, MAX_PATH, L"%lsTY.exe", g_dir); swprintf(out, MAX_PATH, L"%lsTY_tyrender.exe", g_dir);
                              if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES) PatchExe(in, out, err, 300); } return StartGame(inject); }
    SetProcessDPIAware();   // draw at the display's real resolution instead of being stretched (blurry) by Windows
    GpStartupIn gp = { 1, NULL, FALSE, FALSE }; ULONG_PTR token; GdiplusStartup(&token, &gp, NULL);
    HDC sdc = GetDC(NULL); g_scale = GetDeviceCaps(sdc, LOGPIXELSX) / 96.0f; ReleaseDC(NULL, sdc);
    RECT work = { 0 }; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    float fitW = (work.right - work.left - 16) / (float)WIN_W, fitH = (work.bottom - work.top - 48) / (float)WIN_H;   // never larger than the screen
    if (fitW > 0.5f && g_scale > fitW) g_scale = fitW;
    if (fitH > 0.5f && g_scale > fitH) g_scale = fitH;
    WNDCLASSW wc = {0}; wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.lpszClassName = L"TYLauncherWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassW(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, S(WIN_W), S(WIN_H) }; AdjustWindowRect(&r, style, FALSE);
    int w = r.right - r.left, ht = r.bottom - r.top, x = work.left + (work.right - work.left - w) / 2, y = work.top + (work.bottom - work.top - ht) / 2;
    CreateWindowW(L"TYLauncherWnd", TY_WINDOW_TITLE, style | WS_VISIBLE, x < work.left ? work.left : x, y < work.top ? work.top : y, w, ht, NULL, NULL, hi, NULL);
    MSG m; while (GetMessageW(&m, NULL, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
