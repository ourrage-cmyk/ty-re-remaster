// ------------------------------------------------------------ title logo (included by launcher_ui.inc, after launcher_font.inc)
// The logo on the title screen is a 3D model (boomerang, "T", "y" and the lettering). It is read from the player's own
// Data_PC.rkv and drawn once into a picture; nothing of it is stored in this repository or in the exe.
// .mdl ("MDL2"): four parts, 80 bytes each from offset 112: name offset at +48, material list offset at +68. A list entry is
// material name offset, data offset, ?, strip count. The data is a PS2 VIF packet of triangle strips: positions (3 floats),
// vertex colours (4 bytes, 128 = full), texture coordinates (4 x int16 / 4096).
// .anm ("ANIM"): node records of 32 bytes from offset 64 (name offset, -1, key count, key table offset); a key is three
// offsets (position, quaternion, scale). The last key is the resting pose.
typedef struct { float x, y, z, u, v, r, g, b; } LVert;
#define LOGO_W 882                        // picture size: the title screen's logo at 2.2 x its size on a 1280 x 720 screen
#define LOGO_H 797
#define LOGO_SS 2                         // supersampling, for smooth edges
static const struct { const char* name; float x0, x1, y0, y1; } kPart[4] = {   // where each part sits on that title screen
    { "A_Rang", 460, 848, 72, 434 }, { "A_T", 491, 669, 99, 334 }, { "A_Y", 646, 861, 97, 311 }, { "A_ZText", 534, 781, 235, 303 } };

static unsigned Rd32(const BYTE* d, int n, int o) { unsigned v = 0; if (o >= 0 && o <= n - 4) memcpy(&v, d + o, 4); return v; }
static float RdF(const BYTE* d, int n, int o) { float v = 0; if (o >= 0 && o <= n - 4) memcpy(&v, d + o, 4); return v; }
static const char* RdName(const BYTE* d, int n, int o) { return o >= 0 && o < n && memchr(d + o, 0, n - o) ? (const char*)d + o : ""; }

static void Raster(DWORD* out, float* depth, const Art* tex, const LVert* a, const LVert* b, const LVert* c) {
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (fabsf(area) < 1e-4f) return;
    int w = LOGO_W * LOGO_SS, h = LOGO_H * LOGO_SS;
    int x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x))), x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x)));
    int y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y))), y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 > w - 1 ? w - 1 : x1; y1 = y1 > h - 1 ? h - 1 : y1;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float px = x + 0.5f, py = y + 0.5f;
        float s = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area;
        float t = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area, q = 1.0f - s - t;
        if (s < -1e-4f || t < -1e-4f || q < -1e-4f) continue;
        float z = s * a->z + t * b->z + q * c->z; if (z <= depth[y * w + x]) continue;
        float u = s * a->u + t * b->u + q * c->u, v = s * a->v + t * b->v + q * c->v;
        float tx = (u - floorf(u)) * tex->w - 0.5f, ty = (v - floorf(v)) * tex->h - 0.5f;
        int ix = (int)floorf(tx), iy = (int)floorf(ty); float fx = tx - ix, fy = ty - iy;
        float col[3] = { 0, 0, 0 };
        for (int k = 0; k < 4; k++) {
            int sx = (ix + (k & 1) + tex->w) % tex->w, sy = (iy + (k >> 1) + tex->h) % tex->h; DWORD p = tex->px[sy * tex->w + sx];
            float m = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy);
            col[0] += m * ((p >> 16) & 255); col[1] += m * ((p >> 8) & 255); col[2] += m * (p & 255);
        }
        int r = (int)(col[0] * (s * a->r + t * b->r + q * c->r)), g = (int)(col[1] * (s * a->g + t * b->g + q * c->g)), bl = (int)(col[2] * (s * a->b + t * b->b + q * c->b));
        depth[y * w + x] = z;
        out[y * w + x] = 0xFF000000 | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (bl > 255 ? 255 : bl);
    }
}

