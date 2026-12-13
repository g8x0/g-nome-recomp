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
        /* printf (dplay32's multiplayer log) too: a windowed program starts without a usable stdout. A console or
           pipe given by a test runner is kept. */
        {FILE *o=NULL;
         if(_fileno(stdout)<0||_get_osfhandle(_fileno(stdout))<0){if(!freopen_s(&o,"NUL","w",stdout)&&o)_dup2(_fileno(stderr),_fileno(stdout));}
         setvbuf(stdout,NULL,_IONBF,0);}
    }
}
static const char *basename_of(const char *path) {
    const char *base=path?path:"win.ini";
    for(const char *p=base;*p;p++)if(*p=='\\'||*p=='/')base=p+1;
    return *base?base:"win.ini";
}
/* Set when GNOME_SAVE_DIR is in use: 7THLEVEL.INI then lives beside the saves, because the game
   keeps its save-slot names ([GNomeGames] SAVEGAME_n) and campaign progress ([G-Nome] PdaMNum)
   there, and a save folder without it shows an empty LOAD list. */
static int saves_elsewhere;
static const char *settings_path(const char *file,char path[MAX_PATH]) {
    const char *base=basename_of(file);
    _snprintf(path,MAX_PATH,"%s\\%s",saves_elsewhere&&!_stricmp(base,"7THLEVEL.INI")?saves_root:settings_root,base);path[MAX_PATH-1]=0;return path;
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
/* GNOME_SAVE_DIR (the Companion's "Save folder") moves the save games (*.SAV, GAME > SAVE / LOAD)
   anywhere the player likes, such as a cloud-synced folder. Settings and campaign unlocks stay in
   the profile. %VARIABLES% are expanded. The first time a new folder is used and it holds no
   saves yet, the saves already in the default folder are copied there (never moved or deleted).
   A folder that cannot be created falls back to the default, so a typo never loses a save. */
static void copy_saves(const char *from,const char *to) {
    char pattern[MAX_PATH],src[MAX_PATH],dst[MAX_PATH];WIN32_FIND_DATAA f;HANDLE h;
    _snprintf(pattern,sizeof pattern,"%s\\*.SAV",to);pattern[MAX_PATH-1]=0;
    h=FindFirstFileA(pattern,&f);if(h!=INVALID_HANDLE_VALUE){FindClose(h);return;}   /* already has saves */
    _snprintf(pattern,sizeof pattern,"%s\\*.SAV",from);pattern[MAX_PATH-1]=0;
    h=FindFirstFileA(pattern,&f);if(h==INVALID_HANDLE_VALUE)return;
    do{
        if(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)continue;
        _snprintf(src,sizeof src,"%s\\%s",from,f.cFileName);src[MAX_PATH-1]=0;
        _snprintf(dst,sizeof dst,"%s\\%s",to,f.cFileName);dst[MAX_PATH-1]=0;
        fprintf(stderr,"[profile] copied %s to the save folder: %s\n",f.cFileName,CopyFileA(src,dst,TRUE)?"ok":"failed");
    }while(FindNextFileA(h,&f));
    FindClose(h);
}
static int make_folder(const char *path) {   /* the folder and any missing parents */
    char part[MAX_PATH];size_t n=strlen(path);if(!n||n>=MAX_PATH)return 0;
    for(size_t i=1;i<=n;i++){
        if(path[i]!='\\'&&path[i]!='/'&&path[i])continue;
        memcpy(part,path,i);part[i]=0;
        CreateDirectoryA(part,NULL);   /* drive roots, existing folders and \\server levels just fail */
    }
    DWORD a=GetFileAttributesA(path);return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY);
}
static void choose_save_folder(void) {
    const char *custom=getenv("GNOME_SAVE_DIR");char wanted[MAX_PATH],fallback[MAX_PATH];
    if(!custom)return;while(*custom==' '||*custom=='"')custom++;
    if(!*custom)return;
    DWORD n=ExpandEnvironmentStringsA(custom,wanted,sizeof wanted);if(!n||n>sizeof wanted)return;
    for(char *z=wanted+strlen(wanted);z>wanted&&(z[-1]==' '||z[-1]=='"'||z[-1]=='\\'||z[-1]=='/');)*--z=0;
    if(!wanted[0]||!_stricmp(wanted,saves_root))return;
    if(!((wanted[1]==':'&&(wanted[2]=='\\'||wanted[2]=='/'))||(wanted[0]=='\\'&&wanted[1]=='\\'))){
        fprintf(stderr,"[profile] save folder %s is not a full path (like D:\\Games\\G-Nome Saves); keeping %s\n",wanted,saves_root);return;
    }
    if(!make_folder(wanted)){fprintf(stderr,"[profile] save folder %s cannot be used; keeping %s\n",wanted,saves_root);return;}
    memcpy(fallback,saves_root,sizeof fallback);
    _snprintf(saves_root,sizeof saves_root,"%s",wanted);saves_root[MAX_PATH-1]=0;
    copy_saves(fallback,saves_root);
    char from[MAX_PATH],to[MAX_PATH];   /* the save names and progress, unless the folder has its own */
    _snprintf(from,sizeof from,"%s\\7THLEVEL.INI",settings_root);from[MAX_PATH-1]=0;
    _snprintf(to,sizeof to,"%s\\7THLEVEL.INI",saves_root);to[MAX_PATH-1]=0;
    if(GetFileAttributesA(to)==INVALID_FILE_ATTRIBUTES&&GetFileAttributesA(from)!=INVALID_FILE_ATTRIBUTES)
        fprintf(stderr,"[profile] copied 7THLEVEL.INI (save names, progress) to the save folder: %s\n",CopyFileA(from,to,TRUE)?"ok":"failed");
    saves_elsewhere=1;
}
int gnome_profile_init(void) {
    if(!resolve_root())return 0;
    if(!CreateDirectoryA(user_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    _snprintf(settings_root,sizeof settings_root,"%s\\Settings",user_root);_snprintf(saves_root,sizeof saves_root,"%s\\Saves",user_root);
    if(!CreateDirectoryA(settings_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    if(!CreateDirectoryA(saves_root,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    choose_save_folder();
    native32_redirect("GetProfileStringA",profile_get);native32_redirect("WriteProfileStringA",profile_write);
    native32_redirect("GetPrivateProfileStringA",private_get);native32_redirect("GetPrivateProfileIntA",private_int);native32_redirect("WritePrivateProfileStringA",private_write);
    native32_redirect("mmioOpenA",profile_mmio_open);
    unsigned hash=2166136261u;for(const char *p=user_root;*p;p++)hash=(hash^(unsigned char)*p)*16777619u;
    char box[64];_snprintf(box,sizeof box,"GNomeStatic-%08X",hash);
    if(!native32_registry_sandbox(box))return 0;
    fprintf(stderr,"[profile] saves=%s settings=%s registry=%s\n",saves_root,settings_root,box);return 1;
}
