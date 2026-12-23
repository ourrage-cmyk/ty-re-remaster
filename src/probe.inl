// probe.inl - names the draw that covers one point of the picture. In a captured frame (tyrender/cap.req) the scene depth at that point is read before and after
// every draw into the window; each change is logged with the draw call, program and textures. ini [debug] ProbeX, ProbeY: 0 to 1 from the bottom left, default the middle.
static std::string DrawTexName() {
    std::string s; GLuint first = g_curProg && g_curProg < 8192 ? g_progDiffUnit[g_curProg] & 31 : 0;
    for (int k = -1; k < 6; k++) { int u = k < 0 ? (int)first : k; if (!g_bound2D[u] || (k >= 0 && u == (int)first)) continue;
        auto it = g_texNameById.find(g_bound2D[u]); char b[160]; snprintf(b, sizeof b, "%s%d:%u:%s", s.empty() ? "" : " ", u, g_bound2D[u], it != g_texNameById.end() ? it->second.c_str() : "?"); s += b; }
    return s;
}
static void ProbeDraw(bool after, const char* fn) {
    if (!g_cap || g_curFBO != 0 || g_screenW < 64 || !gx.GetIntegerv || !gx.IsEnabled) return;
    typedef void(WINAPI* bb_t)(GLenum, GLuint); static bb_t bb = (bb_t)GLProc("glBindBuffer"); if (!bb) return;
    static float last = -1; static unsigned lastFrame = ~0u; if (lastFrame != g_frame) { lastFrame = g_frame; last = -1; }
    GLint pbo = 0, fb = 0; gx.GetIntegerv(0x88ED /*PIXEL_PACK_BUFFER_BINDING*/, &pbo); gx.GetIntegerv(0x8CA6, &fb); if (fb != 0) return;   // the text layer
    if (pbo) bb(0x88EB, 0);
    float d = 1; o_glReadPixels((GLint)(g_probeX * (g_screenW - 1)), (GLint)(g_probeY * (g_screenH - 1)), 1, 1, 0x1902, 0x1406, &d);
    if (pbo) bb(0x88EB, (GLuint)pbo);
    if (d != last && last >= 0) logf("[probe] depth %.6f -> %.6f %s %s prog=%u grass=%d depthcopy=%d tex=%s", last, d, after ? "by" : "BEFORE (a clear or a draw call that is not hooked)", fn, g_curProg, g_curProg < 8192 && g_progGrass[g_curProg], g_sceneDepthFrame == g_frame, DrawTexName().c_str());
    last = d;
}
