/* Hardware 3D lighting: sun shadows, glow, per-pixel fog, ambient occlusion.
   Compiled inside build/gpu3d.c (tools/prepare_present.py #includes it there), because it works on gpu3d's own
   device, targets and shaders (the static G); it is not in CMakeLists' source list on its own.

   1997 G-Nome has no lights at all (no script calls a Light* extern; every model shows its ambient), and its fog
   is RenderWare's depth cue folded into the per-polygon palette level: level 23 is the texture's own colours and
   lower levels slide towards the map's fog colour (the level table's row 0 is all fog colour), so a large ground
   polygon is one fog value from edge to edge and steps as you move. Everything here is drawing only: the game's
   simulation, scripts and art are untouched, and each part has its own switch.

   How it works. Every 3D draw (gpu3d draw()) also writes two more targets beside the colour, at the same
   samples: the view depth z (the vertex's 1/rhw, perspective-interpolated) and the polygon's world normal
   (from screen derivatives of the world position, exact per triangle) with a 2-bit class
   (gpu3d_light_class: 0 sky/2D, 1 ground, 2 object, 3 glow sprite). A pixel's world position is rebuilt from
   z and its place on the target through the camera's matrix (camera+0xB0, world -> view with the view window
   folded in: screen = view size * (x/z, y/z)), so nothing per pixel has to be stored but z. At the present,
   before the 3D is copied to the picture, one pass composites it:
     shadows  GNOME_SHADOWS=1: a 2-cascade sun shadow map (4096x2048 atlas, near 0.1..10 and 10..40 units) of
              every clump drawn this scene that has height (buildings, HAWCs, vehicles, trees, pilots,
              ridges; flat ground tiles don't cast), each whole from its own geometry (rw_gpu_live.c), sampled with a 3x3 bilinear PCF (soft edges, no
              noise). They fall on the ground only: objects keep their painted shading
              (sun shading on them showed the low-poly facets of the ridges and darkened their art).
     glow     GNOME_GLOW=1: bright, saturated pixels (fire, muzzle flashes, explosions, lights; not snow) and
              the game's sprite polygons (shots, explosions) go to a half-size target whose mip chain is the
              blur; levels 1-5 are added back. The cockpit and HUD are drawn after, so they never glow.
     fog      GNOME_FOG=1: polygons are drawn at their unfogged level and the depth cue is applied per pixel
              (polygons the game didn't fog, or fogged unlike their depth, keep the game's level: a negative z
              in the depth target marks them)
              with the curve the game itself uses (fitted each scene from its own levels against depth), in
              the map's own fog colour; the sky meets it with a thin haze band at the horizon.
     ao       GNOME_SSAO=1: 12-sample normal-oriented ambient occlusion at half size, depth-aware 4x4 blur.
   GNOME_LIGHT=0 turns all four off. GNOME_LIGHT_TRACE=1 logs GPU time of these passes (timestamp queries) every
   300 presents (2: plus camera/caster checks, 3: plus an atlas read-back). For tuning: GNOME_LIGHT_SPLIT=1 shows
   the left half without the composite; GNOME_LIGHT_DEBUG=1 shadow factor, 2 class, 3 normal, 4 ao, 5 shadow atlas,
   6 world position, 7 world height. */
#include <math.h>
#include "gpu3d_light.h"

static struct {
    int shadows, glow, fog, ao, trace, ok_ms;
    int cls;                                     /* class of the draws that follow */
    int armed, frame_on;                         /* lighting for this frame (gpu3d_light_set since the last present) */
    gpu3d_light_scene sc;
    float *casters; int ncasters, caster_cap;
    /* G targets: view z, normal + class */
    ID3D11Texture2D *gz, *gn;
    ID3D11RenderTargetView *gz_rtv, *gn_rtv;
    ID3D11ShaderResourceView *gz_srv, *gn_srv;
    int gw, gh, gms;
    ID3D11ShaderResourceView *col_srv; ID3D11Resource *col_res;
    /* shadow atlas */
    ID3D11Texture2D *sm; ID3D11DepthStencilView *sm_dsv; ID3D11ShaderResourceView *sm_srv;
    ID3D11SamplerState *s_cmp, *s_clamp; ID3D11RasterizerState *rs_sm; ID3D11DepthStencilState *ds_sm;
    ID3D11Buffer *vb_sm, *cb_sm, *cb_p, *cb_lr; int vb_cap;
    ID3D11InputLayout *il_sm;
    /* ao, bloom */
    ID3D11Texture2D *ao_t[2]; ID3D11RenderTargetView *ao_rtv[2]; ID3D11ShaderResourceView *ao_srv[2];
    ID3D11Texture2D *bl_t; ID3D11RenderTargetView *bl_rtv; ID3D11ShaderResourceView *bl_srv;
    int hw, hh;
    ID3D11VertexShader *vs_full, *vs_sm;
    ID3D11PixelShader *ps_comp[2], *ps_ao[2], *ps_aob[2], *ps_bright[2];
    int made, failed;
    float lr[16];                                /* R0, R1, R2, camera: world position from target pixel and z */
    float proj[4];                               /* x/z = a*px + b, y/z = c*py + d */
    ID3D11Query *qd[4], *qa[4], *qb[4]; int qk, qn; double gpu_ms; unsigned frames;
} L;

static int light_env(const char *name, int fallback) { const char *e = getenv(name); return e && *e ? atoi(e) != 0 : fallback; }
static void light_read_env(void) {
    static int done; if (done) return; done = 1;
    L.shadows = light_env("GNOME_SHADOWS", 0); L.glow = light_env("GNOME_GLOW", 0); L.fog = light_env("GNOME_FOG", 0);
    L.ao = light_env("GNOME_SSAO", 0); { const char *e = getenv("GNOME_LIGHT_TRACE"); L.trace = e ? atoi(e) : 0; }
    if (!light_env("GNOME_LIGHT", 1)) L.shadows = L.glow = L.fog = L.ao = 0;
}
int gpu3d_light_wanted(void) { light_read_env(); return L.shadows || L.glow || L.fog || L.ao; }
int gpu3d_light_fog_pixel(void) { light_read_env(); return L.fog && !L.failed; }
int gpu3d_light_shadows(void) { light_read_env(); return L.shadows && !L.failed; }
void gpu3d_light_class(int cls) { L.cls = cls & 7; }

