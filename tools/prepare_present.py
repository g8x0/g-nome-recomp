"""Per-game presenter adjustment; keep the pinned toolkit checkout untouched."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
source=root/'.tools/pcrecomp/runtime/present/present_win.c'
text=source.read_text()
old='|| vk == VK_F10 ||'
new='|| (vk == VK_F10 && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) ||'
if text.count(old)!=1:
    raise RuntimeError('Presenter key handling changed; review the F10 gameplay binding before building.')
text=text.replace(old,new).replace('F10 settings','Ctrl+Shift+F10 settings')
text+='\nvoid *gnome_present_game_proc(void) { return (void*)s_game_proc; }\n'
out=root/'build/present_win.c';out.parent.mkdir(exist_ok=True)
if not out.exists() or out.read_text()!=text:
    out.write_text(text)
text=(source.parent/'present_d3d.c').read_text()
start=text.index('int present_d3d_draw(')
text=text[:start]+'int gnome_gpu_display(void*,const present_frame*,int,int,int,int);\n'+text[start:]
needle='    if (!ready()) return 0;\n'
if text.count(needle)!=1:raise RuntimeError('Review native GPU presenter boundary.')
text=text.replace(needle,'    if (hw && gnome_gpu_display(hw,f,cw,ch,scale,vsync)) return 1;\n'+needle)
out=root/'build/present_d3d.c'
if not out.exists() or out.read_text()!=text:out.write_text(text)
# Multiplayer log for players' bug reports (the pinned dplay32 logs only with PCRECOMP_DPLOG set): on unless
# PCRECOMP_DPLOG=0, plus the two events a "my friend can't find my game" report needs: a search question
# reaching the host (once per address) and a connection reaching it, and the joiner's own target address.
text=(source.parent.parent/'native32/dplay32.c').read_text()
for old,new in [
    ('g_log = getenv("PCRECOMP_DPLOG") != NULL;','g_log = !getenv("PCRECOMP_DPLOG") || atoi(getenv("PCRECOMP_DPLOG")) != 0;'),
    ('#include "dplay32.h"','#include "'+(source.parent.parent/'native32/dplay32.h').as_posix()+'"'),
    ('        if (r != sizeof q || memcmp(q.tag, "PCRQ", 4)) continue;\n',
     '        if (r != sizeof q || memcmp(q.tag, "PCRQ", 4)) continue;\n'
     '        { static u_long seen[8]; static int n; int k; for (k = 0; k < n && seen[k] != from.sin_addr.s_addr; k++) ;\n'
     '          if (k == n) { if (n < 8) seen[n++] = from.sin_addr.s_addr; LOG("a player at %s is looking for games (answered: %s)\\n", inet_ntoa(from.sin_addr), g_node == 1 ? "yes" : "not hosting"); } }\n'),
    ('        SOCKET s = accept(ls, NULL, NULL);\n        if (s == INVALID_SOCKET) return 0;\n',
     '        struct sockaddr_in peer; int pl = sizeof peer;\n        SOCKET s = accept(ls, (struct sockaddr*)&peer, &pl);\n        if (s == INVALID_SOCKET) return 0;\n        LOG("connection from %s\\n", inet_ntoa(peer.sin_addr));\n'),
    ('    if (g_conn_addr[0]) ask(u, &q, g_conn_addr);\n',
     '    if (g_conn_addr[0]) ask(u, &q, g_conn_addr);\n'
     '    { static char said[256]; const char* h = getenv("PCRECOMP_DPLAY_HOST"); if (h && strcmp(said, h)) { lstrcpynA(said, h, sizeof said); LOG("looking for games at %s, port %d (and on this network)\\n", h, dp_port()); } }\n'),
]:
    if text.count(old)!=1:raise RuntimeError('Review dplay32 before building: '+old[:50])
    text=text.replace(old,new)
out=root/'build/dplay32.c'
if not out.exists() or out.read_text()!=text:out.write_text(text)
text=(source.parent/'present.c').read_text()
start=text.index('const char* present_ini(void) {')
end=text.index('\n}',start)+2
text=text[:start]+'extern const char *gnome_presentation_ini(void);\nconst char* present_ini(void) { return gnome_presentation_ini(); }'+text[end:]
out=root/'build/present.c'
if not out.exists() or out.read_text()!=text:
    out.write_text(text)

# Hardware 3D: "Stretch to fill" (GNOME_ASPECT=stretch) makes the picture the whole window, as present_fit
# does for the Original renderer when each frame carries the window's aspect (graphics.c show_bitmap).
text=(root/'.tools/pcrecomp/runtime/gpu3d/gpu3d.c').read_text()
needle='    G.pic.left = (bw - w) / 2, G.pic.top = (bh - h) / 2,'
if text.count(needle)!=1:raise RuntimeError('Review gpu3d layout() before building.')
text=text.replace(needle,'    { extern int gnome_gpu_stretch(void); if (gnome_gpu_stretch()) w = bw, h = bh; }\n'+needle)
# Blurred borders (GNOME_BLUR_BORDERS), as in the owner's FFMQ recomp: the bars beside a 4:3 picture show the
# picture shrunk to about 16x12, softened and darkened to 55%, stretched over the whole window. All on the GPU:
# each present copies the picture into a mipmapped texture; the next one draws a ~16x12 level of it first.
needle='"  float4 c = mode == 1 ? t0.Sample(s_lin, i.uv)'
if text.count(needle)!=1:raise RuntimeError('Review the gpu3d quad shader before building.')
text=text.replace(needle,'"  if (mode == 5) { float tw, th; t0.GetDimensions(tw, th); float2 d = 0.5 / float2(tw, th);\\n"\n'
    '"    float3 s = t0.Sample(s_lin, i.uv - d).rgb + t0.Sample(s_lin, i.uv + d).rgb + t0.Sample(s_lin, i.uv + float2(d.x, -d.y)).rgb + t0.Sample(s_lin, i.uv + float2(-d.x, d.y)).rgb;\\n"\n'
    '"    return float4(s * (0.55 / 4.0), 1); }\\n"\n'+needle)
needle='void gpu3d_present(const gpu3d_image* over, int key) {'
if text.count(needle)!=1:raise RuntimeError('Review gpu3d_present before building.')
text=text.replace(needle,r'''static ID3D11Texture2D* blur_t;
static ID3D11ShaderResourceView *blur_all, *blur_lvl;
static int blur_w, blur_h, blur_ok;
static int blur_on(void) {
    extern int gnome_blur_borders(void);
    return gnome_blur_borders() && G.pic.left >= 0 && G.pic.top >= 0 && G.pic.right <= G.bw && G.pic.bottom <= G.bh &&
           (G.pic.right - G.pic.left < G.bw || G.pic.bottom - G.pic.top < G.bh);
}
static void blur_draw(void) {
    if (!blur_ok || !blur_lvl) return;
    struct { float src[2], dst[2]; int mode, over, pad[2]; } cb = { { 16, 12 }, { (float)G.bw, (float)G.bh }, 5, 0, { 0, 0 } };
    void* m = map(G.cb_q, D3D11_MAP_WRITE_DISCARD);
    if (!m) return;
    memcpy(m, &cb, sizeof cb);
    unmap(G.cb_q);
    D3D11_VIEWPORT vp = { 0, 0, (float)G.bw, (float)G.bh, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(G.ctx, 1, &vp);
    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &G.bb_rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(G.ctx, G.bs_opaque, NULL, 0xFFFFFFFF);
    ID3D11DeviceContext_OMSetDepthStencilState(G.ctx, G.ds_off, 0);
    ID3D11DeviceContext_RSSetState(G.ctx, G.rs[CULL_NONE][0]);
    ID3D11DeviceContext_IASetInputLayout(G.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(G.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(G.ctx, G.vs_quad, NULL, 0);
    ID3D11DeviceContext_PSSetShader(G.ctx, G.ps_quad, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(G.ctx, 0, 1, &G.cb_q);
    ID3D11SamplerState* ss[2] = { G.s_lin, G.s_pt };
    ID3D11DeviceContext_PSSetSamplers(G.ctx, 0, 2, ss);
    ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 1, &blur_lvl);
    ID3D11DeviceContext_Draw(G.ctx, 3, 0);
    ID3D11ShaderResourceView* none = NULL;
    ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 1, &none);
}
static void blur_capture(void) {
    int w = G.pic.right - G.pic.left, h = G.pic.bottom - G.pic.top;
    if (w < 32 || h < 24) return;
    if (!blur_t || blur_w != w || blur_h != h) {
        RELEASE(blur_lvl, ID3D11ShaderResourceView);
        RELEASE(blur_all, ID3D11ShaderResourceView);
        RELEASE(blur_t, ID3D11Texture2D);
        blur_ok = 0;
        D3D11_TEXTURE2D_DESC td = { (UINT)w, (UINT)h, 0, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                    D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS };
        if (FAILED(ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &blur_t))) return;
        ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource*)blur_t, NULL, &blur_all);
        int level = 0;   /* the smallest level still about 16x12 */
        while ((h >> (level + 1)) >= 12 && (w >> (level + 1)) >= 16) level++;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd;
        memset(&vd, 0, sizeof vd);
        vd.Format = DXGI_FORMAT_B8G8R8A8_UNORM, vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        vd.Texture2D.MostDetailedMip = (UINT)level, vd.Texture2D.MipLevels = 1;
        ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource*)blur_t, &vd, &blur_lvl);
        blur_w = w, blur_h = h;
    }
    if (!blur_all || !blur_lvl) return;
    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);
    D3D11_BOX box = { (UINT)G.pic.left, (UINT)G.pic.top, 0, (UINT)G.pic.right, (UINT)G.pic.bottom, 1 };
    ID3D11DeviceContext_CopySubresourceRegion(G.ctx, (ID3D11Resource*)blur_t, 0, 0, 0, 0, (ID3D11Resource*)G.bb, 0, &box);
    ID3D11DeviceContext_GenerateMips(G.ctx, blur_all);
    blur_ok = 1;
}

'''+needle)
needle='    ID3D11DeviceContext_ClearRenderTargetView(G.ctx, G.bb_rtv, black);\n    if (G.began && G.t3d) {'
if text.count(needle)!=1:raise RuntimeError('Review gpu3d_present before building.')
text=text.replace(needle,'    ID3D11DeviceContext_ClearRenderTargetView(G.ctx, G.bb_rtv, black);\n    int blur = blur_on();\n    if (blur) blur_draw();\n    if (G.began && G.t3d) {')
needle='    if (G.shot_due) {   /* before the swap'
if text.count(needle)!=1:raise RuntimeError('Review gpu3d_present before building.')
text=text.replace(needle,'    if (blur) blur_capture(); else blur_ok = 0;\n'+needle)
# Hardware 3D lighting (native/gpu3d_light.c: shadows, glow, per-pixel fog, ambient occlusion; GNOME_SHADOWS,
# GNOME_GLOW, GNOME_FOG, GNOME_SSAO). Every 3D draw also writes the view depth and the world normal + class into
# two more targets; at the present one pass lights the 3D on its way to the picture. The module is compiled here,
# inside gpu3d.c, because it works on gpu3d's own device, targets and shaders.
for old,new in [
    ('#define RELEASE(p, kind) do { if (p) { kind##_Release(p); (p) = NULL; } } while (0)\n',
     '#define RELEASE(p, kind) do { if (p) { kind##_Release(p); (p) = NULL; } } while (0)\n'
     'static void light_targets_for(int w, int h, int ms);\nstatic void light_release_targets(void);\n'),
    ('"  float2 t2 : TEXCOORD2; noperspective float2 ta2 : TEXCOORD3;\\n"\n',
     '"  float2 t2 : TEXCOORD2; noperspective float2 ta2 : TEXCOORD3;\\n"\n"  float vz : TEXCOORD4;\\n"\n'),
    ('"  o.c = i.c; o.s = i.s; o.cf = i.c;', '"  o.vz = w;\\n"\n"  o.c = i.c; o.s = i.s; o.cf = i.c;'),
    ('"float4 ps_tl(VO i) : SV_Target {\\n"', '"float4 ps_tl_c(VO i) {\\n"'),
    ('"  return c;\\n"\n"}\\n";',
     '"  return c;\\n"\n"}\\n"\n'
     '"cbuffer LR : register(b2) { float4 lr0, lr1, lr2, lrc; };\\n"\n'
     '"struct PO { float4 c : SV_Target0; float z : SV_Target1; float4 n : SV_Target2; };\\n"\n'
     '"PO ps_tl(VO i) {\\n"\n'                                    # the world normal before any discard
     '"  PO o; float3 P = i.vz * (i.p.x * lr0.xyz + i.p.y * lr1.xyz + lr2.xyz);\\n"\n'
     '"  float3 n = cross(ddy(P), ddx(P)); float l = length(n); n = l > 1e-20 ? n / l : float3(0, 1, 0);\\n"\n'
     '"  if (dot(n, P) > 0) n = -n;\\n"\n'
     '"  o.c = ps_tl_c(i); o.z = (spad & 4) ? -i.vz : i.vz; o.n = float4(n * 0.5 + 0.5, (spad & 3) / 3.0);\\n"\n'
     '"  return o;\\n"\n"}\\n";'),
    ('cb.persp = st->perspective, cb.pad = 0;', 'cb.persp = st->perspective, cb.pad = L.cls;'),
    ('    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &G.rtv3d, G.dsv3d);\n', '    light_bind();\n'),
    ('        r->RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;\n',
     '        r->RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;\n'
     '        bd.IndependentBlendEnable = TRUE;   /* the lighting targets: written by opaque draws only */\n'
     '        bd.RenderTarget[1].RenderTargetWriteMask = bd.RenderTarget[2].RenderTargetWriteMask = on ? 0 : D3D11_COLOR_WRITE_ENABLE_ALL;\n'),
    ('D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };\n    ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &G.t3d);',
     'D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };\n    ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &G.t3d);'),
    ('        td.BindFlags = 0;\n        ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &G.t3d_res);',
     '        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;\n        ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &G.t3d_res);'),
    ('    G.w3d = w, G.h3d = h, G.ms3d = ms;\n}', '    G.w3d = w, G.h3d = h, G.ms3d = ms;\n    light_targets_for(w, h, ms);\n}'),
    ('    G.w3d = G.h3d = 0;\n}', '    G.w3d = G.h3d = 0;\n    light_release_targets();\n}'),
    ('    ID3D11DeviceContext_ClearDepthStencilView(G.ctx, G.dsv3d, D3D11_CLEAR_DEPTH, 1.0f, 0);\n    if (under',
     '    ID3D11DeviceContext_ClearDepthStencilView(G.ctx, G.dsv3d, D3D11_CLEAR_DEPTH, 1.0f, 0);\n    light_begin();\n    if (under'),
    ('/* ---- the 3D ---', '#include "'+(root/'native/gpu3d_light.c').as_posix()+'"\n\n/* ---- the 3D ---'),
    ('        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);\n        ID3D11DeviceContext_CopySubresourceRegion(G.ctx, (ID3D11Resource*)G.bb, 0, G.r3d.left, G.r3d.top, 0,\n                                                  (ID3D11Resource*)src, 0, NULL);\n',
     '        if (!light_post(src)) {\n'
     '        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);\n        ID3D11DeviceContext_CopySubresourceRegion(G.ctx, (ID3D11Resource*)G.bb, 0, G.r3d.left, G.r3d.top, 0,\n                                                  (ID3D11Resource*)src, 0, NULL);\n'
     '        }\n'),
    ('    G.began = 0;\n    {   /* a lost device', '    G.began = 0;\n    L.armed = L.frame_on = 0;\n    {   /* a lost device'),
]:
    if text.count(old)!=1:raise RuntimeError('Review gpu3d before building (lighting): '+old[:60])
    text=text.replace(old,new)
text=text.replace('#include "gpu3d.h"','#include "'+(root/'.tools/pcrecomp/runtime/gpu3d/gpu3d.h').as_posix()+'"')
out=root/'build/gpu3d.c'
if not out.exists() or out.read_text()!=text:out.write_text(text)
