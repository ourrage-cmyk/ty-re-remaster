// testset.inl - two test tools started from the F10 panel, for problems that a single screenshot cannot settle (#103 cliff line, #104 water edge, #5 light ramp).
//  Comparison pictures: stands still, switches one effect at a time, waits until the temporal effects have settled and saves a PNG for each into
//    Screenshots\test_<time>\. The effect whose picture lacks the fault is the cause. Settings are only changed in memory and reloaded from the ini at the end.
//  Light log: 15 seconds of the picture's average colour (whole screen and centre) next to the light and fog values behind it, as light.csv in the same place.
//    If the colour ramps while our values stand still, the ramp is the game's own brightness adaptation.
static void ReloadAllConfig(); static void PushLiveUniforms();   // tyrender.cpp
struct TestShot { const char* name; const char* label; void (*apply)(); };   // label: shown on the screen while the picture is taken; %s = "with" or "without" for an effect that is switched the other way
static const TestShot kTestShots[] = {
    {"01_as_set", "your settings", [] {}},
    {"02_no_contact_shading", "without contact shading (AO)", [] { g_aoEnable = 0; }},
    {"03_no_surface_relief", "without surface relief and bump", [] { g_tsLive = 0.0f; }},
    {"04_no_shadows", "without shadow darkness", [] { g_shStrength = g_shGrassStrength = 0.0f; g_ltShadowTint = 0; }},
    {"05_no_shadow_slope_bias", "without shadow slope correction", [] { g_shPlane = 0; }},
    {"06_bounce_light_flipped", "%s bounce light", [] { g_giEnable = !g_giEnable; }},
    {"07_no_volumetric_fog", "without volumetric fog", [] { g_atEnable = 0; }},
    {"08_no_fog_on_late_draws", "without fog on fire and water", [] { g_lateVol = 0; }},
    {"09_no_light_model", "without cool shade and sky light", [] { g_ltEnable = 0; }},
    {"10_no_final_pass", "without the final picture pass", [] { g_fxEnable = 0; }},
    {"11_portal_light_flipped", "%s portal and fire light", [] { g_emitEnable = !g_emitEnable; }},
    {"12_original_game", "the original game, everything off", [] { g_abOff = true; g_tsLive = 0.0f; }},
};
static const int kTestShotN = (int)(sizeof kTestShots / sizeof kTestShots[0]), kTestSettle = 45;   // frames: TAA, AO and GI history
static int g_testIdx = -1, g_testWait; static float g_testLive = 1.0f; static char g_testDir[MAX_PATH];
static FILE* g_llFile; static ULONGLONG g_llStart;
static float g_llRect[4][4]; static int g_llRects;   // [debug] LightRect1..4=x0,y0,x1,y1 in percent of the picture (0,0 = top left): extra areas for the light log, e.g. Ty's chest and the water next to him (#5)
// Next to light.csv: chars.csv, the game's own light on each skinned model (#5: Ty pulses blue in water). One line per texture and logged frame.
static FILE* g_clFile; static std::set<GLuint> g_clSeen; static unsigned g_clFrame = ~0u;
static void CharLightLog() {
    if (!g_clFile || !g_llFile || g_frame % 3 || g_curFBO != 0 || g_curProg >= kTexProgs || g_progKind[g_curProg] != 1) return;
    if (g_clFrame != g_frame) { g_clFrame = g_frame; g_clSeen.clear(); }
    GLuint p = g_curProg, tex = g_bound2D[g_progDiffUnit[p] & 31]; if (g_clSeen.size() >= 16 || !g_clSeen.insert(tex).second) return;
    typedef void(WINAPI* gu_t)(GLuint, GLint, GLfloat*); static gu_t gu = (gu_t)GLProc("glGetUniformfv"); if (!gu) return;
    auto nm = g_texNameById.find(tex);
    fprintf(g_clFile, "%u,%u,%u,%s", (unsigned)(GetTickCount64() - g_llStart), g_frame, p, nm != g_texNameById.end() ? nm->second.c_str() : "?");
    static const struct { const char* n; int c; } U[] = {{"modelMatrix", 16}, {"lightColMatrix", 16}, {"lightDirMatrix", 16}, {"omniColour", 4}, {"omniPos", 4}, {"omniCoeff", 4}, {"tintColour", 4}};
    for (auto& u : U) { GLfloat v[16] = {}; GLint l = o_glGetUniformLocation(p, u.n); if (l >= 0) gu(p, l, v); for (int i = 0; i < u.c; i++) if (l >= 0) fprintf(g_clFile, ",%.4f", v[i]); else fprintf(g_clFile, ","); }
    fprintf(g_clFile, "\n");
}
static bool TestSetBusy() { return g_testIdx >= 0; }
static bool TestSetLabel(char* out, size_t n) {   // what is being photographed or recorded, for the label on the screen (overlay.inl draws it after the picture was read)
    if (g_llFile) { snprintf(out, n, "Recording light changes: %d s left", (int)std::max(0LL, (15000 - (long long)(GetTickCount64() - g_llStart) + 999) / 1000)); return true; }
    if (!TestSetBusy()) return false;
    const TestShot& s = kTestShots[g_testIdx]; bool on = strstr(s.name, "bounce") ? g_giEnable != 0 : g_emitEnable != 0;   // already switched when the label is drawn
    char what[96]; snprintf(what, sizeof what, s.label, on ? "with" : "without"); snprintf(out, n, "Picture %d of %d: %s", g_testIdx + 1, kTestShotN, what); return true;
}
static void TestDir() {
    SYSTEMTIME st; GetLocalTime(&st); char d[MAX_PATH]; snprintf(d, sizeof d, "%sScreenshots", g_dir); CreateDirectoryA(d, nullptr);
    snprintf(g_testDir, sizeof g_testDir, "%s\\test_%04d%02d%02d-%02d%02d%02d", d, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond); CreateDirectoryA(g_testDir, nullptr);
    char a[MAX_PATH], b[MAX_PATH]; snprintf(a, sizeof a, "%styrender.ini", g_dir); snprintf(b, sizeof b, "%s\\tyrender.ini", g_testDir); CopyFileA(a, b, FALSE);
}
static void TestTitle(HDC dc, const char* msg) {   // progress in the window title, restored by ABShotFrame
    HWND w = WindowFromDC(dc); if (!w) return;
    if (!g_shotTitleUntil) { g_shotWnd = w; GetWindowTextA(w, g_shotTitle, sizeof g_shotTitle); }
    char t[320]; snprintf(t, sizeof t, "%s  |  %s", g_shotTitle, msg); SetWindowTextA(w, t); g_shotTitleUntil = GetTickCount64() + 4000;
}
static void TestSetStart() { if (TestSetBusy() || g_shotPhase) return; TestDir(); g_testLive = g_userOff ? 1.0f : g_tsLive; g_testIdx = 0; g_testWait = kTestSettle; logf("[test] comparison pictures: %s", LogPath(g_testDir).c_str()); SessEvent("comparison pictures started"); }
static void LightLogStart() {
    if (g_llFile || TestSetBusy()) return; TestDir(); char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\light.csv", g_testDir);
    g_llFile = fopen(p, "w"); g_llStart = GetTickCount64(); if (!g_llFile) return;
    snprintf(p, sizeof p, "%s\\chars.csv", g_testDir); g_clFile = fopen(p, "w");
    if (g_clFile) { fprintf(g_clFile, "ms,frame,prog,texture"); static const char* N[] = {"model", "col", "dir"}; for (auto n : N) for (int i = 0; i < 16; i++) fprintf(g_clFile, ",%s%d", n, i);
        static const char* M[] = {"omniCol", "omniPos", "omniCoeff", "tint"}; for (auto n : M) for (int i = 0; i < 4; i++) fprintf(g_clFile, ",%s%d", n, i); fprintf(g_clFile, "\n"); }
    g_llRects = 0; char ini[MAX_PATH], v[64], k[16]; snprintf(ini, sizeof ini, "%styrender.ini", g_dir);
    for (int i = 0; i < 4; i++) { float* q = g_llRect[g_llRects]; snprintf(k, sizeof k, "LightRect%d", i + 1); GetPrivateProfileStringA("debug", k, "", v, sizeof v, ini);
        if (sscanf(v, "%f,%f,%f,%f", q, q + 1, q + 2, q + 3) == 4) g_llRects++; }
    fprintf(g_llFile, "ms,frame,scr_r,scr_g,scr_b,mid_r,mid_g,mid_b,fog_r,fog_g,fog_b,sky_r,sky_g,sky_b,sun_x,sun_y,sun_z,fogc_x,fogc_y,fogc_z,cam_x,cam_y,cam_z");
    for (int i = 0; i < g_llRects; i++) fprintf(g_llFile, ",r%d_r,r%d_g,r%d_b", i + 1, i + 1, i + 1);
    fprintf(g_llFile, "\n");
    logf("[test] light log: %s", LogPath(g_testDir).c_str()); SessEvent("light log started");
}
// Once per frame, after the frame is drawn and before the panel and the swap.
static void TestSetFrame(HDC dc) {
    if (g_frame % 30 == 0 && !g_llFile) { char q[MAX_PATH]; snprintf(q, sizeof q, "%styrender\\lightlog.req", g_dir); if (DeleteFileA(q)) LightLogStart(); }   // scripted start, same as the F10 button
    if (g_llFile && g_frame % 3 == 0) {
        int w = 0, h = 0; std::string px;
        if (ShotReadFrame(dc, w, h, px)) {
            double a[3] = {0, 0, 0}, m[3] = {0, 0, 0}; int na = 0, nm = 0;
            for (int y = 0; y < h; y += 8) for (int x = 0; x < w; x += 8) { const unsigned char* q = (const unsigned char*)&px[((size_t)y * w + x) * 3]; bool mid = abs(x - w / 2) < w / 12 && abs(y - h / 2) < h / 8;
                for (int c = 0; c < 3; c++) { a[c] += q[2 - c]; if (mid) m[c] += q[2 - c]; } na++; nm += mid; }
            fprintf(g_llFile, "%u,%u,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.3f,%.3f,%.3f,%.4f,%.4f,%.1f,%.1f,%.1f,%.1f", (unsigned)(GetTickCount64() - g_llStart), g_frame, a[0] / na, a[1] / na, a[2] / na, m[0] / nm, m[1] / nm, m[2] / nm,
                g_fogColour[0], g_fogColour[1], g_fogColour[2], g_ltSky[0], g_ltSky[1], g_ltSky[2], g_pbrSun[0], g_pbrSun[1], g_pbrSun[2], g_fogC[0], g_fogC[1], g_fogC[2], g_pbrCam[0], g_pbrCam[1], g_pbrCam[2]);
            for (int i = 0; i < g_llRects; i++) {
                double s[3] = {0, 0, 0}; int n = 0, x0 = (int)(g_llRect[i][0] * w / 100), x1 = (int)(g_llRect[i][2] * w / 100), y0 = (int)(g_llRect[i][1] * h / 100), y1 = (int)(g_llRect[i][3] * h / 100);
                for (int y = std::max(y0, 0); y < std::min(y1, h); y += 2) for (int x = std::max(x0, 0); x < std::min(x1, w); x += 2) { const unsigned char* q = (const unsigned char*)&px[((size_t)(h - 1 - y) * w + x) * 3]; for (int c = 0; c < 3; c++) s[c] += q[2 - c]; n++; }
                fprintf(g_llFile, ",%.2f,%.2f,%.2f", s[0] / std::max(n, 1), s[1] / std::max(n, 1), s[2] / std::max(n, 1)); }
            fprintf(g_llFile, "\n");
        }
        if (GetTickCount64() - g_llStart > 15000) { fclose(g_llFile); g_llFile = nullptr; if (g_clFile) { fclose(g_clFile); g_clFile = nullptr; } TestTitle(dc, "light log saved"); logf("[test] light log done"); }
        else TestTitle(dc, "recording light changes, walk into and out of the water");
    }
    if (!TestSetBusy()) return;
    if (g_testWait == kTestSettle) {   // values from the ini, then this picture's one change
        ReloadAllConfig(); g_abOff = false; g_tsLive = g_testLive; kTestShots[g_testIdx].apply(); PushLiveUniforms();
        char t[96]; snprintf(t, sizeof t, "picture %d of %d, please stand still", g_testIdx + 1, kTestShotN); TestTitle(dc, t);
    }
    if (g_testWait-- > 0) return;
    int w = 0, h = 0; std::string px; char out[MAX_PATH]; snprintf(out, sizeof out, "%s\\%s.png", g_testDir, kTestShots[g_testIdx].name);
    bool ok = ShotReadFrame(dc, w, h, px) && ShotWritePng(out, w, h, px);
    logf("[test] %s %s cam=%.0f,%.0f,%.0f", kTestShots[g_testIdx].name, ok ? "saved" : "FAILED", g_pbrCam[0], g_pbrCam[1], g_pbrCam[2]);
    g_testWait = kTestSettle;
    if (++g_testIdx < kTestShotN) return;
    g_testIdx = -1; ReloadAllConfig(); g_abOff = g_userOff; g_tsLive = g_userOff ? 0.0f : g_testLive; PushLiveUniforms();
    TestTitle(dc, "comparison pictures saved"); logf("[test] done"); SessEvent("comparison pictures done");
}