static const char k_light_hlsl[] =
"cbuffer P : register(b0) {\n"
"  float4 R0, R1, R2, Cam; float4 V0, V1, V2, V3; float4 Proj; float4 Sun; float4 FogC; float4 FogZ;\n"
"  float4 Off; float4 Flags; row_major float4x4 LS0; row_major float4x4 LS1; float4 Split; float4 Glow;\n"
"};\n"
"#if MS\n"
"Texture2DMS<float> gz : register(t0); Texture2DMS<float4> gn : register(t1);\n"
"float LZs(int2 p) { return gz.Load(p, 0); } float4 LN(int2 p) { return gn.Load(p, 0); }\n"
"#else\n"
"Texture2D<float> gz : register(t0); Texture2D<float4> gn : register(t1);\n"
"float LZs(int2 p) { return gz.Load(int3(p, 0)); } float4 LN(int2 p) { return gn.Load(int3(p, 0)); }\n"
"#endif\n"
"float LZ(int2 p) { return abs(LZs(p)); }\n"
"bool Fogged(int2 p) { return LZs(p) > 0; }\n"   /* negative z: the game didn't fog it (sprites, unlit, backdrops) */
"Texture2D<float4> col : register(t2);\n"
"Texture2D<float> shadow : register(t3);\n"
"Texture2D<float> aot : register(t4);\n"
"Texture2D<float4> bloom : register(t5);\n"
"SamplerComparisonState s_cmp : register(s0);\n"
"SamplerState s_lin : register(s1);\n"
"struct FV { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"FV vs_full(uint id : SV_VertexID) {\n"
"  FV o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = p; return o;\n"
"}\n"
"float3 world(float2 px, float z) { return z * (px.x * R0.xyz + px.y * R1.xyz + R2.xyz) + Cam.xyz; }\n"
"float4 toview(float3 p) { return float4(p.x * V0.xyz + p.y * V1.xyz + p.z * V2.xyz + V3.xyz, 1); }\n"
"int cls_of(float4 n) { return (int)round(n.a * 3.0); }\n"
"float pcf(float3 P, float3 N, float z) {\n"
"  int c = z < Split.x ? 0 : 1; if (z >= Split.y) return 1;\n"
"  float tex = c == 0 ? Split.z : Split.w;\n"                       /* world size of a texel */
"  float3 Q = P + N * tex * 1.5 + Sun.xyz * tex * 1.0;\n"
"  float4 s = mul(float4(Q, 1), c == 0 ? LS0 : LS1);\n"
"  float2 d = float2(1.0 / 4096.0, 1.0 / 2048.0);\n"
"  float sum = 0;\n"
"  [unroll] for (int y = -1; y <= 1; y++) [unroll] for (int x = -1; x <= 1; x++)\n"
"    sum += shadow.SampleCmpLevelZero(s_cmp, s.xy + float2(x, y) * d * 1.25, s.z - 0.0004);\n"
"  return sum / 9.0;\n"
"}\n"
/* glow: half size, the 2x2 pixels' bright parts */
"float4 ps_bright(FV i) : SV_Target {\n"
"  int2 p = int2(i.pos.xy) * 2; float3 sum = 0;\n"
"  [unroll] for (int k = 0; k < 4; k++) {\n"
"    int2 q = p + int2(k & 1, k >> 1);\n"
"    float3 c = col.Load(int3(q, 0)).rgb; int cl = cls_of(LN(q));\n"
"    float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b)), sat = hi > 0.001 ? (hi - lo) / hi : 0;\n"
"    float w = cl == 3 ? smoothstep(0.35, 0.85, hi) : 0;\n"
"    w = max(w, smoothstep(Glow.y, 1.0, hi) * smoothstep(0.35, 0.75, sat));\n"
"    if (cl == 0) w = 0;\n"
"    sum += c * w;\n"
"  }\n"
"  return float4(sum * 0.25, 1);\n"
"}\n"
/* ambient occlusion, half size */
"static const float3 K[12] = { float3(0.53,0.19,0.33), float3(-0.41,0.37,0.27), float3(0.12,-0.58,0.41), float3(-0.27,-0.31,0.16),\n"
"  float3(0.71,-0.12,0.52), float3(-0.66,-0.45,0.48), float3(0.24,0.78,0.38), float3(-0.08,0.11,0.12),\n"
"  float3(0.33,0.42,0.71), float3(-0.52,0.08,0.62), float3(0.05,-0.27,0.85), float3(0.81,0.36,0.22) };\n"
"float ps_ao(FV i) : SV_Target {\n"
"  int2 h = int2(i.pos.xy), p = h * 2; float z = LZ(p); float4 n4 = LN(p); int cl = cls_of(n4);\n"
"  if (z <= 0 || (cl != 1 && cl != 2) || z > Split.y) return 1;\n"
"  float3 P = world(float2(p) + 0.5, z), N = normalize(n4.xyz * 2 - 1);\n"
"  float a = (float)((h.x & 3) * 4 + (h.y & 3)) * 0.3927 + 0.2;\n"
"  float3 r = float3(cos(a), 0.37, sin(a));\n"
"  float3 T = normalize(r - N * dot(r, N)), B = cross(N, T);\n"
"  float rad = FogZ.w, occ = 0;\n"
"  [unroll] for (int k = 0; k < 12; k++) {\n"
"    float3 S = P + (T * K[k].x + B * K[k].y + N * K[k].z) * rad;\n"
"    float4 v = toview(S); if (v.z <= 0.1) continue;\n"
"    float2 q = float2((v.x / v.z - Proj.y) / Proj.x, (v.y / v.z - Proj.w) / Proj.z);\n"
"    if (q.x < 0 || q.y < 0 || q.x >= Off.z || q.y >= Off.w) continue;\n"
"    float zs = LZ(int2(q)); if (zs <= 0) continue;\n"
"    float d = v.z - zs;\n"
"    occ += (d > 0.02 * rad) * saturate(rad * 2.0 / max(abs(z - zs), 1e-4));\n"
"  }\n"
"  return 1 - occ / 12.0;\n"
"}\n"
"float ps_aob(FV i) : SV_Target {\n"
"  int2 h = int2(i.pos.xy); float z = LZ(h * 2), s = 0, w = 0;\n"
"  [unroll] for (int y = -1; y <= 2; y++) [unroll] for (int x = -1; x <= 2; x++) {\n"
"    int2 q = h + int2(x, y); float zq = LZ(q * 2);\n"
"    float k = 1.0 / (1e-3 + abs(zq - z) * 8.0 / max(z, 0.1)); k = min(k, 1.0);\n"
"    s += aot.Load(int3(q, 0)) * k; w += k;\n"
"  }\n"
"  return w > 0 ? s / w : 1;\n"
"}\n"
/* the composite: into the picture at the 3D's rectangle */
"float4 ps_comp(FV i) : SV_Target {\n"
"  int2 p = int2(i.pos.xy - Off.xy); float2 px = float2(p) + 0.5;\n"
"  float3 c = col.Load(int3(p, 0)).rgb;\n"
"  float z = LZ(p); float4 n4 = LN(p); int cl = cls_of(n4); bool fogged = Fogged(p);\n"
"  if (Glow.w > 0 && px.x < Off.z * 0.5) return float4(c, 1);\n"     /* GNOME_LIGHT_SPLIT: the left half as it was */
"  float fogf = 0;\n"
"  if (cl > 0 && z > 0) {\n"
"    fogf = saturate((z - FogZ.x) / max(FogZ.y - FogZ.x, 1e-3));\n"
"    float3 P = world(px, z), N = normalize(n4.xyz * 2 - 1);\n"
"    float shade = 1;\n"
"    if (Flags.x > 0 && cl == 1) {\n"                                  /* onto the ground only: objects keep their art */
"      float s = pcf(P, N, z);\n"
"      s = lerp(s, 1, saturate((z - Split.y * 0.8) / (Split.y * 0.2)));\n"
"      shade = 1 - (1 - s) * Sun.w * (1 - fogf);\n"
"    }\n"
"    float3 sc = lerp(float3(1, 1, 1), float3(shade, shade * 1.01, min(1, shade * 1.07)), 1);\n"
"    if (Flags.y > 0 && cl != 3) { float2 uv = (px * 0.5) / float2(Off.z * 0.5, Off.w * 0.5);\n"
"      float a = aot.SampleLevel(s_lin, uv, 0); sc *= lerp(1, a, Flags.w * (1 - fogf)); }\n"
"    c *= sc;\n"
"    if (FogC.w > 0 && fogged) c = lerp(c, FogC.rgb, fogf);\n"
"  } else if (FogC.w > 0) {\n"                                            /* sky: haze where it meets the fog */
"    float3 d = normalize(px.x * R0.xyz + px.y * R1.xyz + R2.xyz);\n"
"    float e = d.y; float hz = exp(-max(e, 0) * 90.0) * 0.5;\n"
"    c = lerp(c, FogC.rgb, saturate(hz));\n"
"  }\n"
"  if (Flags.z > 0) {\n"
"    float2 uv = px / Off.zw; float3 b = 0; float wsum = 0;\n"
"    [unroll] for (int l = 1; l <= 5; l++) { float w = 1.0 / (1 + l * 0.35);\n"
"      float2 t; bloom.GetDimensions(t.x, t.y); t = exp2((float)l) / t * 0.5;\n"
"      float3 s = bloom.SampleLevel(s_lin, uv + float2(t.x, t.y), l).rgb + bloom.SampleLevel(s_lin, uv - float2(t.x, t.y), l).rgb\n"
"               + bloom.SampleLevel(s_lin, uv + float2(t.x, -t.y), l).rgb + bloom.SampleLevel(s_lin, uv + float2(-t.x, t.y), l).rgb;\n"
"      b += s * 0.25 * w; wsum += w; }\n"
"    c += b / wsum * Glow.x * (1 - fogf * 0.7);\n"
"  }\n"
"  if (Glow.z > 0) {\n"                                                  /* GNOME_LIGHT_DEBUG: 1 shadow, 2 class, 3 normal, 4 ao */
"    if (Glow.z == 1) return float4((cl > 0 && z > 0) ? pcf(world(px, z), normalize(n4.xyz * 2 - 1), z).xxx : float3(0, 0, 1), 1);\n"
"    if (Glow.z == 2) return float4(cl == 1, cl == 2, cl == 3, 1);\n"
"    if (Glow.z == 3) return float4(n4.xyz, 1);\n"
"    if (Glow.z == 5) { float2 q = px / Off.zw; return float4(shadow.Load(int3(q * float2(4096, 2048), 0)).xxx, 1); }\n"
"    if (Glow.z == 6) { float3 P = world(px, z); return (cl > 0 && z > 0) ? float4(frac(P.x), frac(P.y), frac(P.z), 1) : float4(0, 0, 0, 1); }\n"
"    if (Glow.z == 7) { float3 P = world(px, z); return (cl > 0 && z > 0) ? float4(saturate(-P.y * 0.5), saturate(P.y * 0.5), frac(z / 5), 1) : float4(0, 0, 0, 1); }\n"
"    if (Glow.z == 4) return float4(aot.SampleLevel(s_lin, px / Off.zw, 0).xxx, 1);\n"
"  }\n"
"  return float4(saturate(c), 1);\n"
"}\n"
/* the shadow map: world triangles from the sun */
"cbuffer SM : register(b1) { row_major float4x4 M; };\n"
"float4 vs_sm(float3 p : POSITION) : SV_Position { return mul(float4(p, 1), M); }\n";

static void light_release_targets(void) {
    RELEASE(L.gz_rtv, ID3D11RenderTargetView); RELEASE(L.gn_rtv, ID3D11RenderTargetView);
    RELEASE(L.gz_srv, ID3D11ShaderResourceView); RELEASE(L.gn_srv, ID3D11ShaderResourceView);
    RELEASE(L.gz, ID3D11Texture2D); RELEASE(L.gn, ID3D11Texture2D);
    RELEASE(L.col_srv, ID3D11ShaderResourceView); L.col_res = NULL;
    for (int k = 0; k < 2; k++) { RELEASE(L.ao_rtv[k], ID3D11RenderTargetView); RELEASE(L.ao_srv[k], ID3D11ShaderResourceView); RELEASE(L.ao_t[k], ID3D11Texture2D); }
    RELEASE(L.bl_rtv, ID3D11RenderTargetView); RELEASE(L.bl_srv, ID3D11ShaderResourceView); RELEASE(L.bl_t, ID3D11Texture2D);
    L.gw = L.gh = L.gms = 0;
}

static ID3D11PixelShader *light_ps(compile_fn fn, const char *entry, int ms) {
    D3D_SHADER_MACRO m[2] = { { "MS", ms ? "1" : "0" }, { NULL, NULL } };
    ID3DBlob *b = NULL, *err = NULL; ID3D11PixelShader *s = NULL;
    if (FAILED(fn(k_light_hlsl, sizeof k_light_hlsl - 1, "gpu3d_light", m, NULL, entry, ms ? "ps_4_1" : "ps_4_0", 0, 0, &b, &err))) {
        fprintf(stderr, "[light] %s: %s\n", entry, err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        if (err) ID3D10Blob_Release(err); return NULL;
    }
    ID3D11Device_CreatePixelShader(G.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s);
    ID3D10Blob_Release(b); return s;
}

/* Shaders, the shadow atlas and the samplers: once. */
static int light_make(void) {
    if (L.made) return !L.failed;
    L.made = 1;
    HMODULE dc = LoadLibraryA("d3dcompiler_47.dll");
    compile_fn fn = dc ? (compile_fn)GetProcAddress(dc, "D3DCompile") : NULL;
    if (!fn) { L.failed = 1; return 0; }
    D3D_SHADER_MACRO m[2] = { { "MS", "0" }, { NULL, NULL } };
    ID3DBlob *vf = NULL, *vs = NULL, *err = NULL;
    if (FAILED(fn(k_light_hlsl, sizeof k_light_hlsl - 1, "gpu3d_light", m, NULL, "vs_full", "vs_4_0", 0, 0, &vf, &err)) ||
        FAILED(fn(k_light_hlsl, sizeof k_light_hlsl - 1, "gpu3d_light", m, NULL, "vs_sm", "vs_4_0", 0, 0, &vs, &err))) {
        fprintf(stderr, "[light] vertex shaders: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        L.failed = 1; return 0;
    }
    ID3D11Device_CreateVertexShader(G.dev, ID3D10Blob_GetBufferPointer(vf), ID3D10Blob_GetBufferSize(vf), NULL, &L.vs_full);
    ID3D11Device_CreateVertexShader(G.dev, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, &L.vs_sm);
    D3D11_INPUT_ELEMENT_DESC il = { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    ID3D11Device_CreateInputLayout(G.dev, &il, 1, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), &L.il_sm);
    ID3D10Blob_Release(vf); ID3D10Blob_Release(vs);
    for (int ms = 0; ms < 2; ms++) {   /* multisampled G targets need shader model 4.1 (feature level 10.1) */
        if (ms && ID3D11Device_GetFeatureLevel(G.dev) < D3D_FEATURE_LEVEL_10_1) break;
        L.ps_comp[ms] = light_ps(fn, "ps_comp", ms); L.ps_ao[ms] = light_ps(fn, "ps_ao", ms);
        L.ps_aob[ms] = light_ps(fn, "ps_aob", ms); L.ps_bright[ms] = light_ps(fn, "ps_bright", ms);
        if (!L.ps_comp[ms] || !L.ps_ao[ms] || !L.ps_aob[ms] || !L.ps_bright[ms]) { L.failed = 1; return 0; }
    }
    L.cb_p = buffer(512, D3D11_BIND_CONSTANT_BUFFER);
    L.cb_sm = buffer(64, D3D11_BIND_CONSTANT_BUFFER);
    L.cb_lr = buffer(64, D3D11_BIND_CONSTANT_BUFFER);
    D3D11_SAMPLER_DESC sd = { D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_BORDER,
                              D3D11_TEXTURE_ADDRESS_BORDER, 0, 1, D3D11_COMPARISON_LESS_EQUAL, { 1, 1, 1, 1 }, 0, 0 };
    ID3D11Device_CreateSamplerState(G.dev, &sd, &L.s_cmp);
    L.s_clamp = sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP, 1, D3D11_FLOAT32_MAX);
    D3D11_RASTERIZER_DESC rd = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 40, 0, 2.0f, FALSE, FALSE, FALSE, FALSE };
    ID3D11Device_CreateRasterizerState(G.dev, &rd, &L.rs_sm);
    D3D11_DEPTH_STENCIL_DESC dd = { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS };
    ID3D11Device_CreateDepthStencilState(G.dev, &dd, &L.ds_sm);
    D3D11_TEXTURE2D_DESC td = { 4096, 2048, 1, 1, DXGI_FORMAT_R32_TYPELESS, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    if (FAILED(ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &L.sm))) { L.failed = 1; return 0; }
    D3D11_DEPTH_STENCIL_VIEW_DESC dv; memset(&dv, 0, sizeof dv); dv.Format = DXGI_FORMAT_D32_FLOAT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    ID3D11Device_CreateDepthStencilView(G.dev, (ID3D11Resource *)L.sm, &dv, &L.sm_dsv);
    D3D11_SHADER_RESOURCE_VIEW_DESC sv; memset(&sv, 0, sizeof sv); sv.Format = DXGI_FORMAT_R32_FLOAT; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
    ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)L.sm, &sv, &L.sm_srv);
    D3D11_QUERY_DESC qd = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, qt = { D3D11_QUERY_TIMESTAMP, 0 };
    for (int k = 0; k < 4; k++) { ID3D11Device_CreateQuery(G.dev, &qd, &L.qd[k]); ID3D11Device_CreateQuery(G.dev, &qt, &L.qa[k]); ID3D11Device_CreateQuery(G.dev, &qt, &L.qb[k]); }
    fprintf(stderr, "[light] shadows=%d glow=%d fog=%d ao=%d\n", L.shadows, L.glow, L.fog, L.ao);
    return 1;
}