// Draws one part into out. Returns 0 if the data is not what is expected.
static int LogoPart(DWORD* out, float* depth, const Art* tex, const BYTE* mdl, int mn, int data, const float pos[3], const float q[4], const float scale[3], int part) {
    if (data < 0 || data > mn - 8) return 0;
    int end = data + 16 * ((mdl[data] | mdl[data + 1] << 8) + 1); if (end > mn) return 0;
    LVert* v = (LVert*)calloc(4096, sizeof(LVert)); int* first = (int*)calloc(4096, sizeof(int));
    int count = 0, batch = 0, cur = 0, p = data + 8, ok = v && first;
    while (ok && p + 4 <= end) {
        int imm = mdl[p] | mdl[p + 1] << 8, num = mdl[p + 2] ? mdl[p + 2] : 256, cmd = mdl[p + 3]; p += 4;
        if (cmd >= 0x60) {
            int vn = (cmd >> 2) & 3, vl = cmd & 3, size = ((32 >> vl) * (vn + 1) * num + 31) / 32 * 4; if (p + size > end) break;
            if (cmd == 0x6c && (imm & 0x3ff) == 0) {          // strip header
                int n = (int)(Rd32(mdl, mn, p) & 0x7fff); if (count + n > 4096 || batch >= 4096) { ok = 0; break; }
                cur = count; batch = n; first[count] = 1; count += n;
            } else if (num <= batch) {
                for (int i = 0; i < num; i++) { LVert* o = &v[cur + i];
                    if (cmd == 0x68) {
                        float x = RdF(mdl, mn, p + 12 * i) * scale[0], y = RdF(mdl, mn, p + 12 * i + 4) * scale[1], z = RdF(mdl, mn, p + 12 * i + 8) * scale[2];
                        float tx = 2 * (q[1] * z - q[2] * y), ty = 2 * (q[2] * x - q[0] * z), tz = 2 * (q[0] * y - q[1] * x);
                        o->x = x + q[3] * tx + q[1] * tz - q[2] * ty + pos[0]; o->y = y + q[3] * ty + q[2] * tx - q[0] * tz + pos[1]; o->z = z + q[3] * tz + q[0] * ty - q[1] * tx + pos[2];
                    } else if (cmd == 0x6e) { o->r = mdl[p + 4 * i] / 128.0f; o->g = mdl[p + 4 * i + 1] / 128.0f; o->b = mdl[p + 4 * i + 2] / 128.0f; }
                    else if (cmd == 0x6d) { short uv[2]; memcpy(uv, mdl + p + 8 * i, 4); o->u = uv[0] / 4096.0f; o->v = uv[1] / 4096.0f; }
                }
            }
            p += size;
        } else if (cmd == 0x20) p += 4;
    }
    ok = ok && count >= 3;
    if (ok) {   // perspective, then stretch the part into its place on the title screen
        float bx0 = 1e9f, bx1 = -1e9f, by0 = 1e9f, by1 = -1e9f;
        for (int i = 0; i < count; i++) { float d = -v[i].z; if (d < 1) { ok = 0; break; }
            v[i].x = v[i].x / d; v[i].y = -v[i].y / d;
            bx0 = fminf(bx0, v[i].x); bx1 = fmaxf(bx1, v[i].x); by0 = fminf(by0, v[i].y); by1 = fmaxf(by1, v[i].y); }
        if (ok && bx1 > bx0 && by1 > by0) {
            float k = (float)LOGO_W * LOGO_SS / (861 - 460);
            for (int i = 0; i < count; i++) {
                v[i].x = (kPart[part].x0 - 460 + (v[i].x - bx0) / (bx1 - bx0) * (kPart[part].x1 - kPart[part].x0)) * k;
                v[i].y = (kPart[part].y0 - 72 + (v[i].y - by0) / (by1 - by0) * (kPart[part].y1 - kPart[part].y0)) * k;
            }
            for (int i = 0; i + 2 < count; i++) if (!first[i + 1] && !first[i + 2]) Raster(out, depth, tex, &v[i], &v[i + 1], &v[i + 2]);
        }
    }
    free(v); free(first);
    return ok;
}

