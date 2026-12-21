#include "env.h"
/* Experimental GPU drawing only: the original VM, transforms and physics remain. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "native32.h"
#include "gpu3d/gpu3d.h"
#include "present/present.h"
int present_write_bmp(const char *path,const uint32_t *px,int w,int h,int pitch); /* present_int.h */
#include "texmod.h"
#include "modelmod.h"
#include "artmod.h"
#include "gpu3d_light.h"
enum { W=640,H=480,KEY=0xFE01FD,CACHE=2048 };
static int enabled=-1,opened,in_scene,began,pending,vx,vy,vw,vh;
static unsigned frame,draws,clears;static uint32_t camera,palette[256],world[W*H],under[W*H],over[W*H];
/* Keep drawing commands, not simulation state, for paused HUD updates/resizes. */
typedef struct {unsigned count;gpu3d_vertex vertices[64];float uv2[128];gpu3d_state state;int cls;} retained_draw;
static retained_draw retained[8192];static unsigned retained_count;static int retained_valid;
static int blit_dx,blit_dy;
/* Replacement models' draws this scene (modelmod.c), kept like `retained` for replays. */
typedef struct {unsigned v0,nv,i0,ni;gpu3d_state state;} model_draw;
static gpu3d_vertex *mv;static uint16_t *mi;static size_t mv_n,mv_cap,mi_n,mi_cap;static model_draw md[8192];static unsigned md_n;
static void model_emit(const gpu3d_vertex *v,int nv,const uint16_t *idx,int ni,const gpu3d_state *st){
    gpu3d_triangles(v,nv,idx,ni,st);
    if(md_n>=8192)return;
    if(mv_n+nv>mv_cap){size_t c=(mv_n+nv)*2;void *q=realloc(mv,c*sizeof *mv);if(!q)return;mv=q;mv_cap=c;}
    if(mi_n+ni>mi_cap){size_t c=(mi_n+ni)*2;void *q=realloc(mi,c*sizeof *mi);if(!q)return;mi=q;mi_cap=c;}
    model_draw *d=&md[md_n++];d->v0=(unsigned)mv_n;d->nv=nv;d->i0=(unsigned)mi_n;d->ni=ni;d->state=*st;
    memcpy(mv+mv_n,v,nv*sizeof *v);memcpy(mi+mi_n,idx,ni*sizeof *idx);mv_n+=nv;mi_n+=ni;
}
static void model_replay(void){for(unsigned j=0;j<md_n;j++)gpu3d_triangles(mv+md[j].v0,md[j].nv,mi+md[j].i0,md[j].ni,&md[j].state);}
/* The toolkit converts 32-bit images channel by channel with a bit loop and a
   divide per pixel (gpu3d.c convert): measured 15% of gameplay samples for the
   two 640x480 images a frame. 8-bit images take a table lookup. The world's
   under layer IS palette indices, so it goes up as 8-bit (under8); the 2D frame
   is a 256-colour picture, indexed per present (index_over), 32-bit if not. */
static uint8_t under8[W*H],over8[W*H];static uint32_t over_pal[256];
static DWORD started; /* first present: the clock for PRESENT_SHOT_AT and traces */
/* Render-only enhancements (no effect on simulation, scripts or timing):
   GNOME_GPU_PERSPECTIVE=1 (default) perspective-corrects every textured polygon;
   the 1997 rasterizer used affine mapping on all but the largest, which warps
   visibly at modern resolutions. 0 keeps the original per-polygon choice.
   GNOME_GPU_DETAIL=1 (default) adds a fine detail texture to the large terrain
   polygons, which otherwise stretch 128x128 textures across the screen. It
   averages to neutral grey, so mipmapping fades it out with distance. */
/* GNOME_BOT_FEED=1 (test tooling only): publish, per finished scene, where the
   team-coloured units (textures with 2+ stacked frames) and small sprite
   polygons (mode 9: shots, explosions, smoke) are on screen, in 640x480 game
   coordinates, through shared memory Local\GNomeBotFeed (seqlock: seq is odd
   while being written). tools/gnome_bot.py steers with it. Reads only. */
typedef struct {volatile uint32_t seq;uint32_t frame,state,units,sprites,polys;float cx,cy,x0,y0,x1,y1,area,depth;int32_t vx,vy,vw,vh;} bot_feed;
static bot_feed *feed;static int feed_tried;
static struct {unsigned units,sprites;float sx,sy,sw,x0,y0,x1,y1,depth;} acc;
static void feed_reset(void){memset(&acc,0,sizeof acc);acc.x0=acc.y0=1e9f;acc.x1=acc.y1=-1e9f;acc.depth=1;}
static void feed_poly(const gpu3d_vertex *v,unsigned n,int unit,int sprite){
    if(sprite)acc.sprites++;
    if(!unit)return;acc.units++;
    for(unsigned i=0;i<n;i++){
        float x=v[i].sx,y=v[i].sy;if(x<acc.x0)acc.x0=x;if(x>acc.x1)acc.x1=x;if(y<acc.y0)acc.y0=y;if(y>acc.y1)acc.y1=y;if(v[i].sz<acc.depth)acc.depth=v[i].sz;
    }
    /* area-weighted centroid of the polygon fan */
    for(unsigned i=1;i+1<n;i++){float a=fabsf((v[i].sx-v[0].sx)*(v[i+1].sy-v[0].sy)-(v[i+1].sx-v[0].sx)*(v[i].sy-v[0].sy))*0.5f;
        acc.sx+=a*(v[0].sx+v[i].sx+v[i+1].sx)/3;acc.sy+=a*(v[0].sy+v[i].sy+v[i+1].sy)/3;acc.sw+=a;}
}
static void feed_publish(unsigned polys){
    if(!feed&&!feed_tried){feed_tried=1;const char *e=getenv("GNOME_BOT_FEED");if(e&&atoi(e)){
        HANDLE m=CreateFileMappingA(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(bot_feed),"Local\\GNomeBotFeed");
        if(m)feed=(bot_feed*)MapViewOfFile(m,FILE_MAP_ALL_ACCESS,0,0,sizeof(bot_feed));}}
    if(!feed)return;
    feed->seq++;MemoryBarrier();
    feed->frame=frame;feed->state=MEM16(0x1013CF40);feed->units=acc.units;feed->sprites=acc.sprites;feed->polys=polys;
    feed->cx=acc.sw>0?acc.sx/acc.sw:-1;feed->cy=acc.sw>0?acc.sy/acc.sw:-1;feed->area=acc.sw;
    feed->x0=acc.x0;feed->y0=acc.y0;feed->x1=acc.x1;feed->y1=acc.y1;feed->depth=acc.depth;feed->vx=vx;feed->vy=vy;feed->vw=vw;feed->vh=vh;
    MemoryBarrier();feed->seq++;
}
static int env_flag(const char *name,int fallback){const char *e=getenv(name);return e&&*e?atoi(e)!=0:fallback;}
static int perspective_all=-1,detail_on=-1;static gpu3d_tex *detail_tex;
enum { DETAIL=256 };
static gpu3d_tex *detail_texture(void){
    if(detail_tex)return detail_tex;
    static uint8_t px[DETAIL*DETAIL];static uint32_t gray[256];
    for(int i=0;i<256;i++)gray[i]=(uint32_t)i*0x010101u;
    /* Tileable multi-octave value noise weighted to fine grain, mean 128. */
    static float acc[DETAIL*DETAIL];memset(acc,0,sizeof acc);
    uint32_t seed=0x6E6F6D65u;float amp=1,total=0;
    for(int cell=8;cell<=DETAIL;cell*=2){
        int n=cell;float *lat=malloc(sizeof(float)*n*n);
        for(int i=0;i<n*n;i++){seed=seed*1664525u+1013904223u;lat[i]=((seed>>8)&0xFFFF)/32767.5f-1;}
        float step=(float)n/DETAIL;
        for(int y=0;y<DETAIL;y++)for(int x=0;x<DETAIL;x++){
            float fx=x*step,fy=y*step;int x0=(int)fx,y0=(int)fy;float tx=fx-x0,ty=fy-y0;
            tx=tx*tx*(3-2*tx);ty=ty*ty*(3-2*ty);int x1=(x0+1)%n,y1=(y0+1)%n;
            float a=lat[y0*n+x0]+(lat[y0*n+x1]-lat[y0*n+x0])*tx,b=lat[y1*n+x0]+(lat[y1*n+x1]-lat[y1*n+x0])*tx;
            acc[y*DETAIL+x]+=amp*(a+(b-a)*ty);
        }
        free(lat);total+=amp;amp*=0.85f;
    }
    for(int i=0;i<DETAIL*DETAIL;i++){int v=(int)lroundf(128+acc[i]/total*110);px[i]=(uint8_t)(v<0?0:v>255?255:v);}
    gpu3d_image img={.bits=px,.w=DETAIL,.h=DETAIL,.pitch=DETAIL,.bpp=8,.pal=gray};
    gpu3d_texture(&detail_tex,1,&img);return detail_tex;
}
/* Polygons the GPU path declined this scene; the original rasterizer drew them. */
static unsigned fallbacks,fallbacks_total;
static int skip_cached=-1,trace_cached=-1;
/* GNOME_GPU_TRACE=1: one stderr line per scene and per present, for diagnosis. */
static int tracing(void){if(trace_cached<0)trace_cached=getenv("GNOME_GPU_TRACE")&&atoi(getenv("GNOME_GPU_TRACE"))!=0;return trace_cached;}
static int skip_software(void){if(skip_cached<0){const char *e=getenv("GNOME_GPU3D_SKIP_SOFTWARE");skip_cached=e&&atoi(e)!=0;}return skip_cached;}
/* The view may sit partly past the 640x480 surface (a full-width view with a
   learned one-pixel GDI offset); GDI clips there, so these copies clip too. */