/* The G targets beside the 3D target (make_3d), at its size and samples. */
static void light_targets_for(int w, int h, int ms) {
    light_release_targets();
    if (!gpu3d_light_wanted() || w <= 0 || h <= 0 || !light_make()) return;
    UINT q = 0;
    if (ms > 1 && !L.ps_comp[1]) { fprintf(stderr, "[light] needs feature level 10.1 with MSAA: lighting off\n"); L.failed = 1; return; }
    if (ms > 1 && ((FAILED(ID3D11Device_CheckMultisampleQualityLevels(G.dev, DXGI_FORMAT_R32_FLOAT, ms, &q)) || !q) ||
                   (FAILED(ID3D11Device_CheckMultisampleQualityLevels(G.dev, DXGI_FORMAT_R10G10B10A2_UNORM, ms, &q)) || !q))) {
        fprintf(stderr, "[light] %dx MSAA has no float targets here: lighting off\n", ms); L.failed = 1; return;
    }
    D3D11_TEXTURE2D_DESC td = { (UINT)w, (UINT)h, 1, 1, DXGI_FORMAT_R32_FLOAT, { (UINT)ms, 0 }, D3D11_USAGE_DEFAULT,
                                D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &L.gz);
    td.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
    ID3D11Device_CreateTexture2D(G.dev, &td, NULL, &L.gn);
    if (!L.gz || !L.gn) { light_release_targets(); L.failed = 1; return; }
    ID3D11Device_CreateRenderTargetView(G.dev, (ID3D11Resource *)L.gz, NULL, &L.gz_rtv);
    ID3D11Device_CreateRenderTargetView(G.dev, (ID3D11Resource *)L.gn, NULL, &L.gn_rtv);
    ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)L.gz, NULL, &L.gz_srv);
    ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)L.gn, NULL, &L.gn_srv);
    L.hw = (w + 1) / 2, L.hh = (h + 1) / 2;
    D3D11_TEXTURE2D_DESC hd = { (UINT)L.hw, (UINT)L.hh, 1, 1, DXGI_FORMAT_R8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    if (L.ao) for (int k = 0; k < 2; k++) {
        ID3D11Device_CreateTexture2D(G.dev, &hd, NULL, &L.ao_t[k]);
        if (L.ao_t[k]) { ID3D11Device_CreateRenderTargetView(G.dev, (ID3D11Resource *)L.ao_t[k], NULL, &L.ao_rtv[k]);
                         ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)L.ao_t[k], NULL, &L.ao_srv[k]); }
    }
    if (L.glow) {
        hd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; hd.MipLevels = 0; hd.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ID3D11Device_CreateTexture2D(G.dev, &hd, NULL, &L.bl_t);
        if (L.bl_t) {
            D3D11_RENDER_TARGET_VIEW_DESC rv; memset(&rv, 0, sizeof rv); rv.Format = hd.Format; rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            ID3D11Device_CreateRenderTargetView(G.dev, (ID3D11Resource *)L.bl_t, &rv, &L.bl_rtv);
            ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)L.bl_t, NULL, &L.bl_srv);
        }
    }
    L.gw = w, L.gh = h, L.gms = ms;
}

