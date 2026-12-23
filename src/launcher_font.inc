// ------------------------------------------------------------ game lettering (included by launcher_ui.inc)
// Titles and menu words use the game's own menu font, read at run time from the player's Data_PC.rkv, in capitals with the
// drop shadow of the game's menus. Without it (no archive next to the exe) a heavy Windows font is used.
// RKV: [data][file entries, 0x40 each][directory entries, 0x100 each][u32 files][u32 directories] (see tools/rkvtool.ps1).
// .wtx is a 1024 x 512 32-bit TGA of white glyphs; .wfn is a 44 byte header and one 32 byte record per character code:
// 4 x u16 glyph box in 1/16 texels, 4 floats UV, float half advance, int used.
typedef struct { int x, y, w, h; float adv; } Glyph;
static Glyph g_glyph[256]; static float g_space; static DWORD* g_atlas; static int g_gameFont;
#define ATLAS_W 1024
#define ATLAS_H 512
static BYTE* RkvLoad(FILE* f, const char* name, int* len) {
    static BYTE* dir; static int fc;
    if (!dir) {
        int tail[2]; if (_fseeki64(f, -8, SEEK_END) || fread(tail, 4, 2, f) != 2) return NULL;
        if (tail[0] <= 0 || tail[0] > 200000 || tail[1] < 0 || tail[1] > 20000) return NULL;
        if (_fseeki64(f, -8 - (long long)tail[1] * 0x100 - (long long)tail[0] * 0x40, SEEK_END)) return NULL;
        dir = (BYTE*)malloc((size_t)tail[0] * 0x40); if (!dir || fread(dir, 0x40, tail[0], f) != (size_t)tail[0]) { free(dir); dir = NULL; return NULL; }
        fc = tail[0];
    }
    for (int i = 0; i < fc; i++) { const BYTE* e = dir + i * 0x40;
        if (_strnicmp((const char*)e, name, 32)) continue;
        int size = *(const int*)(e + 0x24); unsigned off = *(const unsigned*)(e + 0x2C); if (size <= 0 || size > 16 << 20) return NULL;
        BYTE* b = (BYTE*)malloc(size); if (b && !_fseeki64(f, off, SEEK_SET) && fread(b, 1, size, f) == (size_t)size) { *len = size; return b; }
        free(b); return NULL; }
    return NULL;
}
static BYTE* RkvRead(FILE* f, const char* name, int want) {   // only if it has exactly the expected size
    int n = 0; BYTE* b = RkvLoad(f, name, &n); if (b && n != want) { free(b); b = NULL; }
    return b;
}
static void LoadGameFont(void) {
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lsData_PC.rkv", g_dir);
    FILE* f = _wfopen(p, L"rb"); if (!f) return;
    BYTE* wfn = RkvRead(f, "Font_Frontend_pc.wfn", 44 + 256 * 32);
    BYTE* tga = wfn ? RkvRead(f, "Font_Frontend_pc.wtx", 18 + ATLAS_W * ATLAS_H * 4) : NULL;
    fclose(f);
    if (wfn && tga && tga[2] == 2 && *(unsigned short*)(tga + 12) == ATLAS_W && *(unsigned short*)(tga + 14) == ATLAS_H && tga[16] == 32 && (tga[17] & 0x20)) {
        g_atlas = (DWORD*)malloc(ATLAS_W * ATLAS_H * 4);
        if (g_atlas) {
            memcpy(g_atlas, tga + 18, ATLAS_W * ATLAS_H * 4);
            g_space = *(float*)(wfn + 12) * 2.0f;
            for (int c = 0; c < 256; c++) { const BYTE* r = wfn + 44 + 32 * c; const unsigned short* b = (const unsigned short*)r;
                Glyph g = { b[0] / 16, b[1] / 16, (b[2] - b[0]) / 16, (b[3] - b[1]) / 16, *(const float*)(r + 24) * 2.0f };
                if (*(const int*)(r + 28) == 1 && g.w > 0 && g.h > 0 && g.x + g.w <= ATLAS_W && g.y + g.h <= ATLAS_H && g.adv > 0 && g.adv < 200) g_glyph[c] = g; }
            g_gameFont = g_glyph['A'].w > 0 && g_glyph['Z'].w > 0;
        }
    }
    free(wfn); free(tga);
}
// The atlas in one colour (made on first use and kept).
static void* Tinted(COLORREF col) {
    static struct { COLORREF col; void* img; DWORD* px; } t[10]; static int n;
    for (int i = 0; i < n; i++) if (t[i].col == col) return t[i].img;
    if (n >= 10) return t[0].img;
    DWORD* px = (DWORD*)malloc(ATLAS_W * ATLAS_H * 4); if (!px) return NULL;
    for (int i = 0; i < ATLAS_W * ATLAS_H; i++) { DWORD c = g_atlas[i];
        px[i] = (c & 0xFF000000) | (((c >> 16) & 255) * GetRValue(col) / 255) << 16 | (((c >> 8) & 255) * GetGValue(col) / 255) << 8 | ((c & 255) * GetBValue(col) / 255); }
    t[n].col = col; t[n].px = px; GdipCreateBitmapFromScan0(ATLAS_W, ATLAS_H, ATLAS_W * 4, 0x26200A, (BYTE*)px, &t[n].img);
    return t[n++].img;
}
static float Measure(const wchar_t* t) {   // width in atlas texels
    float w = 0; for (; *t; t++) { int c = *t < 256 ? *t : '?'; w += g_glyph[c].w ? g_glyph[c].adv + 1.0f : g_space; }
    return w;
}
static void Glyphs(void* g, const wchar_t* t, float x, float y, float k, COLORREF col) {   // x, y, k in device pixels
    void* img = Tinted(col); if (!img) return;
    for (; *t; t++) { int c = *t < 256 ? *t : '?'; const Glyph* q = &g_glyph[c];
        if (!q->w) { x += g_space * k; continue; }
        int x0 = (int)(x + 0.5f), y0 = (int)(y + 0.5f);
        GdipDrawImageRectRectI(g, img, x0, y0, (int)(x + q->w * k + 0.5f) - x0, (int)(y + q->h * k + 0.5f) - y0, q->x, q->y, q->w, q->h, 2, NULL, NULL, NULL);
        x += (q->adv + 1.0f) * k; }
}
static HFONT g_gfont[8]; static int g_gsize[8], g_ng;
static HFONT GameFont(int size) {
    for (int i = 0; i < g_ng; i++) if (g_gsize[i] == size) return g_gfont[i];
    HFONT f = CreateFontW(-S(size), 0, 0, 0, FW_BLACK, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Arial Black");
    if (g_ng < 8) { g_gsize[g_ng] = size; g_gfont[g_ng++] = f; }
    return f;
}
static void GameText(HDC dc, const wchar_t* t, int size, COLORREF col, int x, int y, int w, int h, int center, int face) {
    wchar_t up[96]; int n = 0; while (t[n] && n < 95) { up[n] = towupper(t[n]); n++; } up[n] = 0;
    if (g_gameFont) {
        float k = size * 0.88f / 40.0f, wide = Measure(up) * k;   // the font's capitals are 40 texels tall, centred 34 below the cell top
        if (wide > w && wide > 0) { k *= w / wide; wide = (float)w; }
        k *= g_scale; float px = (x + (center ? (w - wide) / 2.0f : 0)) * g_scale, py = (y + h / 2.0f) * g_scale - 34.0f * k;
        int sh = size > 60 ? 6 : size > 24 ? 3 : 2, rim = face == 2 ? (size > 60 ? 4 : 2) : 0;
        void* g = Canvas(dc);
        Glyphs(g, up, px + S(sh), py + S(sh), k, RGB(20, 8, 0));
        for (int i = 0; rim && i < 8; i++) { static const int d[8][2] = { {-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,1},{-1,1},{1,-1} };
            Glyphs(g, up, px + d[i][0] * S(rim), py + d[i][1] * S(rim), k, RGB(70, 28, 0)); }
        Glyphs(g, up, px, py, k, col);
        GdipDeleteGraphics(g); return;
    }
    HFONT f = GameFont(size); UINT fmt = DT_SINGLELINE | DT_VCENTER | DT_NOCLIP | DT_NOPREFIX | (center ? DT_CENTER : 0);
    SelectObject(dc, f); SetBkMode(dc, TRANSPARENT);
    int sh = size > 60 ? 6 : size > 24 ? 3 : 2, rim = face == 2 ? (size > 60 ? 4 : 2) : 0;
    RECT r = { S(x + sh), S(y + sh), S(x + w + sh), S(y + h + sh) }; SetTextColor(dc, RGB(20, 8, 0)); DrawTextW(dc, up, -1, &r, fmt);
    for (int k = 0; rim && k < 8; k++) { static const int d[8][2] = { {-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,1},{-1,1},{1,-1} };
        RECT q = { S(x) + d[k][0] * S(rim), S(y) + d[k][1] * S(rim), S(x + w) + d[k][0] * S(rim), S(y + h) + d[k][1] * S(rim) }; SetTextColor(dc, RGB(70, 28, 0)); DrawTextW(dc, up, -1, &q, fmt); }
    RECT m = { S(x), S(y), S(x + w), S(y + h) }; SetTextColor(dc, col); DrawTextW(dc, up, -1, &m, fmt);
}
