/* Developer-only replay of one captured frame. No simulation or guest code runs. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "gpu3d/gpu3d.h"
typedef struct {uint32_t id;gpu3d_tex *gpu;} texture;
static void read(FILE *f,void *p,size_t bytes){if(fread(p,1,bytes,f)!=bytes){fprintf(stderr,"Incomplete replay\n");exit(2);}}
static uint32_t word(FILE *f){uint32_t v;read(f,&v,4);return v;}
int main(int argc,char **argv){
    if(argc<3){fprintf(stderr,"gpu_replay frame.gpu output.bmp [filter0..4] [scale] [msaa]\n");return 2;}
    FILE *f=fopen(argv[1],"rb");if(!f)return 2;
    if(word(f)!=0x33575247)return 2;
    unsigned w=word(f),h=word(f),nt=word(f),nd=word(f);if(!w||w>2048||!h||h>2048||nt>256||nd>10000)return 2;
    uint32_t pal[256];read(f,pal,sizeof pal);void *under=malloc(w*h);read(f,under,w*h);
    int scale=argc>4?atoi(argv[4]):4;if(scale<1||scale>8)return 2;
    g_gpu3d.filter=argc>3?atoi(argv[3]):GPU3D_FILTER_ANISOTROPIC;g_gpu3d.msaa=argc>5?atoi(argv[5]):4;
    if(!gpu3d_open(NULL,w*scale,h*scale))return 3;
    fprintf(stderr,"[gpu-replay] %s %ux%u filter=%d msaa=%d\n",gpu3d_adapter(),w*scale,h*scale,g_gpu3d.filter,g_gpu3d.msaa);
    gpu3d_view(w,h,1);texture textures[256]={0};
    for(unsigned i=0;i<nt;i++){
        uint32_t id=word(f),tw=word(f),th=word(f),pitch=word(f),bpp=word(f),bytes=word(f);
        if(!tw||tw>2048||!th||th>2048||bytes>16*1024*1024||bytes!=pitch*th||bpp!=8)return 2;
        uint32_t texture_palette[256];read(f,texture_palette,sizeof texture_palette);
        void *bits=malloc(bytes);read(f,bits,bytes);
        gpu3d_image image={.bits=bits,.w=tw,.h=th,.pitch=pitch,.bpp=8,.pal=texture_palette,.keyed=1,.key_lo=0,.key_hi=0};
        textures[i].id=id;gpu3d_texture(&textures[i].gpu,1,&image);free(bits);
    }
    gpu3d_image background={.bits=under,.w=w,.h=h,.pitch=w,.bpp=8,.pal=pal};gpu3d_begin(&background,-1);
    unsigned triangles=0;
    for(unsigned d=0;d<nd;d++){
        unsigned tex=word(f),mode=word(f),function=word(f),nv=word(f);if(nv<3||nv>64)return 2;
        gpu3d_vertex v[64];uint16_t idx[186];read(f,v,nv*sizeof *v);
        int ni=0;for(unsigned i=1;i+1<nv;i++){idx[ni++]=0;idx[ni++]=i;idx[ni++]=i+1;}
        gpu3d_state state={.linear=1,.perspective=!!(mode&2),.colorkey=1,.texop=2,.cull=1,.ztest=1,.zwrite=1,.zfunc=4};
        for(unsigned i=0;i<nt;i++)if(textures[i].id==tex)state.tex=textures[i].gpu;
        gpu3d_triangles(v,nv,idx,ni,&state);triangles+=ni/3;(void)function;
    }
    gpu3d_shot(argv[2]);gpu3d_present(NULL,-1);fclose(f);free(under);
    fprintf(stderr,"[gpu-replay] %u polygons %u triangles %u textures\n",nd,triangles,nt);return 0;
}