static void inv3(const float m[9], float o[9]) {
    float a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
    float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g, det = a * A + b * B + c * C;
    if (fabsf(det) < 1e-12f) det = 1e-12f;
    float k = 1 / det;
    o[0] = A * k; o[1] = -(b * i - c * h) * k; o[2] = (b * f - c * e) * k;
    o[3] = B * k; o[4] = (a * i - c * g) * k;  o[5] = -(a * f - c * d) * k;
    o[6] = C * k; o[7] = -(a * h - b * g) * k; o[8] = (a * e - b * d) * k;
}

/* World position from a target pixel (px, py at pixel centres) and view z:
   P = z * (px * R0 + py * R1 + R2) + camera. gpu3d's vertex shader puts game x at NDC (x + 0.5) * xform[0] +
   xform[1]; rw_gpu_live.c puts RenderWare's view pixel s at vx + vw/2 + (s - vw/2) * wide; s = vw * x/z. */
static void light_recon(void) {
    const gpu3d_light_scene *s = &L.sc;
    float ga = 2.0f / (G.w3d * G.xform[0]), gb = (-1 - G.xform[1]) / G.xform[0] - 0.5f;
    float ha = -2.0f / (G.h3d * G.xform[2]), hb = (1 - G.xform[3]) / G.xform[2] - 0.5f;
    float a = ga / (s->wide * s->vw), b = ((gb - s->vx - s->vw * 0.5f) / s->wide + s->vw * 0.5f) / s->vw;
    float c = ha / (s->wide_y * s->vh), d = ((hb - s->vy - s->vh * 0.5f) / s->wide_y + s->vh * 0.5f) / s->vh;
    float m[9] = { s->cm[0], s->cm[1], s->cm[2], s->cm[4], s->cm[5], s->cm[6], s->cm[8], s->cm[9], s->cm[10] }, mi[9];
    inv3(m, mi);
    const float *T = s->cm + 12;
    float C[3];
    for (int k = 0; k < 3; k++) C[k] = -(T[0] * mi[k] + T[1] * mi[3 + k] + T[2] * mi[6 + k]);
    for (int k = 0; k < 3; k++) {
        L.lr[k] = a * mi[k]; L.lr[4 + k] = c * mi[3 + k]; L.lr[8 + k] = b * mi[k] + d * mi[3 + k] + mi[6 + k]; L.lr[12 + k] = C[k];
    }
    L.lr[3] = L.lr[7] = L.lr[11] = L.lr[15] = 0;
    L.proj[0] = a, L.proj[1] = b, L.proj[2] = c, L.proj[3] = d;
}