static int clip_w(int x,int w){return x>=W?0:x+w>W?W-x:w;}
static int clip_h(int y,int h){return y>=H?0:y+h>H?H-y:h;}
static struct {uint32_t texture,pixels,hash,tint;int level,dumped,shadow;unsigned used,version;uint64_t th;gpu3d_tex *gpu,*repl;} cache[CACHE];
static unsigned palette_steady; /* scenes the palette has not changed for (export waits for it: a mission's first scene has an unset, black palette) */
/* Is guest memory [p, p+n) committed and readable? Called for every polygon and vertex, so the answers are kept
   per region (a few, most recent first) for one frame: VirtualQuery per call was 40% of the game thread's time on
   Hardware 3D (profiled 2026-12-13). readable_frame() forgets them at each present, so a region freed between
   frames is queried again. */
enum{READ_CACHE=8};static struct{uintptr_t lo,hi;}read_cache[READ_CACHE];static unsigned read_next;
static void readable_frame(void){memset(read_cache,0,sizeof read_cache);}
static int readable(uint32_t p,size_t n){
    if(!p)return 0;uintptr_t lo=p,hi=(uintptr_t)p+n;
    for(unsigned i=0;i<READ_CACHE;i++)if(lo>=read_cache[i].lo&&hi<=read_cache[i].hi&&read_cache[i].hi)return 1;
    MEMORY_BASIC_INFORMATION m;if(VirtualQuery((void*)(uintptr_t)p,&m,sizeof m)!=sizeof m||m.State!=MEM_COMMIT||(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
    uintptr_t end=(uintptr_t)m.BaseAddress+m.RegionSize;if(hi>end)return 0;
    read_cache[read_next].lo=(uintptr_t)m.BaseAddress;read_cache[read_next].hi=end;read_next=(read_next+1)%READ_CACHE;return 1;
}
static float real(uint32_t p){float f;memcpy(&f,(void*)(uintptr_t)p,4);return f;}
static int active(void){if(enabled<0)enabled=getenv("GNOME_GPU3D")&&atoi(getenv("GNOME_GPU3D"))!=0;return enabled;}
int gnome_gpu_live_on(void){return active()&&opened;}
/* GNOME_BLUR_BORDERS=1: the bars beside a 4:3 picture show a soft, darkened blur of it (gpu3d, both renderers). */
int gnome_gpu_stretch(void);
int gnome_blur_borders(void){static int on=-1;if(on<0){const char *e=getenv("GNOME_BLUR_BORDERS");on=e&&atoi(e)&&!gnome_gpu_stretch();}return on;}
int gnome_gpu_stretch(void){static int on=-1;if(on<0){const char *e=getenv("GNOME_ASPECT");on=e&&!_stricmp(e,"stretch");}return on;}
/* Hor+ (widescreen.c): this scene's widening; RenderWare projected it squeezed by this much. */
static float wide=1,wide_y=1;float gnome_widescreen_k(void);float gnome_widescreen_ky(void);
static void retain(const gpu3d_vertex *v,unsigned n,const gpu3d_state *state);
/* Hor+ sky: the camera's backdrop (camera+0x94, an 8-bit panorama that wraps through 360 degrees; placed at
   +0x98/+0x9C, scrolled by +0xA8/+0xAC) drawn at the game's 1:1 pixels across the whole wide target, as
   RenderWare blits it into the 4:3 view: its top row repeats above it, the back colour fills below it. */
static gpu3d_tex *sky_tex;
/* Lighting (gpu3d_light.c: GNOME_SHADOWS, GNOME_GLOW, GNOME_FOG, GNOME_SSAO). What this file gives it:
   - each draw's class (ground: the plain rasterizers; object: the z-buffered ones; glow: sprite polygons, mode 9),
     kept with the retained draws so replays are lit alike;
   - the camera (camera+0xB0), the view rectangle and Hor+ widening, so a pixel's world position can be rebuilt
     from its depth;
   - the sun: 1997 G-Nome has no light at all, so the sun is ours, fixed in the world (GNOME_SUN=azimuth,elevation
     in degrees; default 215,40: shadows fall to the north-east, about 1.2x an object's height long);
   - the fog: the map's colour is the level table's row 0; the curve is fitted each scene from the game's own
     levels against depth (level 23 is unfogged, 0 all fog colour; RenderWare's depth cue is linear in view z).
     With GNOME_FOG a lit polygon's level is divided by (1 - fog at its depth), its shade without the fog,
     and the fog is applied per pixel instead;
   - the shadow casters: every clump drawn this scene that has height is emitted whole, in world space, from
     its own geometry (clump+0x88 vertices, +0x98 polygons, +0 local-to-world; layouts in modelmod.c), so a
     clipped or half-visible object still casts its whole shadow. A clump seen in the last 3 s that is now outside
     the view keeps casting (a building just behind you still shades the ground in front); one inside the view
     that wasn't drawn is gone and casts nothing. */
static int cur_cls;
static void set_class(int c){cur_cls=c;gpu3d_light_class(c);}
static gpu3d_light_scene light_sc;static int light_on=-1;
static float sun_dir[3];
static float fog_z0=-1,fog_z1=-1;static double fz[5];          /* fit sums: n, z, f, zz, zf */
enum{MATS=1024};static struct{uint32_t m;int base;}mat_base[MATS];
static int material_base(uint32_t m){unsigned h=(m>>3)*2654435761u>>22;for(unsigned k=0;k<MATS;k++){unsigned i=(h+k)&(MATS-1);if(mat_base[i].m==m)return mat_base[i].base;if(!mat_base[i].m)return -1;}return -1;}
static void material_learn(uint32_t m,int level){unsigned h=(m>>3)*2654435761u>>22;for(unsigned k=0;k<MATS;k++){unsigned i=(h+k)&(MATS-1);
    if(mat_base[i].m==m){if(level>mat_base[i].base)mat_base[i].base=level;return;}if(!mat_base[i].m){mat_base[i].m=m;mat_base[i].base=level;return;}}}
enum{CLUMPS=2048};
typedef struct{uint32_t c,cont,arr,nv,np;unsigned seen,checked;float *tri;int ntri;float rad;int ok,flat;} caster_clump;
static caster_clump cl[CLUMPS];static unsigned cl_n,cl_last;
static float *cast;static int cast_n,cast_cap;
static int caster_geometry(caster_clump *e);
/* The polygon's clump, seen this scene: LIGHT_GROUND if it is flat (ground tiles, the game's own shadows, roads),
   LIGHT_OBJECT if it has height (buildings, units, trees, ridges: they cast). Which rasterizer set draws a clump
   doesn't say: on the snow map buildings and rocks come through the plain set (painter's order). */
static int clump_class(uint32_t c){
    caster_clump *e=NULL;
    if(cl_last<cl_n&&cl[cl_last].c==c)e=&cl[cl_last];
    else for(unsigned i=0;i<cl_n;i++)if(cl[i].c==c){e=&cl[i];cl_last=i;break;}
    if(!e){if(cl_n>=CLUMPS||!readable(c,0x180))return LIGHT_GROUND;e=&cl[cl_n];memset(e,0,sizeof *e);e->c=c;e->checked=frame-1;cl_last=cl_n++;}
    e->seen=frame;
    if(e->checked!=frame){e->checked=frame;e->ok=caster_geometry(e)&&e->ntri;}
    return e->ok&&!e->flat?LIGHT_OBJECT:LIGHT_GROUND;
}
/* The clump's triangles in its own space, read again when its containers change (a freed clump's memory can
   hold another). 0 if it can't be read. */
static int caster_geometry(caster_clump *e){
    uint32_t c=e->c,cont=MEM32(c+0x88),arr=MEM32(c+0x98),np=MEM32(c+0x94);
    if(!readable(cont,12)||!readable(arr,8))return 0;
    uint32_t nv=MEM32(cont+8);if(nv<=8||nv>200000||np>100000||MEM32(arr)!=np||!readable(arr+8,np*4))return 0;nv-=8;
    if(e->tri&&e->cont==cont&&e->arr==arr&&e->nv==nv&&e->np==np)return 1;
    free(e->tri);e->tri=NULL;e->ntri=0;e->cont=cont;e->arr=arr;e->nv=nv;e->np=np;e->rad=0;e->flat=1;
    if(!readable(cont+0x0C+8*0x5C,nv*0x5C))return 0;
    int n=0;for(uint32_t k=0;k<np;k++){uint32_t q=MEM32(arr+8+k*4);if(!readable(q,0x40))return 0;unsigned s=MEM8(q+0x3A);if(s<3||s>64)return 0;n+=s-2;}
    if(!n||!(e->tri=malloc((size_t)n*36)))return 0;
    for(uint32_t k=0;k<np;k++){uint32_t q=MEM32(arr+8+k*4);unsigned s=MEM8(q+0x3A);if(!readable(q+0x3C,s*4))return 0;
        uint32_t v0=MEM32(q+0x3C);
        for(unsigned j=1;j+1<s;j++){uint32_t vv[3]={v0,MEM32(q+0x3C+j*4),MEM32(q+0x3C+(j+1)*4)};float *o=e->tri+e->ntri*9;
            for(int i=0;i<3;i++){if(!readable(vv[i],12))return 0;for(int a=0;a<3;a++){o[i*3+a]=real(vv[i]+a*4);if(!isfinite(o[i*3+a]))return 0;}
                float r=sqrtf(o[i*3]*o[i*3]+o[i*3+1]*o[i*3+1]+o[i*3+2]*o[i*3+2]);if(r>e->rad)e->rad=r;}
            e->ntri++;}}
    float lo[3]={1e30f,1e30f,1e30f},hi[3]={-1e30f,-1e30f,-1e30f};
    for(int k=0;k<e->ntri*3;k++)for(int a=0;a<3;a++){float v=e->tri[k*3+a];if(v<lo[a])lo[a]=v;if(v>hi[a])hi[a]=v;}
    float ext=fmaxf(hi[0]-lo[0],hi[2]-lo[2]);e->flat=hi[1]-lo[1]<=0.05f*ext+1e-4f;   /* ground tiles: 12x12 with dents of 0.28 at most */
    return 1;
}
static void casters_build(void){
    cast_n=0;if(!gpu3d_light_shadows())return;
    const float *cm=light_sc.cm;unsigned keep=0;
    for(unsigned i=0;i<cl_n;i++){caster_clump *e=&cl[i];
        if(frame-e->seen>180||!readable(e->c,0x180)){free(e->tri);continue;}   /* forgotten */
        cl[keep]=*e;e=&cl[keep++];
        if(e->checked!=frame){e->checked=frame;e->ok=caster_geometry(e)&&e->ntri;}
        if(!e->ok||e->flat)continue;
        float M[16];int ok=1;for(int k=0;k<16;k++){M[k]=real(e->c+k*4);if(!isfinite(M[k]))ok=0;}
        if(!ok)continue;
        if(e->seen!=frame){   /* not drawn this scene: only if it is out of the view */
            float x=M[12]*cm[0]+M[13]*cm[4]+M[14]*cm[8]+cm[12],y=M[12]*cm[1]+M[13]*cm[5]+M[14]*cm[9]+cm[13],z=M[12]*cm[2]+M[13]*cm[6]+M[14]*cm[10]+cm[14];
            float sc=sqrtf(M[0]*M[0]+M[1]*M[1]+M[2]*M[2]),r=e->rad*(sc>0?sc:1)*1.6f+0.5f;
            if(z>r&&x/z>r/z&&x/z<1-r/z&&y/z>r/z&&y/z<1-r/z)continue;
        }
        if(cast_n+e->ntri>cast_cap){int c=(cast_n+e->ntri)*2;float *q=realloc(cast,(size_t)c*36);if(!q)continue;cast=q;cast_cap=c;}
        float *o=cast+cast_n*9;const float *s=e->tri;
        for(int k=0;k<e->ntri*3;k++,s+=3,o+=3)for(int a=0;a<3;a++)o[a]=s[0]*M[a]+s[1]*M[4+a]+s[2]*M[8+a]+M[12+a];
        cast_n+=e->ntri;
    }
    if(keep<cl_n)memset(&cl[keep],0,(cl_n-keep)*sizeof cl[0]);
    cl_n=keep;cl_last=0;
}
static void light_scene_begin(void){
    if(light_on<0){light_on=gpu3d_light_wanted();
        float az=215,el=40;const char *e=getenv("GNOME_SUN");if(e&&*e)sscanf(e,"%f,%f",&az,&el);
        az*=3.14159265f/180;el*=3.14159265f/180;sun_dir[0]=cosf(el)*sinf(az);sun_dir[1]=sinf(el);sun_dir[2]=cosf(el)*cosf(az);}
    if(!light_on)return;
    for(int k=0;k<16;k++)light_sc.cm[k]=real(camera+0xB0+k*4);
    light_sc.vx=(float)vx;light_sc.vy=(float)vy;light_sc.vw=(float)vw;light_sc.vh=(float)vh;light_sc.wide=wide;light_sc.wide_y=wide_y;
    memcpy(light_sc.sun,sun_dir,sizeof sun_dir);
    uint32_t lut=MEM32(0x10849290);light_sc.fog_rgb=readable(lut,256)?palette[MEM8(lut+1)]&0xFFFFFF:0;
    if(fog_z0<0){float far_=real(camera+0x70);if(!(far_>1&&far_<10000))far_=50;fog_z0=far_*0.4f;fog_z1=far_*0.98f;}
    light_sc.fog_z0=fog_z0;light_sc.fog_z1=fog_z1;light_sc.fog_pixel=gpu3d_light_fog_pixel();
    light_sc.casters=NULL;light_sc.ncasters=0;
    memset(fz,0,sizeof fz);
    gpu3d_light_set(&light_sc);set_class(LIGHT_NONE);
}
static void light_scene_end(void){
    if(!light_on)return;
    /* the depth cue's line, f = (z - z0) / (z1 - z0), from this scene's fogged polygons; smoothed over scenes */
    double n=fz[0],var=n*fz[3]-fz[1]*fz[1];
    if(n>=12&&var>1e-3*n*n){double b=(n*fz[4]-fz[1]*fz[2])/var,a=(fz[2]-b*fz[1])/n;
        if(b>0.005){double z0=-a/b,z1=(1-a)/b;if(z0>-5&&z1>z0+3&&z1<1000){fog_z0+=(float)(z0-fog_z0)*0.2f;fog_z1+=(float)(z1-fog_z1)*0.2f;}}}
    light_sc.fog_z0=fog_z0;light_sc.fog_z1=fog_z1;
    casters_build();light_sc.casters=cast;light_sc.ncasters=cast_n;
    gpu3d_light_set(&light_sc);light_sc.casters=NULL;light_sc.ncasters=0;
}
static void sky_quad(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,gpu3d_tex *t,uint32_t color){
    gpu3d_vertex q[4]={{x0,y0,0.99999f,1,color,0,u0,v0},{x1,y0,0.99999f,1,color,0,u1,v0},{x1,y1,0.99999f,1,color,0,u1,v1},{x0,y1,0.99999f,1,color,0,u0,v1}};
    uint16_t idx[6]={0,1,2,0,2,3};
    gpu3d_state st={.tex=t,.linear=1,.texop=t?1:0,.cull=1};
    set_class(LIGHT_NONE);gpu3d_triangles(q,4,idx,6,&st);draws++;retain(q,4,&st);
}
static void wide_sky(void){
    uint32_t b=MEM32(camera+0x94);if(!readable(b,24))return;
    uint32_t bits=MEM32(b);int bw=MEM32(b+4),bh=MEM32(b+8),bd=MEM32(b+12),bp=MEM32(b+16);
    if(bd!=8||bw<16||bh<1||bp<bw||bw>8192||bh>8192||!readable(bits,(unsigned)bp*bh))return;
    static uint32_t key;uint32_t h=2166136261u^bits;for(int i=0;i<256;i++)h=(h^palette[i])*16777619u;
    for(unsigned i=0;i<(unsigned)bp*bh;i+=97)h=(h^MEM8(bits+i))*16777619u;
    if(!sky_tex||h!=key){key=h;gpu3d_image img={.bits=(const void*)(uintptr_t)bits,.w=bw,.h=bh,.pitch=bp,.bpp=8,.pal=palette};gpu3d_texture(&sky_tex,h|1,&img);}
    /* RenderWare's blit (0x1040A87B) starts each row at source column offset mod width: column = x - rect.x + offset. */
    const int sign=1;
    int rx=(int32_t)MEM32(camera+0x98),ry=(int32_t)MEM32(camera+0x9C),ox=(int32_t)MEM32(camera+0xA8),oy=(int32_t)MEM32(camera+0xAC);
    float x0=-(float)W,x1=2.0f*W,top=(float)(vy+ry),bottom=top+bh;
    float u0=(x0-vx-rx+sign*ox)/bw,u1=(x1-vx-rx+sign*ox)/bw,vo=(float)(sign*oy)/bh;
    sky_quad(x0,-(float)H,x1,top,u0,vo+0.5f/bh,u1,vo+0.5f/bh,sky_tex,0xFFFFFFFF);
    sky_quad(x0,top,x1,bottom,u0,vo,u1,vo+1,sky_tex,0xFFFFFFFF);
    int by=vy+vh-1;if(by>=H)by=H-1;uint32_t floor=palette[under8[by*W+vx+vw/2]]&0xFFFFFF;
    sky_quad(x0,bottom,x1,2.0f*H,0,0,0,0,NULL,0xFF000000u|floor);
}
static int last_slot=-1;   /* the cache slot texture() last returned, for gnome_gpu_live_texture */
/* GNOME_HARD_SHADOWS=0 (launcher: Graphics > The game's own shadows, off): with soft shadows on, the 1997 black
   shadow shapes under units and buildings (polygons textured with BLACKMAP.BMP, nothing else uses it) are not drawn, so
   only the sun's soft shadows remain (asked for by DarkShadowRage, 2026-12-15). Hardware 3D only. */
static int hide_hard_shadows(void){static int v=-1;if(v<0){const char *e=getenv("GNOME_HARD_SHADOWS");v=e&&*e&&atoi(e)==0;
    if(v)fprintf(stderr,"[light] the game's own black shadows are hidden\n");}return v;}
static gpu3d_tex *texture(uint32_t t,int level,uint32_t *tint){
    if(!readable(t,24))return NULL;uint32_t r=MEM32(t+20);if(!readable(r,20)||MEM32(r+12)!=8)return NULL;
    unsigned w=MEM32(r+4),h=MEM32(r+8),pitch=MEM32(r+16),pixels=MEM32(t+4),frames=MEM32(t+8);
    if(frames>0&&frames<=256&&h%frames==0)h/=frames;
    if(!w||w>1024||!h||h>1024||pitch<w||pitch>4096||!readable(pixels,pitch*h))return NULL;
    int slot=-1,oldest=0;for(int i=0;i<CACHE;i++){if(cache[i].texture==t&&cache[i].level==level&&cache[i].pixels==pixels){slot=i;break;}if(cache[i].used<cache[oldest].used)oldest=i;}
    if(slot<0){slot=oldest;if(cache[slot].used==frame)return NULL;gpu3d_texture_free(&cache[slot].gpu);memset(&cache[slot],0,sizeof cache[slot]);cache[slot].texture=t;cache[slot].level=level;}
    {static unsigned gen;unsigned g=gnome_texmod_generation();if(g!=gen){gen=g;for(int i=0;i<CACHE;i++)cache[i].hash=0,cache[i].dumped=0;}}
    if(cache[slot].used!=frame){
        uint32_t colors[256],lut=MEM32(0x10849290),hash=2166136261u;
        if(level>=0&&!readable(lut+level*256,256))return NULL;
        for(int i=0;i<256;i++){colors[i]=palette[level<0?i:MEM8(lut+level*256+i)];hash=(hash^colors[i])*16777619u;}
        for(unsigned i=0;i<pitch*h;i++)hash=(hash^MEM8(pixels+i))*16777619u;
        if(hash!=cache[slot].hash||pixels!=cache[slot].pixels||!(cache[slot].gpu||cache[slot].repl)){
            const uint8_t *px=(const uint8_t*)(uintptr_t)pixels;
            cache[slot].repl=NULL;cache[slot].tint=0xFFFFFFFFu;
            {   /* the game's own shadow, BLACKMAP.BMP: 128 x 128, every texel palette index 181 (whatever the palette is
                   doing: it fades in at the start of a mission) */
                int all=w==128&&h==128;for(unsigned y=0;y<h&&all;y++)for(unsigned x=0;x<w;x++)if(px[y*pitch+x]!=181){all=0;break;}
                cache[slot].shadow=all;}
            if(gnome_texmod_wanted()||gnome_model_wanted()){   /* names also let replacement models find their textures */
                /* Texture modding (texmod.c): export, and a replacement drawn
                   at its own size. The game lights a polygon by remapping the
                   palette (level); a replacement gets that lighting as a tint,
                   the shaded/unshaded colour ratio over this texture's texels. */
                uint64_t th=gnome_texmod_hash(px,w,h,pitch);cache[slot].th=th;
                {static int lut_dumped;if(!lut_dumped&&readable(lut,32*256)){lut_dumped=1;gnome_texmod_dump_raw("_palette.bin",palette,sizeof palette);gnome_texmod_dump_raw("_shade-levels.bin",(void*)(uintptr_t)lut,32*256);}}
                if((cache[slot].repl=gnome_texmod_replacement(th))!=NULL&&level>=0){
                    double s0[3]={0},s1[3]={0};
                    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){uint8_t v=px[y*pitch+x];if(!v)continue;
                        uint32_t b=palette[v],c=colors[v];for(int k=0;k<3;k++){s0[k]+=b>>(16-8*k)&255;s1[k]+=c>>(16-8*k)&255;}}
                    uint32_t tc=0xFF000000u;
                    for(int k=0;k<3;k++){double f=s0[k]>0?s1[k]/s0[k]:1;int q=(int)(f*255+0.5);tc|=(uint32_t)(q>255?255:q<0?0:q)<<(16-8*k);}
                    cache[slot].tint=tc;
                }
            }
            if(!cache[slot].repl){
                gpu3d_image img={.bits=(void*)(uintptr_t)pixels,.w=w,.h=h,.pitch=pitch,.bpp=8,.pal=colors,.keyed=1,.key_lo=0,.key_hi=0};
                gpu3d_texture(&cache[slot].gpu,++cache[slot].version,&img);
            }
            cache[slot].hash=hash;cache[slot].pixels=pixels;
        }
        if(cache[slot].th&&!cache[slot].dumped&&palette_steady>=2){
            gnome_texmod_dump(cache[slot].th,(const uint8_t*)(uintptr_t)pixels,w,h,pitch,palette);cache[slot].dumped=1;}
        cache[slot].used=frame;
    }
    *tint=cache[slot].tint;last_slot=slot;
    return cache[slot].repl?cache[slot].repl:cache[slot].gpu;
}
/* For replacement models (modelmod.c): a game texture as it is now, unshaded (the model is lit
   by its vertices), or its texture-pack replacement; *name is its texture name (0 if unknown). */
gpu3d_tex *gnome_gpu_live_texture(uint32_t t,uint64_t *name){
    uint32_t tint;last_slot=-1;gpu3d_tex *g=texture(t,-1,&tint);
    *name=g&&last_slot>=0?cache[last_slot].th:0;return g;
}
void gnome_gpu_live_begin(uint32_t c){
    if(tracing())fprintf(stderr,"[gpu-trace] t=%lu begin camera=%08X main=%08X state=%u\n",GetTickCount(),c,MEM32(0x1013CF58),MEM16(0x1013CF40));
    in_scene=0;if(!active()||!opened||c!=MEM32(0x1013CF58)||MEM16(0x1013CF40)!=3)return;
    camera=c;in_scene=1;began=0;wide=gnome_widescreen_k();wide_y=gnome_widescreen_ky();draws=0;clears=0;fallbacks=0;feed_reset();retained_count=0;retained_valid=0;frame++;native32_system_palette(palette);
    {static int diag=-1;if(diag<0){const char *e=getenv("GNOME_TEXTURE_DUMP");diag=e&&atoi(e)>=2;}
     static uint32_t prev;uint32_t h=2166136261u;int blacks=0;
     for(int i=0;i<256;i++){h=(h^palette[i])*16777619u;blacks+=!(palette[i]&0xFFFFFF);}
     if(h!=prev){prev=h;palette_steady=0;if(diag)fprintf(stderr,"[texmod-pal] frame=%u palette changed (black entries %d)\n",frame,blacks);}
     else palette_steady++;}
    md_n=0;mv_n=0;mi_n=0;if(gnome_model_wanted())gnome_model_scene_begin(palette,palette_steady);
}
static int begin(void){
    uint32_t r=MEM32(camera+0xF4),bm=MEM32(0x1013D3D8);if(!readable(r,20)||!readable(bm,36))return 0;
    uint32_t p=MEM32(r),base=MEM32(bm+32),pitch=MEM32(r+16);if(p<base||pitch!=W||MEM32(r+12)!=8)return 0;
    unsigned offset=p-base;vx=offset%W;vy=offset/W;vw=MEM32(camera+0x5C)-MEM32(camera+0x54);vh=MEM32(camera+0x60)-MEM32(camera+0x58);
    /* Diagnostic: observed centered GDI world blit lands one pixel beyond
       its source raster origin. Qualify this before making it automatic. */
    if(getenv("GNOME_GPU_BLIT_OFFSET")){int delta=atoi(getenv("GNOME_GPU_BLIT_OFFSET"));vx+=delta;vy+=delta;}
    else {vx+=blit_dx;vy+=blit_dy;}
    if(vw<1||vh<1||vw>W||vh>H||vx<0||vy<0||vx>=W||vy>=H||!readable(p,pitch*vh))return 0;
    int cw=clip_w(vx,vw),ch=clip_h(vy,vh);
    memset(under,0,sizeof under);memset(under8,0,sizeof under8);
    for(int y=0;y<ch;y++)for(int x=0;x<cw;x++){uint8_t v=MEM8(p+y*pitch+x);under8[(y+vy)*W+x+vx]=v;under[(y+vy)*W+x+vx]=palette[v];}
    gpu3d_image img={.bits=under8,.w=W,.h=H,.pitch=W,.bpp=8,.pal=palette};
    gpu3d_view(W,H,wide);light_scene_begin();gpu3d_begin(&img,-1);began=1;if(wide>1)wide_sky();return 1;
}
/* RW2's software rasterizers come in two sets (rw_gpu.c's WRAP list, rows 3-4: the z-buffered ones). The plain set draws
   in submission order and leaves the 16-bit z-buffer alone: terrain, ground, the ravine banks and most shadows. The z set
   tests (new nearer than stored; equal is rejected) and writes it: objects such as buildings, units and trees, whose own
   polygons arrive in no particular order. RenderWare clears the z-buffer over a clump's rectangle before drawing it
   (gnome_gpu_live_zclear), so a clump is depth-sorted against itself only and lies over whatever was drawn before it.
   Measured 2026-12-14 by diffing the z-buffer (RWDL8D20 [0x10849280], pitch [0x1084CA10]) around every polygon. */
static uint32_t cur_function;
static int z_buffered(uint32_t f){
    switch(f){case 0x10808F00:case 0x1080B3D0:case 0x10809E60:case 0x1080CA20:
              case 0x10810590:case 0x10817E70:case 0x10813A80:case 0x10817FB0:return 1;}
    return 0;
}
static int handle(void){uint32_t p=MEM32(g_esp+4);if(!readable(p,0x40))return 0;
    unsigned n=MEM8(p+0x3A);if(n<3||n>64||!readable(p,0x3C+n*4))return 0;
    uint32_t m=MEM32(p);if(!readable(m,40))return 0;
    unsigned mode=MEM32(m+24);int level=(mode&1)?(int)(MEM32(p+4)>>16):-1;if(level>31)level=31;
    int nofog=light_on>0&&level<0;
    if(light_on>0&&level>=0){   /* the depth cue: learn it, and with per-pixel fog draw the polygon unfogged */
        float zs=0,zmin=1e30f;for(unsigned i=0;i<n;i++){uint32_t a=MEM32(p+0x3C+i*4);if(!readable(a,24))return 0;float z=real(a+20);zs+=z;if(z<zmin)zmin=z;}zs/=n;
        if(zs<fog_z0-0.5f)material_learn(m,level);
        int base=material_base(m);if(base<level)base=level<22?22:level;
        if(level>=1&&level<base-1&&base>=18){double f=1-(double)level/base;fz[0]++;fz[1]+=zs;fz[2]+=f;fz[3]+=zs*zs;fz[4]+=zs*f;}
        if(light_sc.fog_pixel){   /* the game's level is the shade times (1 - fog): divide the fog back out (the far end stays clamped,
                                     the per-pixel fog covers it there) */
            float fa=(zs-fog_z0)/(fog_z1-fog_z0),f=(zmin-fog_z0)/(fog_z1-fog_z0);f=f<0?0:f>0.8f?0.8f:f;
            float fg=1-(float)level/(base>23?base:23),fc=fa<0?0:fa>1?1:fa;
            if(fg<fc-0.15f||fg>fc+0.25f)nofog=1;   /* fogged unlike its depth says (backdrop mountains, full-shade far objects): leave it as the game drew it */
            else{int u=(int)(level/(1-f)+0.5f);level=u>31?31:u;}}
    }
    if(gnome_model_wanted()&&gnome_model_polygon(p,level)){if(!began&&!begin())return 0;return 1;}
    uint32_t t=MEM32(m+28),r=readable(t,24)?MEM32(t+20):0,tint=0xFFFFFFFFu;last_slot=-1;gpu3d_tex *tex=t?texture(t,level,&tint):NULL;if(t&&!tex)return 0;
    if(tex&&last_slot>=0&&cache[last_slot].shadow&&hide_hard_shadows()){if(!began&&!begin())return 0;return 1;}
    if(!began&&!begin())return 0;
    gpu3d_vertex v[64];uint16_t idx[186];int ni=0;
    uint32_t solid=MEM32(0x1084928C),color=tint;
    if(!tex){unsigned q=(MEM32(m+8)&0xFFE0)+(level<0?31:level);if(!readable(solid+q,1))return 0;color=0xFF000000|palette[MEM8(solid+q)];}
    for(unsigned i=0;i<n;i++){
        uint32_t a=MEM32(p+0x3C+i*4);if(!readable(a,84))return 0;float z=real(a+20),rhw=isfinite(z)&&z>0.00001f?1/z:1;
        float depth=1-0.1f*rhw;if(depth<0)depth=0;if(depth>1)depth=1;
        unsigned frames=tex?MEM32(t+8):1,height=tex?MEM32(r+8):1;if(frames>0&&frames<=256&&height%frames==0)height/=frames;
        v[i]=(gpu3d_vertex){vx+vw*0.5f+((int32_t)MEM32(a+24)/65536.0f-vw*0.5f)*wide,vy+vh*0.5f+((int32_t)MEM32(a+28)/65536.0f-vh*0.5f)*wide_y,depth,rhw,color,0,
            tex?(int32_t)MEM32(a+76)/(512.0f*MEM32(r+4)):0,tex?(int32_t)MEM32(a+80)/(512.0f*height):0};
    }
    for(unsigned i=1;i+1<n;i++){idx[ni++]=0;idx[ni++]=i;idx[ni++]=i+1;}
    static int poly_at=-2;if(poly_at==-2){const char *at=getenv("GNOME_GPU_TRACE_POLY_AT");poly_at=at?atoi(at):-1;}
    if(poly_at>=0){DWORD t0=started;DWORD el=GetTickCount()-t0;
     if(t0&&el>=(DWORD)poly_at*1000&&el<(DWORD)poly_at*1000+2500){float x0=1e9f,x1=-1e9f,y0=1e9f,y1=-1e9f,z0=1e9f,z1=-1e9f;
        for(unsigned i=0;i<n;i++){x0=fminf(x0,v[i].sx);x1=fmaxf(x1,v[i].sx);y0=fminf(y0,v[i].sy);y1=fmaxf(y1,v[i].sy);z0=fminf(z0,v[i].sz);z1=fmaxf(z1,v[i].sz);}
        fprintf(stderr,"[gpu-poly] t=%lu n=%u mode=%X tex=%08X level=%d x=%.0f..%.0f y=%.0f..%.0f depth=%.4f..%.4f flags4=%08X\n",GetTickCount(),n,mode,t,level,x0,x1,y0,y1,z0,z1,MEM32(p+4));}}
    if(perspective_all<0){perspective_all=env_flag("GNOME_GPU_PERSPECTIVE",1);detail_on=env_flag("GNOME_GPU_DETAIL",1);}
    /* Diagnostic GNOME_GPU_ENH_SPLIT: 1 enhances polygons centred right of the view's
       middle; 2 enhances odd scenes only (consecutive shots make an A/B pair). */
    static int split=-1;if(split<0){const char *e=getenv("GNOME_GPU_ENH_SPLIT");split=e?atoi(e):0;}
    int enh=1;{int m=split;
        if(m==1){float cx=0;for(unsigned i=0;i<n;i++)cx+=v[i].sx;enh=cx/n>vx+vw/2;}
        else if(m==2)enh=frame&1; /* alternate scenes: consecutive shots give an A/B pair */}
    /* As the software rasterizer (z_buffered above): the plain set draws over what is there without touching depth
       (the ground is submitted first and mission 1-5's ravine banks, below it, are drawn over it; shadows lie on it with
       no depth fight); the z set tests LESS against depth cleared per clump and writes it. */
    int zb=z_buffered(cur_function);
    if(light_on>0)set_class((mode==9?LIGHT_GLOW:clump_class(MEM32(p+0x34)))|(nofog||mode==9?LIGHT_NOFOG:0));
    gpu3d_state state={.tex=tex,.linear=1,.perspective=tex&&perspective_all&&enh?1:!!(mode&2),.colorkey=1,.texop=2,.cull=1,.ztest=zb,.zwrite=zb,.zfunc=2};
    float uv2[128];
    if(tex&&detail_on&&enh&&mode==2&&detail_texture()){
        /* Stage 1: result = 2 * detail * stage 0, detail repeating 6x per base texture. */
        for(unsigned i=0;i<n;i++){uv2[i*2]=v[i].tu*6;uv2[i*2+1]=v[i].tv*6;}
        state.op2=5;state.arg1_2=2;state.arg2_2=1;state.tex2=detail_tex;state.linear2=1;state.uv2=uv2;
    }
    gpu3d_triangles(v,n,idx,ni,&state);draws++;
    {unsigned fr=tex?MEM32(t+8):0;feed_poly(v,n,tex&&fr>=2&&fr<=256,mode==9);}
    retain(v,n,&state);
    return 1;
}
static uint32_t scene_crc;static unsigned scene_fallbacks;static void scene_crc_compute(void);
int gnome_gpu_live_polygon(uint32_t function){
    cur_function=function;if(!in_scene)return 0;
    if(!handle()){fallbacks++;fallbacks_total++;return 0;}
    return skip_software();
}
/* A retained clear: count 0, the rectangle in vertices[0] (sx, sy, tu, tv = x0, y0, x1, y1). */
static void clear_draw(const gpu3d_vertex *r){gpu3d_clear((int)floorf(r->sx),(int)floorf(r->sy),(int)ceilf(r->tu),(int)ceilf(r->tv),0,0,1,1.0f);}
void gnome_gpu_live_zclear(uint32_t rect){
    if(!in_scene||!readable(rect,16))return;
    if(!began&&!begin())return;
    float x=(float)(int32_t)MEM32(rect),y=(float)(int32_t)MEM32(rect+4),w=(float)(int32_t)MEM32(rect+8),h=(float)(int32_t)MEM32(rect+12);
    gpu3d_vertex r={0};   /* view pixels -> the game's coordinates, widened like the vertices (handle) */
    r.sx=vx+vw*0.5f+(x-vw*0.5f)*wide;r.tu=vx+vw*0.5f+(x+w-vw*0.5f)*wide;
    r.sy=vy+vh*0.5f+(y-vh*0.5f)*wide_y;r.tv=vy+vh*0.5f+(y+h-vh*0.5f)*wide_y;
    if(tracing())fprintf(stderr,"[gpu-trace] zclear %d,%d %dx%d\n",(int)x,(int)y,(int)w,(int)h);
    clear_draw(&r);
    if(retained_count<8192){retained_draw *d=&retained[retained_count++];memset(d,0,sizeof *d);d->vertices[0]=r;}
    clears++;
}
void gnome_gpu_live_end(void){
    if(tracing())fprintf(stderr,"[gpu-trace] t=%lu end in_scene=%d began=%d draws=%u fallbacks=%u view=%d,%d %dx%d\n",GetTickCount(),in_scene,began,draws,fallbacks,vx,vy,vw,vh);
    if(!in_scene)return;in_scene=0;if(!began)return;
    if(gnome_model_wanted()){gnome_model_view mvw={camera,(float)vx,(float)vy,(float)vw,(float)vh,wide,wide_y,model_emit};set_class(LIGHT_OBJECT);gnome_model_scene_draw(&mvw);}
    light_scene_end();
    uint32_t r=MEM32(camera+0xF4),pixels=MEM32(r),pitch=MEM32(r+16);
    /* With software skipped, the raster holds the under layer plus any polygon
       the GPU declined. Those differ from `under`; mark them so the composite
       keeps them instead of keying them away (a hole showing the sky). */
    int keep=skip_software()&&fallbacks,cw=clip_w(vx,vw),ch=clip_h(vy,vh);
    for(int y=0;y<ch;y++)for(int x=0;x<cw;x++){unsigned i=(y+vy)*W+x+vx;uint32_t c=palette[MEM8(pixels+y*pitch+x)];world[i]=keep&&c!=under[i]?0xFFFFFFFFu:c;}
    feed_publish(draws);
    pending=1;retained_valid=retained_count==draws+clears;scene_fallbacks=fallbacks;if(getenv("GNOME_PRESENT_LOG"))scene_crc_compute();if(frame==5||frame%300==0||(fallbacks&&fallbacks_total==fallbacks))fprintf(stderr,"[gpu-live] frame=%u polygons=%u fallbacks=%u (total %u) viewport=%d,%d %dx%d skip-software=%d filter=%d msaa=%d perspective=%d detail=%d\n",frame,draws,fallbacks,fallbacks_total,vx,vy,vw,vh,skip_software(),g_gpu3d.filter,g_gpu3d.msaa,perspective_all,detail_on);
}

/* GNOME_PRESENT_LOG=<path.csv>: one row per present, ported from snesrecomp's
   SNESRECOMP_PRESENT_LOG. frame_crc/luma cover the 640x480 frame the game itself
   composed (the whole picture with the Original renderer; with Hardware 3D the 2D
   layer, the 3D being on the GPU, which the pinned toolkit reads back only for
   shots). draw_crc covers the 3D draw stream shown (vertices, indices of nothing:
   fans, state values), so a scene is identified without a readback. kind:
   sw (Original renderer), scene (a new 3D scene), replay (last scene redrawn),
   2d (no 3D), held (mid-scene present skipped). tools/frame_gate.py reads it. */
int gnome_playtest_active(void);void gnome_playtest_present(const uint32_t *rgb,int gpu,unsigned state);
static uint32_t crc_table[256];
static uint32_t crc32_update(uint32_t c,const void *data,size_t n){
    if(!crc_table[1])for(uint32_t i=0;i<256;i++){uint32_t r=i;for(int k=0;k<8;k++)r=r&1?0xEDB88320u^(r>>1):r>>1;crc_table[i]=r;}
    const uint8_t *b=data;c=~c;while(n--)c=crc_table[(c^*b++)&255]^(c>>8);return ~c;
}
static void scene_crc_compute(void){
    uint32_t c=0;
    for(unsigned j=0;j<retained_count;j++){retained_draw *d=&retained[j];
        c=crc32_update(c,d->vertices,d->count*sizeof d->vertices[0]);
        gpu3d_state st=d->state;st.tex=NULL;st.tex2=NULL;st.uv2=NULL;   /* pointers differ run to run */
        c=crc32_update(c,&st,sizeof st);
        if(d->state.uv2)c=crc32_update(c,d->uv2,d->count*2*sizeof d->uv2[0]);}
    scene_crc=c;
}
static unsigned present_n;unsigned gnome_present_index(void){return present_n;}
static void present_log(const uint32_t *rgb,unsigned state,const char *kind){
    static FILE *log;static int tried;static DWORD t0;unsigned n=present_n++;
    if(!tried){tried=1;const char *path=getenv("GNOME_PRESENT_LOG");if(path&&*path){log=fopen(path,"w");t0=GetTickCount();
        if(log)fprintf(log,"present,ms,scene,state,kind,polys,fallbacks,draw_crc,frame_crc,luma\n");}}
    if(!log)return;
    uint32_t c=0;double sum=0;
    if(rgb){c=crc32_update(0,rgb,(size_t)W*H*4);for(unsigned i=0;i<(unsigned)(W*H);i++){uint32_t p=rgb[i];sum+=((p>>16)&255)+((p>>8)&255)+(p&255);}}
    int has3d=!strcmp(kind,"scene")||!strcmp(kind,"replay");
    {const char *want=getenv("GNOME_PRESENT_DUMP_CRC");static int dumped;
     if(rgb&&want&&strtoul(want,NULL,16)==c&&dumped<3){char path[MAX_PATH];_snprintf(path,sizeof path,"%s-%08x-%u.bmp",getenv("GNOME_PRESENT_LOG"),c,n);path[MAX_PATH-1]=0;
      if(active()&&strcmp(kind,"sw")&&!gpu3d_shot_pending()){char gp[MAX_PATH];_snprintf(gp,sizeof gp,"%s-gpu.bmp",path);gp[MAX_PATH-1]=0;gpu3d_shot(gp);}
      FILE *f=fopen(path,"wb");if(f){BITMAPFILEHEADER fh={0};BITMAPINFOHEADER ih={0};fh.bfType=0x4D42;fh.bfOffBits=sizeof fh+sizeof ih;fh.bfSize=fh.bfOffBits+W*H*4;
       ih.biSize=sizeof ih;ih.biWidth=W;ih.biHeight=-H;ih.biPlanes=1;ih.biBitCount=32;fwrite(&fh,sizeof fh,1,f);fwrite(&ih,sizeof ih,1,f);fwrite(rgb,4,W*H,f);fclose(f);dumped++;}}}
    fprintf(log,"%u,%lu,%u,%u,%s,%u,%u,%08x,%08x,%.3f\n",n,GetTickCount()-t0,frame,state,kind,has3d?retained_count:0,has3d?scene_fallbacks:0,has3d?scene_crc:0,c,sum/(3.0*W*H));
    fflush(log);
}
void gnome_gpu_world_blit(int x,int y,int w,int h){
    if(!active()||!pending||!retained_valid||w!=vw||h!=vh||x<0||y<0||x>=W||y>=H)return;
    int dx=x-vx,dy=y-vy;if(!dx&&!dy)return;
    if(!getenv("GNOME_GPU_BLIT_OFFSET")){blit_dx+=dx;blit_dy+=dy;}
    /* GDI's destination may differ from the source raster origin. Shift the
       saved draw commands and masks together, then redraw without simulation. */
    int cw=clip_w(x,vw),sw=clip_w(vx,vw);if(sw<cw)cw=sw;
    for(int k=0;k<vh;k++){
        int row=dy>0?vh-1-k:k;if(y+row>=H||vy+row>=H)continue;
        memmove(under+(y+row)*W+x,under+(vy+row)*W+vx,cw*4);
        memmove(under8+(y+row)*W+x,under8+(vy+row)*W+vx,cw);
        memmove(world+(y+row)*W+x,world+(vy+row)*W+vx,cw*4);
    }
    for(unsigned j=0;j<retained_count;j++){
        if(!retained[j].count){retained[j].vertices[0].tu+=dx;retained[j].vertices[0].tv+=dy;}   /* a clear's far corner */
        for(unsigned k=0;k<(retained[j].count?retained[j].count:1);k++){retained[j].vertices[k].sx+=dx;retained[j].vertices[k].sy+=dy;}
    }
    for(size_t k=0;k<mv_n;k++){mv[k].sx+=dx;mv[k].sy+=dy;}
    vx=x;vy=y;pending=0;
}
/* over -> over8 + over_pal. Returns the key's index (or 256 when the frame has
   no key), -1 when the frame has more than 256 colours (then stay 32-bit). */
static int index_over(void){
    static uint32_t keys[1024];static uint16_t vals[1024];static uint16_t stamp[1024],now;
    if(++now==0){memset(stamp,0,sizeof stamp);now=1;}
    unsigned used=0;int key_index=256;uint32_t last=0xFFFFFFFFu;uint8_t last_i=0;
    for(unsigned i=0;i<(unsigned)(W*H);i++){
        uint32_t c=over[i]&0xFFFFFF;
        if(c==last){over8[i]=last_i;continue;}
        unsigned h=(c*2654435761u)>>22;
        for(;;h=(h+1)&1023){
            if(stamp[h]!=now){if(used==256)return -1;stamp[h]=now;keys[h]=c;vals[h]=(uint16_t)used;over_pal[used]=c;if(c==KEY)key_index=used;used++;break;}
            if(keys[h]==c)break;
        }
        last=c;last_i=(uint8_t)vals[h];over8[i]=last_i;
    }
    return key_index;
}
/* The art palette for a frame: the GDI palette for menus and still screens, else the frame's own (DirectDraw). */
static void art_palette(const present_frame *f,uint32_t sys[256]){
    int gnome_frame_palette(uint32_t*);void gnome_art_source(int);int gdi=gnome_frame_palette(sys);
    if(!gdi){if(f&&f->bpp==8&&f->pal)memcpy(sys,f->pal,256*4);else native32_system_palette(sys);}
    gnome_art_source(gdi);
}
/* The Original renderer with 2D art. Its frames are whole pictures (the software 3D included), so the frame is the
   background, the replacement pictures are drawn over it at the screen's resolution, and the frame goes on top
   with holes where they are. Chosen once, at the first frame, when replacement pictures are installed: the
   Original renderer is otherwise never changed. Exports alone need no drawing: the frame is only matched. */
static int original_art(void *hw,const present_frame *f,int scale,int vsync){
    static int mode=-1;int gnome_frame_fading(void);
    if(mode<0){mode=gnome_art_replacing()||gnome_blur_borders()?1:0;if(mode)fprintf(stderr,"[art] Original renderer: drawing through Direct3D 11 (%s)\n",gnome_art_replacing()?"replacement pictures":"blurred borders");}
    const uint32_t *rgb=present_xrgb(f);if(!rgb)return 0;
    if(!mode){if(gnome_art_wanted()&&f->w==W&&f->h==H&&!gnome_frame_fading()){uint32_t sys[256];art_palette(f,sys);memcpy(over,rgb,sizeof over);gnome_art_present(over,sys,KEY);}return 0;}
    if(!opened){if(!gpu3d_open(hw,0,0)){mode=0;fprintf(stderr,"[art] Original renderer: no Direct3D 11, replacement pictures are off\n");return 0;}opened=1;}
    g_gpu3d.scale=scale;g_gpu3d.vsync=vsync;g_gpu3d.filter=GPU3D_FILTER_GAME;g_gpu3d.msaa=1;gpu3d_resize();
    gpu3d_image frame={.bits=(void*)rgb,.w=f->w,.h=f->h,.pitch=f->w*4,.bpp=32,.rmask=0xFF0000,.gmask=0xFF00,.bmask=255};
    if(f->w!=W||f->h!=H){gpu3d_present(&frame,-1);return 1;}   /* a movie mod's picture */
    memcpy(over,rgb,sizeof over);int art=0;
    if(gnome_art_wanted()&&!gnome_frame_fading()){uint32_t sys[256];art_palette(f,sys);art=gnome_art_present(over,sys,KEY);}
    gpu3d_view(W,H,1);gpu3d_begin(&frame,-1);if(art)gnome_art_draw();
    {const char *shot_path=getenv("PRESENT_SHOT");static int shot;static DWORD t0;if(!t0)t0=GetTickCount();
     if(shot_path){int count=getenv("PRESENT_SHOT_COUNT")?atoi(getenv("PRESENT_SHOT_COUNT")):1,every=getenv("PRESENT_SHOT_EVERY_MS")?atoi(getenv("PRESENT_SHOT_EVERY_MS")):500;
        DWORD due=(DWORD)(getenv("PRESENT_SHOT_AT")?atoi(getenv("PRESENT_SHOT_AT")):30)*1000+(DWORD)shot*(DWORD)(every>0?every:500);
        if(shot<(count>1?count:1)&&GetTickCount()-t0>=due&&!gpu3d_shot_pending()){char path[MAX_PATH];if(count>1)snprintf(path,sizeof path,"%s-%02d.bmp",shot_path,shot);else snprintf(path,sizeof path,"%s",shot_path);gpu3d_shot(path);shot++;}}}
    gpu3d_image img={.bits=over,.w=W,.h=H,.pitch=W*4,.bpp=32,.rmask=0xFF0000,.gmask=0xFF00,.bmask=255};
    gpu3d_present(&img,art?KEY:-1);
    if(getenv("GNOME_PRESENT_LOG")||gnome_playtest_active()){present_log(rgb,MEM16(0x1013CF40),"sw-art");gnome_playtest_present(rgb,0,MEM16(0x1013CF40));}
    return 1;
}
int gnome_gpu_display(void *hw,const present_frame *f,int cw,int ch,int scale,int vsync){
    readable_frame();
    if(!active()&&hw&&(gnome_art_wanted()||gnome_blur_borders())&&original_art(hw,f,scale,vsync))return 1;
    if(!active()||!hw){
        if(hw&&(getenv("GNOME_PRESENT_LOG")||getenv("PRESENT_SHOT")||gnome_playtest_active())){const uint32_t *px=present_xrgb(f);
            /* PRESENT_SHOT on the Original renderer too: same timing as the hardware series,
               written from the 640x480 frame the game composed (it holds the whole picture here). */
            static int sw_shot;static DWORD sw_started;const char *shot_path=getenv("PRESENT_SHOT");if(!sw_started)sw_started=GetTickCount();
            if(shot_path&&px){int count=getenv("PRESENT_SHOT_COUNT")?atoi(getenv("PRESENT_SHOT_COUNT")):1,every=getenv("PRESENT_SHOT_EVERY_MS")?atoi(getenv("PRESENT_SHOT_EVERY_MS")):500;
                DWORD due=(DWORD)(getenv("PRESENT_SHOT_AT")?atoi(getenv("PRESENT_SHOT_AT")):30)*1000+(DWORD)sw_shot*(DWORD)(every>0?every:500);
                if(sw_shot<(count>1?count:1)&&GetTickCount()-sw_started>=due){char path[MAX_PATH];
                    if(count>1)snprintf(path,sizeof path,"%s-%02d.bmp",shot_path,sw_shot);else snprintf(path,sizeof path,"%s",shot_path);
                    present_write_bmp(path,px,f->w,f->h,f->w*4);sw_shot++;}}
            if(f->w==W&&f->h==H&&(getenv("GNOME_PRESENT_LOG")||gnome_playtest_active())){present_log(px,MEM16(0x1013CF40),"sw");gnome_playtest_present(px,0,MEM16(0x1013CF40));}}
        return 0;}
    if(!opened){if(!gpu3d_open(hw,0,0)){enabled=0;return 0;}opened=1;fprintf(stderr,"[gpu-live] experimental hardware3D on %s\n",gpu3d_adapter());}
    g_gpu3d.scale=scale;g_gpu3d.vsync=vsync;g_gpu3d.filter=getenv("GNOME_GPU_FILTER")?atoi(getenv("GNOME_GPU_FILTER")):GPU3D_FILTER_ANISOTROPIC;
    if(g_gpu3d.filter<0||g_gpu3d.filter>4)g_gpu3d.filter=GPU3D_FILTER_ANISOTROPIC;
    int samples=getenv("GNOME_GPU_MSAA")?atoi(getenv("GNOME_GPU_MSAA")):4;
    g_gpu3d.msaa=samples==1||samples==2||samples==4||samples==8?samples:4;gpu3d_resize();
    const uint32_t *rgb=present_xrgb(f);if(!rgb)return 0;
    if(f->w!=W||f->h!=H){   /* a picture at its own resolution (a movie mod): 2D only, scaled once by the GPU */
        gpu3d_image big={.bits=(void*)rgb,.w=f->w,.h=f->h,.pitch=f->w*4,.bpp=32,.rmask=0xFF0000,.gmask=0xFF00,.bmask=255};
        const char *shot_path=getenv("PRESENT_SHOT");static int big_shot;if(!started)started=GetTickCount();
        if(shot_path&&!big_shot&&GetTickCount()-started>=(DWORD)(getenv("PRESENT_SHOT_AT")?atoi(getenv("PRESENT_SHOT_AT")):30)*1000&&!gpu3d_shot_pending()){gpu3d_shot(shot_path);big_shot=1;}
        pending=0;gpu3d_present(&big,-1);return 1;}
    unsigned state=MEM16(0x1013CF40);
    if(tracing())fprintf(stderr,"[gpu-trace] t=%lu present pending=%d retained=%d state=%u\n",GetTickCount(),pending,retained_valid,state);
    /* A present with no new scene must not show the bare 2D frame: with software
       polygons skipped its world is only the sky. The game presents between
       scenes in state 3 too (every frame while a weapon fires), not only when
       paused (4) or idle (1), so replay the last finished scene for any of them.
       Halfway through a scene there is no consistent picture: keep the last one. */
    if(in_scene&&began){present_log(rgb,state,"held");return 1;}
    const char *kind=pending?"scene":"2d";
    if(!pending&&retained_valid&&state!=0){kind="replay";
        gpu3d_image background={.bits=under8,.w=W,.h=H,.pitch=W,.bpp=8,.pal=palette};
        gpu3d_view(W,H,wide);if(light_on>0)gpu3d_light_set(&light_sc);gpu3d_begin(&background,-1);
        for(unsigned j=0;j<retained_count;j++){retained_draw *d=&retained[j];uint16_t indices[186];int count=0;
            if(!d->count){clear_draw(&d->vertices[0]);continue;}
            for(unsigned k=1;k+1<d->count;k++){indices[count++]=0;indices[count++]=k;indices[count++]=k+1;}
            gpu3d_light_class(d->cls);gpu3d_triangles(d->vertices,d->count,indices,count,&d->state);
        }
        gpu3d_light_class(LIGHT_OBJECT);model_replay();
        pending=1;
    }else if(state==0)retained_valid=0;
    memcpy(over,rgb,sizeof over);
    if(pending)for(int y=vy;y<vy+clip_h(vy,vh);y++)for(int x=vx;x<vx+clip_w(vx,vw);x++){unsigned i=y*W+x;if((over[i]&0xFFFFFF)==world[i])over[i]=KEY;}
    /* Photo mode / spectator (freecam.c): no 2D at all but its overlay; F5 shots this present. */
    {int gnome_freecam_present_gpu(uint32_t*,uint32_t);if(pending)gnome_freecam_present_gpu(over,KEY);}
    int art=0;
    {int gnome_frame_fading(void);if(gnome_art_wanted()&&!gnome_frame_fading()){uint32_t sys[256];int gnome_frame_palette(uint32_t*);{void gnome_art_source(int);int gdi=gnome_frame_palette(sys);if(!gdi)native32_system_palette(sys);gnome_art_source(gdi);}
        if(gnome_art_present(over,sys,KEY)){art=1;if(!pending){int gnome_art_extends(void);float gnome_widescreen_menu_k(void);gpu3d_view(W,H,state==0?(gnome_art_extends()?gnome_widescreen_menu_k():1):wide);gpu3d_begin(NULL,-1);}gnome_art_draw();}}}
    gpu3d_image img={.bits=over,.w=W,.h=H,.pitch=W*4,.bpp=32,.rmask=0xFF0000,.gmask=0xFF00,.bmask=255};
    /* PRESENT_SHOT at PRESENT_SHOT_AT seconds; PRESENT_SHOT_COUNT>1 adds a numbered
       series every PRESENT_SHOT_EVERY_MS (default 500) for fast effects. */
    static int shot;if(!started)started=GetTickCount();
    const char *shot_path=getenv("PRESENT_SHOT");
    if(shot_path){
        int count=getenv("PRESENT_SHOT_COUNT")?atoi(getenv("PRESENT_SHOT_COUNT")):1,every=getenv("PRESENT_SHOT_EVERY_MS")?atoi(getenv("PRESENT_SHOT_EVERY_MS")):500;
        DWORD due=(DWORD)(getenv("PRESENT_SHOT_AT")?atoi(getenv("PRESENT_SHOT_AT")):30)*1000+(DWORD)shot*(DWORD)(every>0?every:500);
        if(shot<(count>1?count:1)&&GetTickCount()-started>=due&&!gpu3d_shot_pending()){
            if(count>1){char path[MAX_PATH];snprintf(path,sizeof path,"%s-%02d.bmp",shot_path,shot);gpu3d_shot(path);}else gpu3d_shot(shot_path);
            shot++;
        }
    }
    present_log(rgb,state,kind);gnome_playtest_present(rgb,1,state);
    {int k=index_over();
     if(k>=0){gpu3d_image small={.bits=over8,.w=W,.h=H,.pitch=W,.bpp=8,.pal=over_pal};gpu3d_present(&small,(pending||art)&&k<256?k:-1);}
     else gpu3d_present(&img,(pending||art)?KEY:-1);}
    pending=0;(void)cw;(void)ch;return 1;
}

static void retain(const gpu3d_vertex *v,unsigned n,const gpu3d_state *state){
    if(retained_count>=8192||n>64)return;retained_draw *d=&retained[retained_count++];d->count=n;memcpy(d->vertices,v,n*sizeof *v);d->state=*state;d->cls=cur_cls;
    if(state->uv2){memcpy(d->uv2,state->uv2,n*2*sizeof *state->uv2);d->state.uv2=d->uv2;}
}
