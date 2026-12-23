// ------------------------------------------------------------ game art (included by launcher_ui.inc)
// The launcher is themed after the game's own menus. It reads the art from the player's installed game, as the game itself does:
// a loose file in PC_External (a texture pack) if there is one, else the same texture in Data_PC.rkv. Nothing from the game is
// stored in this repository or in the exe. A missing texture only leaves that piece out.
int WINAPI GdipCreateBitmapFromScan0(int, int, int, int, BYTE*, void**);
int WINAPI GdipDrawImageRectRectI(void*, void*, int, int, int, int, int, int, int, int, int, void*, void*, void*);
int WINAPI GdipSetInterpolationMode(void*, int);
int WINAPI GdipSetPixelOffsetMode(void*, int);
int WINAPI GdipDrawLinesI(void*, void*, const POINT*, int);
int WINAPI GdipSetPenLineJoin(void*, int);

typedef struct { int w, h; DWORD* px; void* img; } Art;   // px = 0xAARRGGBB; img wraps px (which stays allocated)
enum { A_ROCK, A_SCENE, A_TY, A_LOGO, A_RANG, A_ART1, A_ART2, A_TITLE, A_N };
static Art g_art[A_N];

static void Dxt(const BYTE* src, DWORD* out, int w, int h, int dxt5) {
    for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4) {
        BYTE a[16]; memset(a, 255, sizeof a);
        if (dxt5) {
            int a0 = src[0], a1 = src[1]; unsigned long long bits = 0; for (int i = 0; i < 6; i++) bits |= (unsigned long long)src[2 + i] << (8 * i);
            for (int i = 0; i < 16; i++) { int k = (int)((bits >> (3 * i)) & 7);
                a[i] = (BYTE)(k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7 : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5); }
            src += 8;
        }
        int c0 = src[0] | src[1] << 8, c1 = src[2] | src[3] << 8; DWORD idx = src[4] | src[5] << 8 | src[6] << 16 | (DWORD)src[7] << 24; src += 8;
        int r[4], g[4], b[4], al[4] = { 255, 255, 255, 255 };
        r[0] = (c0 >> 11) * 255 / 31; g[0] = ((c0 >> 5) & 63) * 255 / 63; b[0] = (c0 & 31) * 255 / 31;
        r[1] = (c1 >> 11) * 255 / 31; g[1] = ((c1 >> 5) & 63) * 255 / 63; b[1] = (c1 & 31) * 255 / 31;
        if (c0 > c1 || dxt5) { for (int k = 0; k < 2; k++) { int m = 2 - k, n = 1 + k; r[2 + k] = (m * r[0] + n * r[1]) / 3; g[2 + k] = (m * g[0] + n * g[1]) / 3; b[2 + k] = (m * b[0] + n * b[1]) / 3; } }
        else { r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; b[2] = (b[0] + b[1]) / 2; r[3] = g[3] = b[3] = 0; al[3] = 0; }
        for (int i = 0; i < 16; i++) { int x = bx + i % 4, y = by + i / 4, k = (idx >> (2 * i)) & 3; if (x >= w || y >= h) continue;
            out[y * w + x] = (DWORD)(al[k] * a[i] / 255) << 24 | r[k] << 16 | g[k] << 8 | b[k]; }
    }
}
static void ArtWrap(Art* a) { GdipCreateBitmapFromScan0(a->w, a->h, a->w * 4, 0x26200A /*32bppARGB*/, (BYTE*)a->px, &a->img); }
static BYTE* RkvLoad(FILE* f, const char* name, int* len);   // launcher_font.inc
// Decodes the first mip level of a DXT1/DXT5 .dds (in memory) that is no wider than maxW.
static int ParseDds(Art* a, const BYTE* d, int len, int maxW) {
    if (len < 128 || memcmp(d, "DDS ", 4) || (memcmp(d + 84, "DXT1", 4) && memcmp(d + 84, "DXT5", 4))) return 0;
    int h = *(const int*)(d + 12), w = *(const int*)(d + 16), mips = *(const int*)(d + 28), dxt5 = d[87] == '5', bs = dxt5 ? 16 : 8; size_t at = 128;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return 0;
    for (int m = 1; m < mips && w > maxW; m++) { at += (size_t)((w + 3) / 4) * ((h + 3) / 4) * bs; w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
    size_t n = (size_t)((w + 3) / 4) * ((h + 3) / 4) * bs; if (at + n > (size_t)len) return 0;
    a->px = (DWORD*)malloc((size_t)w * h * 4); if (!a->px) return 0;
    a->w = w; a->h = h; Dxt(d + at, a->px, w, h, dxt5);
    return 1;
}
static int LoadDds(Art* a, const wchar_t* name, int maxW) {
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lsPC_External\\%ls.dds", g_dir, name);
    FILE* f = _wfopen(p, L"rb"); int ok = 0, len = 0; BYTE* d = NULL;
    if (f) {
        long size = !fseek(f, 0, SEEK_END) ? ftell(f) : 0;
        if (size >= 128 && size <= 96 << 20 && !fseek(f, 0, SEEK_SET) && (d = (BYTE*)malloc(size)) != NULL && fread(d, 1, size, f) == (size_t)size) ok = ParseDds(a, d, (int)size, maxW);
        free(d); fclose(f);
        if (ok) return 1;
    }
    swprintf(p, MAX_PATH, L"%lsData_PC.rkv", g_dir); f = _wfopen(p, L"rb"); if (!f) return 0;
    char entry[64]; snprintf(entry, sizeof entry, "%ls.dds", name);
    d = RkvLoad(f, entry, &len); fclose(f);
    if (d) ok = ParseDds(a, d, len, maxW);
    free(d);
    return ok;
}
static void Tint(Art* a, int r, int g, int b) {   // multiply, in percent
    for (int i = 0; i < a->w * a->h; i++) { DWORD c = a->px[i]; int cr = ((c >> 16) & 255) * r / 100, cg = ((c >> 8) & 255) * g / 100, cb = (c & 255) * b / 100;
        a->px[i] = (c & 0xFF000000) | (cr > 255 ? 255 : cr) << 16 | (cg > 255 ? 255 : cg) << 8 | (cb > 255 ? 255 : cb); }
}
// Makes the flat colour around a picture transparent (flood fill from the edges; some textures have no alpha of their own).
static void KeyOut(Art* a, int tol) {
    int w = a->w, h = a->h, top = 0, *st = (int*)malloc((size_t)w * h * sizeof(int)); BYTE* seen = (BYTE*)calloc((size_t)w, h);
    if (!st || !seen) { free(st); free(seen); return; }
    DWORD ref = a->px[0]; int rr = (ref >> 16) & 255, rg = (ref >> 8) & 255, rb = ref & 255;
#define PUSH(i) if (!seen[i]) { seen[i] = 1; st[top++] = i; }
    for (int x = 0; x < w; x++) { PUSH(x); PUSH((h - 1) * w + x); }
    for (int y = 0; y < h; y++) { PUSH(y * w); PUSH(y * w + w - 1); }
    while (top) { int i = st[--top]; DWORD c = a->px[i];
        int d = abs((int)((c >> 16) & 255) - rr) + abs((int)((c >> 8) & 255) - rg) + abs((int)(c & 255) - rb);
        if (d > tol) continue;
        a->px[i] = c & 0x00FFFFFF; int x = i % w, y = i / w;
        if (x > 0) PUSH(i - 1); if (x < w - 1) PUSH(i + 1); if (y > 0) PUSH(i - w); if (y < h - 1) PUSH(i + w);
    }
#undef PUSH
    for (int y = 1; y < h - 1; y++) for (int x = 1; x < w - 1; x++) {   // soften the cut edge (seen: 1 = outside, after this pass)
        int i = y * w + x, n = 0; for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) n += (a->px[i + dy * w + dx] >> 24) != 0;
        st[i] = (a->px[i] >> 24) && n < 9 ? 255 * n / 9 : -1;
    }
    for (int y = 1; y < h - 1; y++) for (int x = 1; x < w - 1; x++) { int i = y * w + x; if (st[i] >= 0) a->px[i] = (a->px[i] & 0x00FFFFFF) | (DWORD)st[i] << 24; }
    free(st); free(seen);
}
// The "the Tasmanian Tiger" lettering sits on white at the top of the wood texture: cut it out and give it a white rim, like the title screen.
static void LogoFromWood(Art* wood) {
    Art* a = &g_art[A_LOGO]; int top = wood->h * 2 / 100, sw = wood->w, sh = wood->h * 27 / 100, pad = sw / 80, w = sw + 2 * pad, h = sh + 2 * pad;
    DWORD* ink = (DWORD*)calloc((size_t)w * h, 4); a->px = (DWORD*)calloc((size_t)w * h, 4); if (!ink || !a->px) return;
    for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) { DWORD c = wood->px[(y + top) * sw + x]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        int al = (255 * 3 - r - g - b) * 2; if (al > 255) al = 255; if (al > 24) ink[(y + pad) * w + x + pad] = (DWORD)al << 24 | r << 16 | g << 8 | b; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { DWORD c = ink[y * w + x]; int ca = c >> 24, rim = 0;
        for (int dy = -pad; dy <= pad && rim < 255; dy += 2) for (int dx = -pad; dx <= pad; dx += 2) {
            int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= w || yy >= h || dx * dx + dy * dy > pad * pad) continue;
            int v = ink[yy * w + xx] >> 24; if (v > rim) rim = v; }
        if (rim > 160) rim = 255;
        int r = (((c >> 16) & 255) * ca + 255 * (255 - ca)) / 255, g = (((c >> 8) & 255) * ca + 255 * (255 - ca)) / 255, b = ((c & 255) * ca + 255 * (255 - ca)) / 255;
        a->px[y * w + x] = (DWORD)(rim > ca ? rim : ca) << 24 | r << 16 | g << 8 | b; }
    free(ink); a->w = w; a->h = h; ArtWrap(a);
}
static void LoadArt(void) {
    int big = g_scale > 1.3f || GetSystemMetrics(SM_CXSCREEN) > 1900;   // the window may be made to fill the screen later
    if (LoadDds(&g_art[A_ROCK], L"fe_999_bg_rock", 512)) ArtWrap(&g_art[A_ROCK]);
    if (LoadDds(&g_art[A_SCENE], L"fe_005_loadingscrn_a1", big ? 4096 : 2048)) ArtWrap(&g_art[A_SCENE]);
    if (LoadDds(&g_art[A_TY], L"fe_003_tygraphic", big ? 1024 : 512)) ArtWrap(&g_art[A_TY]);
    if (LoadDds(&g_art[A_RANG], L"fe_999_ranghilight", 512)) { KeyOut(&g_art[A_RANG], 60); ArtWrap(&g_art[A_RANG]); }
    if (LoadDds(&g_art[A_ART1], L"fe_999_rockart_01", 256)) ArtWrap(&g_art[A_ART1]);
    if (LoadDds(&g_art[A_ART2], L"fe_999_rockart_02", 256)) ArtWrap(&g_art[A_ART2]);
    Art wood = { 0 }; if (LoadDds(&wood, L"fe_999_tyealogo_wood", 1024)) { LogoFromWood(&wood); free(wood.px); }
}
// Draws the part (sx, sy, sw, sh), given in thousandths of the picture, into the logical rectangle. flip mirrors it.
static void Sprite(void* g, int art, int x, int y, int w, int h, int sx, int sy, int sw, int sh, int flip) {
    Art* a = &g_art[art]; if (!a->img) return;
    int dx = S(x), dy = S(y), dw = S(x + w) - dx, dh = S(y + h) - dy, ux = a->w * sx / 1000, uw = a->w * sw / 1000;
    if (flip) { ux += uw; uw = -uw; }
    GdipDrawImageRectRectI(g, a->img, dx, dy, dw, dh, ux, a->h * sy / 1000, uw, a->h * sh / 1000, 2, NULL, NULL, NULL);
}
static void* Canvas(HDC dc) { void* g; GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, 4); GdipSetInterpolationMode(g, 7); GdipSetPixelOffsetMode(g, 4); return g; }
static void Picture(HDC dc, int art, int x, int y, int w, int h) { void* g = Canvas(dc); Sprite(g, art, x, y, w, h, 0, 0, 1000, 1000, 0); GdipDeleteGraphics(g); }