void gpu3d_light_set(const gpu3d_light_scene *s) {
    L.armed = 0;
    if (!s || !G.ok || L.failed || !gpu3d_light_wanted()) return;
    const float *keep = L.casters; int kn = L.ncasters, kc = L.caster_cap;
    L.sc = *s; L.casters = (float *)keep; L.ncasters = kn; L.caster_cap = kc;
    if (s->casters) {   /* the scene's casters, kept for replays of it */
        if (s->ncasters > L.caster_cap) { free(L.casters); L.caster_cap = s->ncasters + 4096; L.casters = (float *)malloc((size_t)L.caster_cap * 36); if (!L.casters) L.caster_cap = 0; }
        L.ncasters = L.casters ? s->ncasters : 0;
        if (L.ncasters) memcpy(L.casters, s->casters, (size_t)L.ncasters * 36);
    }
    L.sc.casters = NULL;
    L.armed = 1;
    L.cls = LIGHT_NONE;
}

/* gpu3d_begin: the G targets cleared (no world anywhere yet). */
static void light_begin(void) {
    L.frame_on = 0;
    if (!L.armed || !L.gz_rtv || G.ms3d != L.gms || G.w3d != L.gw || G.h3d != L.gh) return;
    float zero[4] = { 0, 0, 0, 0 };
    ID3D11DeviceContext_ClearRenderTargetView(G.ctx, L.gz_rtv, zero);
    ID3D11DeviceContext_ClearRenderTargetView(G.ctx, L.gn_rtv, zero);
    light_recon();
    void *m = map(L.cb_lr, D3D11_MAP_WRITE_DISCARD);
    if (m) { memcpy(m, L.lr, 64); unmap(L.cb_lr); }
    L.frame_on = 1;
}