static void LoadTitleLogo(void) {
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lsData_PC.rkv", g_dir);
    FILE* f = _wfopen(p, L"rb"); if (!f) return;
    int mn = 0, an = 0; BYTE* mdl = RkvLoad(f, "fe_999_TyEaLogo.mdl", &mn); BYTE* anm = RkvLoad(f, "fe_999_TyEaLogo.anm", &an); fclose(f);
    Art wood = { 0 }, orange = { 0 };
    int w = LOGO_W * LOGO_SS, h = LOGO_H * LOGO_SS, done = 0;
    DWORD* big = (DWORD*)calloc((size_t)w * h, 4); float* depth = (float*)malloc((size_t)w * h * sizeof(float));
    if (mdl && anm && big && depth && mn > 432 && an > 192 && !memcmp(mdl, "MDL2", 4) && !memcmp(anm, "ANIM", 4)
        && LoadDds(&wood, L"fe_999_tyealogo_wood", 1024) && LoadDds(&orange, L"fe_999_tyealogo_orange", 512)) {
        for (int k = 0; k < 4; k++) {   // back to front, each part over the ones before it
            int m = 112 + 80 * k, list = (int)Rd32(mdl, mn, m + 68);
            const char* name = RdName(mdl, mn, (int)Rd32(mdl, mn, m + 48));
            const char* mat = RdName(mdl, mn, (int)Rd32(mdl, mn, list));
            int node = -1; for (int n = 0; n < 4; n++) if (!strcmp(RdName(anm, an, (int)Rd32(anm, an, 64 + 32 * n)), name)) node = n;
            if (node < 0 || strcmp(name, kPart[k].name)) break;
            int keys = (int)Rd32(anm, an, 64 + 32 * node + 8), key = (int)Rd32(anm, an, 64 + 32 * node + 12) + 12 * (keys - 1);
            if (keys < 1 || keys > 1000) break;
            int ap = (int)Rd32(anm, an, key), aq = (int)Rd32(anm, an, key + 4), as = (int)Rd32(anm, an, key + 8);
            float pos[3], q[4], sc[3];
            for (int i = 0; i < 3; i++) { pos[i] = RdF(anm, an, ap + 4 * i); sc[i] = RdF(anm, an, as + 4 * i); }
            for (int i = 0; i < 4; i++) q[i] = RdF(anm, an, aq + 4 * i);
            for (int i = 0; i < w * h; i++) depth[i] = -1e30f;
            if (!LogoPart(big, depth, strstr(mat, "Orange") ? &orange : &wood, mdl, mn, (int)Rd32(mdl, mn, list + 4), pos, q, sc, k)) break;
            done++;
        }
    }
    Art* a = &g_art[A_TITLE];
    if (done == 4 && (a->px = (DWORD*)malloc((size_t)LOGO_W * LOGO_H * 4)) != NULL) {
        a->w = LOGO_W; a->h = LOGO_H;
        for (int y = 0; y < LOGO_H; y++) for (int x = 0; x < LOGO_W; x++) {
            int n = 0, r = 0, g = 0, b = 0;
            for (int j = 0; j < LOGO_SS; j++) for (int i = 0; i < LOGO_SS; i++) { DWORD c = big[(y * LOGO_SS + j) * w + x * LOGO_SS + i];
                if (c >> 24) { n++; r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; } }
            a->px[y * LOGO_W + x] = n ? (DWORD)(n * 255 / (LOGO_SS * LOGO_SS)) << 24 | (r / n) << 16 | (g / n) << 8 | (b / n) : 0;
        }
        ArtWrap(a);
    }
    free(big); free(depth); free(mdl); free(anm); free(wood.px); free(orange.px);
}