// ------------------------------------------------------------ backgrounds
static void Edge(void* g, int y, int down) {   // the torn, gold-edged rock line of the game's title screen
    static const signed char jag[] = { 0, 3, -1, 4, 1, -2, 2, 5, 0, 3, -3, 1, 4, -1, 2, 0, 3, -2, 1, 4, 0, -2, 3, 1, 5 };
    POINT p[25]; void* pen;
    for (int i = 0; i < 25; i++) { p[i].x = S(i * 40); p[i].y = S(y + jag[i] * down); }
    GdipCreatePen1(Argb(RGB(60, 30, 10), 170), 9 * g_scale, 2, &pen); GdipSetPenLineJoin(pen, 2); GdipDrawLinesI(g, pen, p, 25); GdipDeletePen(pen);
    GdipCreatePen1(Argb(RGB(214, 160, 56), 255), 4 * g_scale, 2, &pen); GdipSetPenLineJoin(pen, 2); GdipDrawLinesI(g, pen, p, 25); GdipDeletePen(pen);
}
static void Rock(void* g, int y, int h) {
    if (!g_art[A_ROCK].img) return;
    for (int yy = y; yy < y + h; yy += 480) for (int x = 0; x < WIN_W; x += 480) Sprite(g, A_ROCK, x, yy, 481, 481, 0, 0, 1000, 1000, 0);
}
static void Fill(void* g, int x, int y, int w, int h, COLORREF c, int alpha) {
    void* b; GdipCreateSolidFill(Argb(c, alpha), &b); GdipFillRectangleI(g, b, S(x), S(y), S(x + w) - S(x), S(y + h) - S(y)); GdipDeleteBrush(b);
}
static void Paw(void* g, int cx, int cy, int r) {
    void* pen; GdipCreatePen1(Argb(RGB(255, 170, 50), 34), r * 0.16f * g_scale, 2, &pen);
    static const int toe[4][2] = { { -105, -55 }, { -45, -115 }, { 40, -115 }, { 100, -55 } };
    void* p = RoundPath(S(cx - r * 3 / 4), S(cy - r / 2), S(r * 3 / 2), S(r * 5 / 4), S(r / 2)); GdipDrawPath(g, pen, p); GdipDeletePath(p);
    for (int i = 0; i < 4; i++) { int tx = cx + toe[i][0] * r / 100, ty = cy + toe[i][1] * r / 100; p = RoundPath(S(tx - r / 4), S(ty - r / 3), S(r / 2), S(r * 2 / 3), S(r)); GdipDrawPath(g, pen, p); GdipDeletePath(p); }
    GdipDeletePen(pen);
}
static void Shade(void* g, int y, int h, COLORREF top, COLORREF bottom) {   // vertical gradient across the window
    POINT a = { 0, S(y) - 1 }, b = { 0, S(y + h) + 1 }; void* br;
    GdipCreateLineBrushI(&a, &b, Argb(top, 255), Argb(bottom, 255), 0, &br);
    GdipFillRectangleI(g, br, 0, S(y), S(WIN_W), S(y + h) - S(y)); GdipDeleteBrush(br);
}
static void Hills(void* g, int base, int amp, int phase, COLORREF c) {
    static const signed char rise[] = { 20, 45, 62, 50, 30, 38, 70, 100, 92, 58, 34, 22, 40, 66, 48, 25 };
    POINT p[27]; void* br;
    for (int i = 0; i < 25; i++) { p[i].x = S(i * 40); p[i].y = S(base - rise[(i + phase) % 16] * amp / 100); }
    p[25].x = S(960); p[25].y = S(FOOT_Y); p[26].x = 0; p[26].y = S(FOOT_Y);
    GdipCreateSolidFill(Argb(c, 255), &br); GdipFillPolygonI(g, br, p, 27, 0); GdipDeleteBrush(br);
}
static void Scenery(void* g) {
    Shade(g, HDR_H, 330, RGB(38, 100, 176), RGB(255, 190, 110));
    Hills(g, 390, 140, 0, RGB(156, 90, 84));
    Hills(g, 440, 110, 7, RGB(118, 58, 44));
    Shade(g, 440, FOOT_Y - 440, RGB(150, 78, 30), RGB(96, 46, 18));
}
static HBITMAP MakeBack(HDC screen, int view) {
    HDC dc = CreateCompatibleDC(screen); HBITMAP bm = CreateCompatibleBitmap(screen, S(WIN_W), S(WIN_H)); HGDIOBJ old = SelectObject(dc, bm);
    void* g = Canvas(dc);
    Fill(g, 0, 0, WIN_W, WIN_H, RGB(92, 48, 20), 255);
    Rock(g, 0, WIN_H);   // the rock was tinted warm once, when it was loaded
    if (view == 0) {
        if (g_art[A_SCENE].img) {   // the sky and hills of the loading screen, without its character: its left half, mirrored
            Sprite(g, A_SCENE, -10, HDR_H - 6, 690, 456, 0, 30, 537, 925, 0);
            Sprite(g, A_SCENE, 679, HDR_H - 6, 690, 456, 0, 30, 537, 925, 1);
        } else Scenery(g);
        Sprite(g, A_ART2, 420, 420, 80, 80, 0, 0, 1000, 1000, 0);
        Sprite(g, A_ART1, 16, 414, 84, 84, 0, 0, 1000, 1000, 0);
        Sprite(g, A_TY, 556, 66, 440, 440, 0, 0, 1000, 1000, 0);
    } else {
        Fill(g, 0, HDR_H, WIN_W, FOOT_Y - HDR_H, RGB(24, 10, 2), 80);
        Paw(g, 620, 400, 62); Paw(g, 868, 168, 48); Paw(g, 250, 120, 34); Paw(g, 80, 420, 46);
        Fill(g, SIDE_W + 8, 62, WIN_W - SIDE_W - 20, FOOT_Y - 68, RGB(20, 9, 2), 120);
    }
    Fill(g, 0, 0, WIN_W, HDR_H, RGB(28, 12, 3), 165); Fill(g, 0, FOOT_Y, WIN_W, WIN_H - FOOT_Y, RGB(28, 12, 3), 150);
    Edge(g, HDR_H, 1); Edge(g, FOOT_Y, 1);
    GdipDeleteGraphics(g); SelectObject(dc, old); DeleteDC(dc); return bm;
}