/* draw(): the 3D target, and the G targets while lighting is on. */
static void light_bind(void) {
    if (!L.frame_on) { ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &G.rtv3d, G.dsv3d); return; }
    ID3D11RenderTargetView *rt[3] = { G.rtv3d, L.gz_rtv, L.gn_rtv };
    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 3, rt, G.dsv3d);
    ID3D11DeviceContext_PSSetConstantBuffers(G.ctx, 2, 1, &L.cb_lr);
}

static void cross3(const float a[3], const float b[3], float o[3]) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm3(float a[3]) { float l = sqrtf(dot3(a, a)); if (l > 1e-12f) a[0] /= l, a[1] /= l, a[2] /= l; }

/* Cascade k covers view z0..z1: a sphere round that slice of the view, seen from the sun, its centre snapped to
   whole texels so the shadows don't crawl as the camera moves. m: world -> clip of the atlas half; t: -> texture. */
static float light_cascade(int k, float z0, float z1, float m[16], float t[16]) {
    float pts[8][3], cen[3] = { 0, 0, 0 }, r = 0;
    for (int i = 0; i < 8; i++) {
        float px = (i & 1) ? (float)G.w3d : 0, py = (i & 2) ? (float)G.h3d : 0, z = (i & 4) ? z1 : z0;
        for (int j = 0; j < 3; j++) pts[i][j] = z * (px * L.lr[j] + py * L.lr[4 + j] + L.lr[8 + j]) + L.lr[12 + j], cen[j] += pts[i][j] / 8;
    }
    for (int i = 0; i < 8; i++) { float d[3] = { pts[i][0] - cen[0], pts[i][1] - cen[1], pts[i][2] - cen[2] }; float l = sqrtf(dot3(d, d)); if (l > r) r = l; }
    r = ceilf(r * 2) / 2;
    float f[3] = { -L.sc.sun[0], -L.sc.sun[1], -L.sc.sun[2] }, up0[3] = { 0, 1, 0 }, rt[3], up[3];
    if (fabsf(f[1]) > 0.99f) up0[1] = 0, up0[2] = 1;
    cross3(up0, f, rt); norm3(rt); cross3(f, rt, up);
    float texel = 2 * r / 2048.0f;
    float cx = floorf(dot3(cen, rt) / texel) * texel, cy = floorf(dot3(cen, up) / texel) * texel;
    float back = 60, dz = 2 * r + back, d0 = dot3(cen, f) - r - back;
    float M[16] = { rt[0] / r, up[0] / r, f[0] / dz, 0,
                    rt[1] / r, up[1] / r, f[1] / dz, 0,
                    rt[2] / r, up[2] / r, f[2] / dz, 0,
                    -cx / r, -cy / r, -d0 / dz, 1 };
    memcpy(m, M, sizeof M);
    for (int i = 0; i < 4; i++) {   /* u = x/4 + 1/4 + k/2, v = 1/2 - y/2 */
        t[i * 4 + 0] = M[i * 4 + 0] * 0.25f + M[i * 4 + 3] * (0.25f + 0.5f * k);
        t[i * 4 + 1] = -M[i * 4 + 1] * 0.5f + M[i * 4 + 3] * 0.5f;
        t[i * 4 + 2] = M[i * 4 + 2];
        t[i * 4 + 3] = M[i * 4 + 3];
    }
    return texel;
}

