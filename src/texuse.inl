// texuse.inl - how the game itself draws each texture, as evidence for the texture tags (emissive / transparent / character).
// The owner's list was made by looking at the pictures; the draw state says what the game does with them:
//   additive blend -> it adds light, alpha blend or alpha test -> see-through, skinned shader -> character.
// What it cannot see: a glowing picture on an ordinary solid surface (lava, screens). Those still need the list.
// ini [tex] UseLog=1 (default 0: one integer test per draw): samples every 16th frame, rewrites tyrender\texture_use.csv every 600 frames.
enum { TU_SKIN = 1, TU_AREF = 2, TU_LIT = 4 };
static std::unordered_map<GLuint, uint8_t> g_fsBits;             // fragment/vertex shader -> TU_ bits, from the engine's own #defines
struct TexUse { unsigned draws, add, alpha, mul, opaque, aref, skin, lit, noZWrite, noZTest, zEqual, late; unsigned long long idx; };
static std::map<std::string, TexUse> g_texUse;

static void TexUseShader(GLuint s, const std::string& src) {
    g_fsBits[s] = (uint8_t)((PbrDefine(src, "SKIN", 1) || src.find("boneMats") != std::string::npos ? TU_SKIN : 0) | (PbrDefine(src, "AREF", 1) ? TU_AREF : 0) | (PbrDefine(src, "LIT", 1) ? TU_LIT : 0));
}
static void TexUseDraw(GLsizei n) {
    if (!g_texUseLog || (g_frame & 15) || g_curFBO != 0 || g_fxDoneFrame == g_frame /* menus and HUD */ || !g_curProg || g_curProg >= 8192 || !LoadGX()) return;   // LoadGX: the menu draws before any effect has loaded the GL entry points
    auto nm = g_texNameById.find(g_bound2D[g_progDiffUnit[g_curProg] & 31]); if (nm == g_texNameById.end()) return;
    uint8_t bits = 0; auto ps = g_progShaders.find(g_curProg);
    if (ps != g_progShaders.end()) for (GLuint s : ps->second) { auto b = g_fsBits.find(s); if (b != g_fsBits.end()) bits |= b->second; }
    TexUse& u = g_texUse[nm->second]; u.draws++; u.idx += (unsigned)n;
    int mode = LateBlendMode();
    if (!g_blendOn) u.opaque++; else if (mode == LV_ADD) u.add++; else if (mode == LV_MUL || mode == LV_MUL2) u.mul++; else u.alpha++;
    if (bits & TU_AREF) u.aref++;
    if (bits & TU_SKIN) u.skin++;
    if (bits & TU_LIT) u.lit++;
    GLboolean dm = 1; GLint df = 0; gx.GetBooleanv(0x0B72, &dm); gx.GetIntegerv(0x0B74, &df);
    if (!dm) u.noZWrite++;
    if (!gx.IsEnabled(0x0B71)) u.noZTest++;
    if (df == 0x0202) u.zEqual++;
    if (g_sceneDepthFrame == g_frame) u.late++;
}
static void TexUseReport() {
    static unsigned last; if (!g_texUseLog || g_texUse.empty() || g_frame - last < 600) return; last = g_frame;
    char p[MAX_PATH]; snprintf(p, sizeof p, "%styrender\\texture_use.csv", g_dir); FILE* f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "name,tag_known,tag_emissive,tag_transparent,tag_character,draws,additive,alpha,multiply,opaque,alphatest,skinned,lit,no_depth_write,no_depth_test,depth_equal,after_scene,indices\r\n");
    for (auto& kv : g_texUse) {
        const TexUse& u = kv.second; auto t = g_tagByName.find(kv.first); int fl = t == g_tagByName.end() ? 0 : t->second;
        fprintf(f, "%s,%d,%d,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu\r\n", kv.first.c_str(), !!(fl & TF_KNOWN), !!(fl & TF_EMISSIVE), !!(fl & TF_TRANSPARENT), !!(fl & TF_CHARACTER),
            u.draws, u.add, u.alpha, u.mul, u.opaque, u.aref, u.skin, u.lit, u.noZWrite, u.noZTest, u.zEqual, u.late, u.idx);
    }
    fclose(f); logf("[tex] texture_use.csv: %u textures", (unsigned)g_texUse.size());
}
