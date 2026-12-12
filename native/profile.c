#include "env.h"
/* Keep the original VM's file/settings APIs local to this game's profile. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <io.h>
#include "native32.h"

static char user_root[MAX_PATH],settings_root[MAX_PATH],saves_root[MAX_PATH];
static int resolve_root(void) {
    if(user_root[0])return 1;const char *custom=getenv("GNOME_USER_DATA");
    if(custom&&*custom)_snprintf(user_root,sizeof user_root,"%s",custom);
    else {DWORD n=GetEnvironmentVariableA("LOCALAPPDATA",user_root,sizeof user_root);if(!n||n>=sizeof user_root)return 0;strcat_s(user_root,sizeof user_root,"\\GNomeStatic");}
    user_root[MAX_PATH-1]=0;return 1;
}
const char *gnome_user_root(void) { return resolve_root()?user_root:NULL; }
const char *gnome_presentation_ini(void) {
    static char path[MAX_PATH];if(!resolve_root())return "NUL";
    _snprintf(path,sizeof path,"%s\\Settings\\presentation.ini",user_root);path[MAX_PATH-1]=0;return path;
}
void gnome_log_init(const char *evidence) {
    char directory[MAX_PATH],path[MAX_PATH];
    if(evidence&&*evidence)_snprintf(directory,sizeof directory,"%s",evidence);
    else {if(!resolve_root())return;CreateDirectoryA(user_root,NULL);_snprintf(directory,sizeof directory,"%s\\Logs",user_root);}
    directory[MAX_PATH-1]=0;CreateDirectoryA(directory,NULL);
    /* Keep our file distinct from stdout/stderr captures owned by launchers. */
    if(evidence&&*evidence)_snprintf(path,sizeof path,"%s\\runtime.log",directory);
    else _snprintf(path,sizeof path,"%s\\runtime-%lu.log",directory,GetCurrentProcessId());
    path[MAX_PATH-1]=0;
    FILE *stream=NULL;
    /* A failed freopen closes stderr. Restore a valid sink so a read-only
       or locked log directory cannot turn later diagnostics into a crash. */
    if(freopen_s(&stream,path,"w",stderr))freopen_s(&stream,"NUL","w",stderr);
    if(stream){
        /* freopen replaces the CRT handle; held-image children inherit the
           Win32 standard handles, which must follow that replacement. */
        HANDLE log=(HANDLE)_get_osfhandle(_fileno(stderr));
        SetStdHandle(STD_ERROR_HANDLE,log);SetStdHandle(STD_OUTPUT_HANDLE,log);
        setvbuf(stderr,NULL,_IONBF,0);fprintf(stderr,"[startup] pid=%lu log opened\n",GetCurrentProcessId());
    }
}
static const char *basename_of(const char *path) {
    const char *base=path?path:"win.ini";
    for(const char *p=base;*p;p++)if(*p=='\\'||*p=='/')base=p+1;
    return *base?base:"win.ini";
}
static const char *settings_path(const char *file,char path[MAX_PATH]) {
    _snprintf(path,MAX_PATH,"%s\\%s",settings_root,basename_of(file));path[MAX_PATH-1]=0;return path;
}
static DWORD WINAPI profile_get(LPCSTR section,LPCSTR key,LPCSTR fallback,LPSTR output,DWORD size) {
    char path[MAX_PATH];return GetPrivateProfileStringA(section,key,fallback,output,size,settings_path("win.ini",path));
}
static BOOL WINAPI profile_write(LPCSTR section,LPCSTR key,LPCSTR value) {
    char path[MAX_PATH];return WritePrivateProfileStringA(section,key,value,settings_path("win.ini",path));
}
static DWORD WINAPI private_get(LPCSTR section,LPCSTR key,LPCSTR fallback,LPSTR output,DWORD size,LPCSTR file) {
    char path[MAX_PATH];return GetPrivateProfileStringA(section,key,fallback,output,size,settings_path(file,path));
}
static UINT WINAPI private_int(LPCSTR section,LPCSTR key,INT fallback,LPCSTR file) {
    char path[MAX_PATH];return GetPrivateProfileIntA(section,key,fallback,settings_path(file,path));
}
static BOOL WINAPI private_write(LPCSTR section,LPCSTR key,LPCSTR value,LPCSTR file) {
    char path[MAX_PATH];return WritePrivateProfileStringA(section,key,value,settings_path(file,path));
}
static HMMIO WINAPI profile_mmio_open(LPSTR file,LPMMIOINFO info,DWORD flags) {
    char path[MAX_PATH];const char *base=basename_of(file),*ext=strrchr(base,'.');
    int save=ext&&!_stricmp(ext,".SAV");int keymap=ext&&!_stricmp(ext,".MAP")&&(!_strnicmp(base,"GKEY",4)||!_strnicmp(base,"GJOY",4));
    if(file&&(save||keymap)&&!(flags&(MMIO_PARSE|MMIO_GETTEMP))){
        _snprintf(path,sizeof path,"%s\\%s",save?saves_root:settings_root,base);path[MAX_PATH-1]=0;
        if((flags&(MMIO_WRITE|MMIO_READWRITE|MMIO_CREATE|MMIO_DELETE))||GetFileAttributesA(path)!=INVALID_FILE_ATTRIBUTES){
            fprintf(stderr,"[save-file] %s -> %s flags=%lX\n",base,path,flags);return mmioOpenA(path,info,flags);
        }
    }
    return mmioOpenA(file,info,flags);
}
int gnome_profile_init(void) {
    if(!resolve_root())return 0;
    if(!CreateDirectoryA(user_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    _snprintf(settings_root,sizeof settings_root,"%s\\Settings",user_root);_snprintf(saves_root,sizeof saves_root,"%s\\Saves",user_root);
    if(!CreateDirectoryA(settings_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    if(!CreateDirectoryA(saves_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    native32_redirect("GetProfileStringA",profile_get);native32_redirect("WriteProfileStringA",profile_write);
    native32_redirect("GetPrivateProfileStringA",private_get);native32_redirect("GetPrivateProfileIntA",private_int);native32_redirect("WritePrivateProfileStringA",private_write);
    native32_redirect("mmioOpenA",profile_mmio_open);
    unsigned hash=2166136261u;for(const char *p=user_root;*p;p++)hash=(hash^(unsigned char)*p)*16777619u;
    char box[64];_snprintf(box,sizeof box,"GNomeStatic-%08X",hash);
    if(!native32_registry_sandbox(box))return 0;
    fprintf(stderr,"[profile] saves=%s settings=%s registry=%s\n",saves_root,settings_root,box);return 1;
}