static void light_fullscreen(ID3D11PixelShader *ps, float x, float y, float w, float h) {
    D3D11_VIEWPORT vp = { x, y, w, h, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(G.ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(G.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(G.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(G.ctx, L.vs_full, NULL, 0);
    ID3D11DeviceContext_PSSetShader(G.ctx, ps, NULL, 0);
    ID3D11DeviceContext_Draw(G.ctx, 3, 0);
}

/* gpu3d_present: the 3D, lit, into the picture at its rectangle. 0: not this frame (copy it as it is). */
static int light_post(ID3D11Texture2D *src) {
    if (!L.frame_on) return 0;
    L.frame_on = 0;
    int ms = G.ms3d > 1;
    if (L.col_res != (ID3D11Resource *)src) {
        RELEASE(L.col_srv, ID3D11ShaderResourceView);
        if (FAILED(ID3D11Device_CreateShaderResourceView(G.dev, (ID3D11Resource *)src, NULL, &L.col_srv))) { L.col_res = NULL; return 0; }
        L.col_res = (ID3D11Resource *)src;
    }
    int qk = L.qk; L.qk = (L.qk + 1) & 3;
    if (L.trace) { ID3D11DeviceContext_Begin(G.ctx, (ID3D11Asynchronous *)L.qd[qk]); ID3D11DeviceContext_End(G.ctx, (ID3D11Asynchronous *)L.qa[qk]); }
    ID3D11ShaderResourceView *none[6] = { 0 };
    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);
    ID3D11DeviceContext_OMSetBlendState(G.ctx, G.bs_opaque, NULL, 0xFFFFFFFF);
    /* constants */
    struct { float R[16], V[16], proj[4], sun[4], fogc[4], fogz[4], off[4], flags[4], ls0[16], ls1[16], split[4], glow[4]; } cb;
    memset(&cb, 0, sizeof cb);
    memcpy(cb.R, L.lr, 64);
    for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++) cb.V[r * 4 + k] = L.sc.cm[r * 4 + k];
    memcpy(cb.proj, L.proj, 16);
    cb.sun[0] = L.sc.sun[0], cb.sun[1] = L.sc.sun[1], cb.sun[2] = L.sc.sun[2], cb.sun[3] = 0.42f;
    cb.fogc[0] = (L.sc.fog_rgb >> 16 & 255) / 255.0f, cb.fogc[1] = (L.sc.fog_rgb >> 8 & 255) / 255.0f, cb.fogc[2] = (L.sc.fog_rgb & 255) / 255.0f;
    cb.fogc[3] = (float)(L.fog && L.sc.fog_pixel);
    cb.fogz[0] = L.sc.fog_z0, cb.fogz[1] = L.sc.fog_z1, cb.fogz[3] = 0.55f;
    cb.off[0] = (float)G.r3d.left, cb.off[1] = (float)G.r3d.top, cb.off[2] = (float)G.w3d, cb.off[3] = (float)G.h3d;
    int shadows = L.shadows && L.ncasters > 0, ao = L.ao && L.ao_rtv[1], glow = L.glow && L.bl_rtv;
    cb.flags[0] = (float)shadows, cb.flags[1] = (float)ao, cb.flags[2] = (float)glow, cb.flags[3] = 0.85f;
    float sfar = L.sc.fog_z1 > 12 ? fminf(L.sc.fog_z1, 42.0f) : 40.0f, s0 = 10;
    cb.split[0] = s0, cb.split[1] = sfar;
    cb.glow[0] = 0.9f, cb.glow[1] = 0.86f; { static int dbg = -1; if (dbg < 0) { const char *e = getenv("GNOME_LIGHT_DEBUG"); dbg = e ? atoi(e) : 0; } cb.glow[2] = (float)dbg; static int split = -1; if (split < 0) split = light_env("GNOME_LIGHT_SPLIT", 0); cb.glow[3] = (float)split; }
    float m0[16], m1[16];
    if (shadows) {
        cb.split[2] = light_cascade(0, 0.1f, s0, m0, cb.ls0);
        cb.split[3] = light_cascade(1, s0, sfar, m1, cb.ls1);
        if (L.trace > 1 && L.frames == 299) {
            const float *q = L.casters;
            for (int k = 0; k < 2; k++) { const float *M = k ? m1 : m0; float o[4];
                for (int j = 0; j < 4; j++) o[j] = q[0] * M[j] + q[1] * M[4 + j] + q[2] * M[8 + j] + M[12 + j];
                fprintf(stderr, "[light] cascade %d texel %.4f: caster 0 (%.2f %.2f %.2f) -> %.3f %.3f %.3f %.3f\n", k, k ? cb.split[3] : cb.split[2], q[0], q[1], q[2], o[0], o[1], o[2], o[3]); }
        }
    }
    void *mp = map(L.cb_p, D3D11_MAP_WRITE_DISCARD);
    if (!mp) return 0;
    memcpy(mp, &cb, sizeof cb); unmap(L.cb_p);
    ID3D11DeviceContext_PSSetConstantBuffers(G.ctx, 0, 1, &L.cb_p);
    ID3D11DeviceContext_RSSetState(G.ctx, G.rs[CULL_NONE][0]);
    ID3D11DeviceContext_OMSetDepthStencilState(G.ctx, G.ds_off, 0);
    ID3D11SamplerState *ss[2] = { L.s_cmp, L.s_clamp };
    /* the shadow atlas: both cascades from the same casters */
    if (shadows) {
        size_t bytes = (size_t)L.ncasters * 36;
        if (L.ncasters > L.vb_cap) {
            RELEASE(L.vb_sm, ID3D11Buffer); L.vb_cap = L.ncasters + 8192;
            L.vb_sm = buffer((UINT)(L.vb_cap * 36), D3D11_BIND_VERTEX_BUFFER);
        }
        void *v = L.vb_sm ? map(L.vb_sm, D3D11_MAP_WRITE_DISCARD) : NULL;
        if (v) {
            memcpy(v, L.casters, bytes); unmap(L.vb_sm);
            ID3D11DeviceContext_ClearDepthStencilView(G.ctx, L.sm_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
            ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, L.sm_dsv);
            ID3D11DeviceContext_OMSetDepthStencilState(G.ctx, L.ds_sm, 0);
            ID3D11DeviceContext_RSSetState(G.ctx, L.rs_sm);
            UINT stride = 12, off = 0;
            ID3D11DeviceContext_IASetVertexBuffers(G.ctx, 0, 1, &L.vb_sm, &stride, &off);
            ID3D11DeviceContext_IASetInputLayout(G.ctx, L.il_sm);
            ID3D11DeviceContext_IASetPrimitiveTopology(G.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D11DeviceContext_VSSetShader(G.ctx, L.vs_sm, NULL, 0);
            ID3D11DeviceContext_PSSetShader(G.ctx, NULL, NULL, 0);
            ID3D11DeviceContext_VSSetConstantBuffers(G.ctx, 1, 1, &L.cb_sm);
            for (int k = 0; k < 2; k++) {
                void *c = map(L.cb_sm, D3D11_MAP_WRITE_DISCARD); if (!c) break;
                memcpy(c, k ? m1 : m0, 64); unmap(L.cb_sm);
                D3D11_VIEWPORT vp = { 2048.0f * k, 0, 2048, 2048, 0, 1 };
                ID3D11DeviceContext_RSSetViewports(G.ctx, 1, &vp);
                ID3D11DeviceContext_Draw(G.ctx, (UINT)L.ncasters * 3, 0);
            }
            ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);
            ID3D11DeviceContext_OMSetDepthStencilState(G.ctx, G.ds_off, 0);
            ID3D11DeviceContext_RSSetState(G.ctx, G.rs[CULL_NONE][0]);
            if (L.trace > 2 && L.frames == 299) {   /* read the atlas back: how much of each half got drawn */
                D3D11_TEXTURE2D_DESC sd2 = { 4096, 2048, 1, 1, DXGI_FORMAT_R32_TYPELESS, { 1, 0 }, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0 };
                ID3D11Texture2D *st = NULL;
                if (SUCCEEDED(ID3D11Device_CreateTexture2D(G.dev, &sd2, NULL, &st))) {
                    ID3D11DeviceContext_CopyResource(G.ctx, (ID3D11Resource *)st, (ID3D11Resource *)L.sm);
                    D3D11_MAPPED_SUBRESOURCE ms2;
                    if (SUCCEEDED(ID3D11DeviceContext_Map(G.ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &ms2))) {
                        long n[2] = { 0, 0 }; float lo[2] = { 2, 2 };
                        for (int y = 0; y < 2048; y++) { const float *r = (const float *)((const char *)ms2.pData + (size_t)y * ms2.RowPitch);
                            for (int x = 0; x < 4096; x++) if (r[x] < 1) { n[x >> 11]++; if (r[x] < lo[x >> 11]) lo[x >> 11] = r[x]; } }
                        fprintf(stderr, "[light] atlas drawn: near %ld texels (min %.3f), far %ld (min %.3f); il %p vs %p vb %p\n", n[0], lo[0], n[1], lo[1], (void *)L.il_sm, (void *)L.vs_sm, (void *)L.vb_sm);
                        ID3D11DeviceContext_Unmap(G.ctx, (ID3D11Resource *)st, 0);
                    }
                    ID3D11Texture2D_Release(st);
                }
            }
        } else cb.flags[0] = 0;
    }
    ID3D11ShaderResourceView *srv[6] = { L.gz_srv, L.gn_srv, L.col_srv, L.sm_srv, NULL, NULL };
    ID3D11DeviceContext_PSSetSamplers(G.ctx, 0, 2, ss);
    if (ao) {
        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &L.ao_rtv[0], NULL);
        ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 4, srv);
        light_fullscreen(L.ps_ao[ms], 0, 0, (float)L.hw, (float)L.hh);
        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &L.ao_rtv[1], NULL);
        srv[4] = L.ao_srv[0];
        ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 5, srv);
        light_fullscreen(L.ps_aob[ms], 0, 0, (float)L.hw, (float)L.hh);
        ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 6, none);
        srv[4] = L.ao_srv[1];
    }
    if (glow) {
        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &L.bl_rtv, NULL);
        ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 4, srv);
        light_fullscreen(L.ps_bright[ms], 0, 0, (float)L.hw, (float)L.hh);
        ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 0, NULL, NULL);
        ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 6, none);
        ID3D11DeviceContext_GenerateMips(G.ctx, L.bl_srv);
        srv[5] = L.bl_srv;
    }
    ID3D11DeviceContext_OMSetRenderTargets(G.ctx, 1, &G.bb_rtv, NULL);
    ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 6, srv);
    ID3D11DeviceContext_PSSetSamplers(G.ctx, 0, 2, ss);
    light_fullscreen(L.ps_comp[ms], (float)G.r3d.left, (float)G.r3d.top, (float)G.w3d, (float)G.h3d);
    ID3D11DeviceContext_PSSetShaderResources(G.ctx, 0, 6, none);
    if (L.trace) {
        ID3D11DeviceContext_End(G.ctx, (ID3D11Asynchronous *)L.qb[qk]);
        ID3D11DeviceContext_End(G.ctx, (ID3D11Asynchronous *)L.qd[qk]);
        L.qn++;
        int old = (qk + 1) & 3;   /* the oldest of the ring: three presents back */
        if (L.qn > 3) {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; UINT64 a, b;
            if (ID3D11DeviceContext_GetData(G.ctx, (ID3D11Asynchronous *)L.qd[old], &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint &&
                ID3D11DeviceContext_GetData(G.ctx, (ID3D11Asynchronous *)L.qa[old], &a, sizeof a, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
                ID3D11DeviceContext_GetData(G.ctx, (ID3D11Asynchronous *)L.qb[old], &b, sizeof b, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && dj.Frequency) {
                L.gpu_ms += (double)(b - a) * 1000.0 / (double)dj.Frequency; L.frames++;
            }
        }
        if (L.frames >= 300) {
            fprintf(stderr, "[light] gpu %.3f ms a frame (shadows %d casters %d, ao %d, glow %d, fog %d) at %dx%d x%d, fog z %.1f..%.1f\n",
                    L.gpu_ms / L.frames, shadows, L.ncasters, ao, glow, L.fog && L.sc.fog_pixel, G.w3d, G.h3d, G.ms3d, L.sc.fog_z0, L.sc.fog_z1);
            if (L.trace > 1 && L.ncasters) {
                float dmin = 1e30f; int imin = 0;
                for (int i = 0; i < L.ncasters * 3; i++) { float d = 0; for (int j = 0; j < 3; j++) d += (L.casters[i * 3 + j] - L.lr[12 + j]) * (L.casters[i * 3 + j] - L.lr[12 + j]); if (d < dmin) dmin = d, imin = i; }
                const float *q = L.casters + imin * 3;
                fprintf(stderr, "[light] cam %.2f %.2f %.2f  nearest caster %.2f %.2f %.2f (%.2f away)  view z of it %.2f\n", L.lr[12], L.lr[13], L.lr[14], q[0], q[1], q[2], sqrtf(dmin),
                        q[0] * L.sc.cm[2] + q[1] * L.sc.cm[6] + q[2] * L.sc.cm[10] + L.sc.cm[14]);
            }
            L.gpu_ms = 0; L.frames = 0;
        }
    }
    return 1;
}
