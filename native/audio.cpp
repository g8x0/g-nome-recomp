#include "env.h"
// Original CD commands drive local PCM tracks through native XAudio2.9.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <xaudio2.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include <atomic>
#include <algorithm>
extern "C" void native32_redirect(const char*,void*);
namespace {
constexpr MCIDEVICEID disc_id=0x474E;
std::string game_directory;
IXAudio2 *engine=nullptr;
IXAudio2MasteringVoice *master=nullptr;
IXAudio2SourceVoice *voice=nullptr;
std::vector<BYTE> pcm;
WAVEFORMATEX format{};
struct Track {DWORD frames=0,rate=44100;};
Track tracks[21];
DWORD time_format=MCI_FORMAT_MSF,track_number=2,offset_samples=0,range_samples=0;
DWORD channel_volume=0xFFFFFFFF;
std::atomic<DWORD> mode{MCI_MODE_STOP};
std::atomic<HWND> notify_window{nullptr};
bool initialized=false,muted=false;
float music_gain=1.0f;
bool balance_com=false;DWORD com_thread=0;
struct Callback final:IXAudio2VoiceCallback {
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnStreamEnd() override {mode=MCI_MODE_STOP;HWND w=notify_window.exchange(nullptr);if(w)PostMessageA(w,MM_MCINOTIFY,MCI_NOTIFY_SUCCESSFUL,disc_id);}
    void STDMETHODCALLTYPE OnBufferStart(void*) override {}
    void STDMETHODCALLTYPE OnBufferEnd(void*) override {}
    void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
    void STDMETHODCALLTYPE OnVoiceError(void*,HRESULT error) override {mode=MCI_MODE_STOP;fprintf(stderr,"[music] XAudio2 voice error %08lX\n",error);}
} callback;
bool wave_file(DWORD number,bool load) {
    char filename[MAX_PATH];_snprintf(filename,sizeof filename,"%s\\TRACK%02lu.WAV",game_directory.c_str(),number);
    FILE *f=fopen(filename,"rb");if(!f)return false;
    char header[12];if(fread(header,1,12,f)!=12||memcmp(header,"RIFF",4)||memcmp(header+8,"WAVE",4)){fclose(f);return false;}
    WAVEFORMATEX wf{};DWORD data_size=0;long data_at=0;
    for(;;){char tag[4];DWORD size;if(fread(tag,1,4,f)!=4||fread(&size,4,1,f)!=1)break;long at=ftell(f);if(size>512u*1024*1024)break;
        if(!memcmp(tag,"fmt ",4)&&size>=16)fread(&wf,1,std::min<size_t>(size,sizeof wf),f);
        if(!memcmp(tag,"data",4)){data_size=size;data_at=at;}
        if(data_at&&wf.wFormatTag)break;if(fseek(f,at+size+(size&1),SEEK_SET))break;
    }
    bool ok=wf.wFormatTag==WAVE_FORMAT_PCM&&wf.nChannels==2&&wf.nSamplesPerSec==44100&&wf.wBitsPerSample==16&&wf.nBlockAlign==4&&data_size&&!(data_size%4);
    if(ok){tracks[number]={data_size/wf.nBlockAlign,wf.nSamplesPerSec};
        if(load){format=wf;pcm.resize(data_size);ok=!fseek(f,data_at,SEEK_SET)&&fread(pcm.data(),1,data_size,f)==data_size;}}
    fclose(f);return ok;
}
void stop_voice() {notify_window=nullptr;if(voice){voice->Stop();voice->DestroyVoice();voice=nullptr;}pcm.clear();mode=MCI_MODE_STOP;}
bool audio_device() {
    if(engine)return true;
    if(!balance_com){HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);if(SUCCEEDED(com)){balance_com=true;com_thread=GetCurrentThreadId();}else if(com!=RPC_E_CHANGED_MODE)return false;}
    HRESULT hr=XAudio2Create(&engine,0,XAUDIO2_DEFAULT_PROCESSOR);
    if(SUCCEEDED(hr))hr=engine->CreateMasteringVoice(&master);
    if(FAILED(hr)){fprintf(stderr,"[music] XAudio2 device unavailable %08lX\n",hr);if(engine){engine->Release();engine=nullptr;}return false;}
    master->SetVolume(muted?0.0f:music_gain);return true;
}
void apply_volume() {if(voice){float channels[]={LOWORD(channel_volume)/65535.0f,HIWORD(channel_volume)/65535.0f};voice->SetChannelVolumes(2,channels);}}
bool play_track(DWORD number,DWORD begin,DWORD length,HWND notify) {
    stop_voice();if(number<2||number>20||!wave_file(number,true)||!audio_device())return false;
    if(begin>=tracks[number].frames)return false;
    length=std::min(length?length:tracks[number].frames-begin,tracks[number].frames-begin);
    HRESULT hr=engine->CreateSourceVoice(&voice,&format,0,XAUDIO2_DEFAULT_FREQ_RATIO,&callback);
    if(FAILED(hr))return false;
    XAUDIO2_BUFFER buffer{};buffer.Flags=XAUDIO2_END_OF_STREAM;buffer.AudioBytes=(UINT32)pcm.size();buffer.pAudioData=pcm.data();buffer.PlayBegin=begin;buffer.PlayLength=length;
    hr=voice->SubmitSourceBuffer(&buffer);if(FAILED(hr)){stop_voice();return false;}
    track_number=number;offset_samples=begin;range_samples=length;notify_window=notify;mode=MCI_MODE_PLAY;apply_volume();
    hr=voice->Start();if(FAILED(hr)){stop_voice();return false;}
    fprintf(stderr,"[music] XAudio2.9 track=%lu samples=%lu+%lu muted=%d\n",number,begin,length,muted);return true;
}
DWORD position_samples() {if(!voice)return offset_samples;if(mode==MCI_MODE_STOP)return offset_samples+range_samples;XAUDIO2_VOICE_STATE state{};voice->GetState(&state);return offset_samples+(DWORD)state.SamplesPlayed;}
DWORD msf(DWORD frames) {return MCI_MAKE_MSF(frames/4500,(frames/75)%60,frames%75);}
DWORD to_frames(DWORD value) {return (MCI_MSF_MINUTE(value)*60+MCI_MSF_SECOND(value))*75+MCI_MSF_FRAME(value);}
DWORD length_value(DWORD samples,DWORD rate) {return time_format==MCI_FORMAT_MILLISECONDS?(DWORD)((UINT64)samples*1000/rate):msf((DWORD)((UINT64)samples*75/rate));}
bool cd_type(DWORD_PTR flags,const MCI_OPEN_PARMSA *p) {
    if(!p||!(flags&MCI_OPEN_TYPE))return false;
    if(flags&MCI_OPEN_TYPE_ID)return (UINT_PTR)p->lpstrDeviceType==MCI_DEVTYPE_CD_AUDIO;
    return p->lpstrDeviceType&&!_stricmp(p->lpstrDeviceType,"cdaudio");
}
MCIERROR WINAPI cd_command(MCIDEVICEID device,UINT message,DWORD_PTR flags,DWORD_PTR parameters) {
    if(message==MCI_OPEN&&cd_type(flags,(MCI_OPEN_PARMSA*)parameters)){
        if(!initialized)return MCIERR_DEVICE_NOT_READY;
        auto *p=(MCI_OPEN_PARMSA*)parameters;p->wDeviceID=disc_id;fprintf(stderr,"[music] opened local CD audio (tracks02-20)\n");return 0;
    }
    if(device!=disc_id)return mciSendCommandA(device,message,flags,parameters);
    static unsigned diagnostic_calls;static int all=-1;if(all<0)all=getenv("GNOME_TRACE_AUDIO")&&atoi(getenv("GNOME_TRACE_AUDIO"));
    if(all||(getenv("GNOME_NATIVE_PROBE")&&diagnostic_calls++<30))fprintf(stderr,"[cd-command] t=%lu msg=%X flags=%08lX arg=%08lX mode=%lu\n",GetTickCount(),message,(DWORD)flags,!parameters?0:message==MCI_PLAY?(DWORD)((MCI_PLAY_PARMS*)parameters)->dwFrom:message==MCI_STATUS?(DWORD)((MCI_STATUS_PARMS*)parameters)->dwItem:0,(DWORD)mode);
    switch(message){
    case MCI_CLOSE:stop_voice();return 0;
    case MCI_SET:{auto *p=(MCI_SET_PARMS*)parameters;if((flags&MCI_SET_TIME_FORMAT)&&p){if(p->dwTimeFormat!=MCI_FORMAT_TMSF&&p->dwTimeFormat!=MCI_FORMAT_MSF&&p->dwTimeFormat!=MCI_FORMAT_MILLISECONDS)return MCIERR_BAD_TIME_FORMAT;time_format=p->dwTimeFormat;}return 0;}
    case MCI_GETDEVCAPS:{auto *p=(MCI_GETDEVCAPS_PARMS*)parameters;if(!p)return MCIERR_NULL_PARAMETER_BLOCK;p->dwReturn=p->dwItem==MCI_GETDEVCAPS_DEVICE_TYPE?MCI_DEVTYPE_CD_AUDIO:p->dwItem==MCI_GETDEVCAPS_USES_FILES?0:1;return 0;}
    case MCI_STATUS:{auto *p=(MCI_STATUS_PARMS*)parameters;if(!p)return MCIERR_NULL_PARAMETER_BLOCK;DWORD t=(flags&MCI_TRACK)?p->dwTrack:track_number;if(t<1||t>20)return MCIERR_OUTOFRANGE;
        switch(p->dwItem){case MCI_STATUS_NUMBER_OF_TRACKS:p->dwReturn=20;break;case MCI_STATUS_CURRENT_TRACK:p->dwReturn=track_number;break;case MCI_STATUS_MODE:p->dwReturn=mode;break;case MCI_STATUS_READY:case MCI_STATUS_MEDIA_PRESENT:p->dwReturn=TRUE;break;case MCI_STATUS_TIME_FORMAT:p->dwReturn=time_format;break;
        case MCI_STATUS_LENGTH:{if(flags&MCI_TRACK)p->dwReturn=length_value(tracks[t].frames,tracks[t].rate);else{UINT64 samples=0;for(int i=2;i<=20;i++)samples+=tracks[i].frames;p->dwReturn=length_value((DWORD)samples,44100);}break;}
        case MCI_STATUS_POSITION:{DWORD pos=(flags&MCI_TRACK)?0:position_samples();p->dwReturn=time_format==MCI_FORMAT_TMSF?MCI_MAKE_TMSF(t,pos/44100/60,(pos/44100)%60,(pos%44100)*75/44100):length_value(pos,44100);break;}
        case MCI_CDA_STATUS_TYPE_TRACK:p->dwReturn=t==1?MCI_CDA_TRACK_OTHER:MCI_CDA_TRACK_AUDIO;break;
        default:return MCIERR_UNSUPPORTED_FUNCTION;}return 0;}
    case MCI_PLAY:{auto *p=(MCI_PLAY_PARMS*)parameters;if(!p)return MCIERR_NULL_PARAMETER_BLOCK;DWORD t=track_number,begin=position_samples(),length=0;
        if(flags&MCI_FROM){if(time_format==MCI_FORMAT_TMSF){t=MCI_TMSF_TRACK(p->dwFrom);begin=((MCI_TMSF_MINUTE(p->dwFrom)*60+MCI_TMSF_SECOND(p->dwFrom))*75+MCI_TMSF_FRAME(p->dwFrom))*588;}else begin=time_format==MCI_FORMAT_MILLISECONDS?(DWORD)((UINT64)p->dwFrom*44100/1000):to_frames(p->dwFrom)*588;}
        if(t<2||t>20)return MCIERR_OUTOFRANGE;
        if(flags&MCI_TO){DWORD end=time_format==MCI_FORMAT_TMSF&&MCI_TMSF_TRACK(p->dwTo)!=t?tracks[t].frames:time_format==MCI_FORMAT_TMSF?((MCI_TMSF_MINUTE(p->dwTo)*60+MCI_TMSF_SECOND(p->dwTo))*75+MCI_TMSF_FRAME(p->dwTo))*588:time_format==MCI_FORMAT_MILLISECONDS?(DWORD)((UINT64)p->dwTo*44100/1000):to_frames(p->dwTo)*588;if(end<=begin)return MCIERR_OUTOFRANGE;length=end-begin;}
        return play_track(t,begin,length,(flags&MCI_NOTIFY)?(HWND)p->dwCallback:nullptr)?0:MCIERR_DEVICE_NOT_READY;}
    case MCI_STOP:stop_voice();offset_samples=0;return 0;
    case MCI_PAUSE:if(voice)voice->Stop();mode=MCI_MODE_PAUSE;return 0;
    case MCI_RESUME:if(voice){voice->Start();mode=MCI_MODE_PLAY;}return 0;
    case MCI_SEEK:{auto *p=(MCI_SEEK_PARMS*)parameters;stop_voice();offset_samples=0;if((flags&MCI_TO)&&p&&time_format==MCI_FORMAT_TMSF){track_number=MCI_TMSF_TRACK(p->dwTo);offset_samples=((MCI_TMSF_MINUTE(p->dwTo)*60+MCI_TMSF_SECOND(p->dwTo))*75+MCI_TMSF_FRAME(p->dwTo))*588;}return 0;}
    default:return MCIERR_UNSUPPORTED_FUNCTION;
    }
}
UINT WINAPI cd_aux_count(){return 1;}
MMRESULT WINAPI cd_aux_caps(UINT_PTR, LPAUXCAPSA caps,UINT size){if(!caps)return MMSYSERR_INVALPARAM;AUXCAPSA c{};c.wMid=MM_MICROSOFT;c.wPid=1;c.vDriverVersion=0x100;strcpy_s(c.szPname,"G-Nome XAudio2 Music");c.wTechnology=AUXCAPS_CDAUDIO;c.dwSupport=AUXCAPS_VOLUME|AUXCAPS_LRVOLUME;memcpy(caps,&c,std::min<size_t>(size,sizeof c));return 0;}
MMRESULT WINAPI cd_aux_get(UINT,LPDWORD volume){if(!volume)return MMSYSERR_INVALPARAM;*volume=channel_volume;return 0;}
MMRESULT WINAPI cd_aux_set(UINT,DWORD volume){channel_volume=volume;apply_volume();return 0;}
}
/* GNOME_TRACE_AUDIO=1: the game's waveOut sound-effect calls pass through to winmm and are logged
   (writes summarised once a second per device), with every CD music command, so a sound that goes
   quiet can be pinned to the call that stopped it. Calls with guest callbacks are not wrapped. */
static DWORD WINAPI session_meter(LPVOID);
namespace audio_trace {
bool tracing;DWORD t0;std::atomic<LONG> writes{0};HWAVEOUT last_device=nullptr;
typedef MMRESULT (WINAPI *write_fn)(HWAVEOUT,LPWAVEHDR,UINT);typedef MMRESULT (WINAPI *one_fn)(HWAVEOUT);
write_fn real_write;one_fn real_reset,real_close,real_pause,real_restart;
double now(){return (GetTickCount()-t0)/1000.0;}
void tick(){static DWORD last;DWORD t=GetTickCount();if(t-last>=1000){if(last)fprintf(stderr,"[sfx] %.1fs writes/s=%ld device=%p\n",now(),writes.exchange(0),(void*)last_device);last=t;}}
MMRESULT WINAPI write(HWAVEOUT h,LPWAVEHDR w,UINT n){last_device=h;writes++;tick();return real_write(h,w,n);}
MMRESULT WINAPI reset(HWAVEOUT h){MMRESULT r=real_reset(h);fprintf(stderr,"[sfx] %.2fs waveOutReset(%p)=%u\n",now(),(void*)h,r);return r;}
MMRESULT WINAPI close(HWAVEOUT h){MMRESULT r=real_close(h);fprintf(stderr,"[sfx] %.2fs waveOutClose(%p)=%u\n",now(),(void*)h,r);return r;}
MMRESULT WINAPI pause(HWAVEOUT h){MMRESULT r=real_pause(h);fprintf(stderr,"[sfx] %.2fs waveOutPause(%p)=%u\n",now(),(void*)h,r);return r;}
MMRESULT WINAPI restart(HWAVEOUT h){MMRESULT r=real_restart(h);fprintf(stderr,"[sfx] %.2fs waveOutRestart(%p)=%u\n",now(),(void*)h,r);return r;}
typedef HRESULT (WINAPI *dsc_fn)(const GUID*,void**,void*);dsc_fn real_dsc;
/* DirectSound: the real vtables are patched once (process-wide) so buffer creation, Play, Stop and
   Release are logged. Guest code calls through the same vtable pointers, so nothing else changes. */
typedef HRESULT (WINAPI *create_fn)(void*,const void*,void**,void*);typedef HRESULT (WINAPI *play_fn)(void*,DWORD,DWORD,DWORD);
typedef HRESULT (WINAPI *stop_fn)(void*);typedef ULONG (WINAPI *release_fn)(void*);typedef HRESULT (WINAPI *dup_fn)(void*,void*,void**);
create_fn real_create;dup_fn real_dup;
typedef HRESULT (WINAPI *coop_fn)(void*,HWND,DWORD);coop_fn real_coop;
HRESULT WINAPI ds_coop(void *ds,HWND w,DWORD level){HRESULT r=real_coop(ds,w,level);char c[64]="";GetClassNameA(w,c,64);if(tracing)fprintf(stderr,"[sfx] %.2fs SetCooperativeLevel(%p hwnd=%p %s level=%lu)=%08lX foreground=%p\n",now(),ds,(void*)w,c,level,r,(void*)GetForegroundWindow());return r;}
/* primary and secondary buffers have different vtables: remember the originals per vtable */
struct Vt{void **vt;play_fn play;stop_fn stop;release_fn release;};Vt vts[8];int nvts;
Vt *find(void *b){void **vt=*(void***)b;for(int i=0;i<nvts;i++)if(vts[i].vt==vt)return &vts[i];return nullptr;}
void patch(void **vt,int i,void *fn,void **old){DWORD o;VirtualProtect(&vt[i],sizeof(void*),PAGE_EXECUTE_READWRITE,&o);*old=vt[i];vt[i]=fn;VirtualProtect(&vt[i],sizeof(void*),o,&o);}
HRESULT WINAPI buf_play(void *b,DWORD r1,DWORD prio,DWORD flags){HRESULT r=find(b)->play(b,r1,prio,flags);fprintf(stderr,"[sfx] %.2fs Play(%p,%s)=%08lX\n",now(),b,flags&1?"loop":"once",r);return r;}
HRESULT WINAPI buf_stop(void *b){HRESULT r=find(b)->stop(b);fprintf(stderr,"[sfx] %.2fs Stop(%p)=%08lX\n",now(),b,r);return r;}
ULONG WINAPI buf_release(void *b){ULONG r=find(b)->release(b);if(!r)fprintf(stderr,"[sfx] %.2fs Released(%p)\n",now(),b);return r;}
void patch_buffer(void *b){if(!b||find(b)||nvts==8)return;Vt &v=vts[nvts];v.vt=*(void***)b;nvts++;
    patch(v.vt,2,(void*)buf_release,(void**)&v.release);patch(v.vt,12,(void*)buf_play,(void**)&v.play);patch(v.vt,18,(void*)buf_stop,(void**)&v.stop);}
/* DirectSound mutes a buffer made without DSBCAPS_GLOBALFOCUS whenever Windows thinks the game's
   window is not in front: an alt-tab, a click on another monitor, a fullscreen switch. The game then
   still "plays" the sound (no Stop, nothing to restart) but it is silent until focus is regained
   exactly right. That is the likeliest cause of the menu ambience going quiet. Every secondary
   buffer is made global-focus here; whether the game is heard in the background is decided by
   G-Nome itself (gnome_audio_focus, from the "Keep playing in the background" option). */
HRESULT WINAPI ds_create(void *ds,const void *desc,void **out,void *outer){
    DWORD copy[16]={0};const DWORD *d=(const DWORD*)desc;
    if(d&&d[0]>=20&&d[0]<=sizeof copy&&!(d[1]&1)&&!getenv("GNOME_DIAGNOSTIC_NO_GLOBALFOCUS")){memcpy(copy,d,d[0]);copy[1]|=0x8000;desc=copy;}
    HRESULT r=real_create(ds,desc,out,outer);
    if(tracing)fprintf(stderr,"[sfx] %.2fs CreateSoundBuffer(flags=%08lX bytes=%lu)=%08lX -> %p\n",now(),d?d[1]:0,d?d[2]:0,r,out?*out:nullptr);
    if(tracing&&SUCCEEDED(r)&&out)patch_buffer(*out);return r;}
HRESULT WINAPI ds_dup(void *ds,void *src,void **out){HRESULT r=real_dup(ds,src,out);if(tracing)fprintf(stderr,"[sfx] %.2fs Duplicate(%p)=%08lX -> %p\n",now(),src,r,out?*out:nullptr);if(tracing&&SUCCEEDED(r)&&out)patch_buffer(*out);return r;}
HRESULT WINAPI dsc(const GUID *g,void **out,void *outer){HRESULT r=real_dsc(g,out,outer);if(tracing)fprintf(stderr,"[sfx] %.2fs DirectSoundCreate=%08lX object=%p\n",now(),r,out?*out:nullptr);
    static bool patched;if(SUCCEEDED(r)&&out&&*out&&!patched){patched=true;void **vt=*(void***)*out;patch(vt,3,(void*)ds_create,(void**)&real_create);patch(vt,5,(void*)ds_dup,(void**)&real_dup);patch(vt,6,(void*)ds_coop,(void**)&real_coop);}
    return r;}
void init(){
    const char *e=getenv("GNOME_TRACE_AUDIO");tracing=e&&atoi(e);t0=GetTickCount();
    /* Always: DirectSound is hooked so every buffer is created with DSBCAPS_GLOBALFOCUS (below). */
    if(HMODULE d=LoadLibraryA("dsound.dll")){real_dsc=(dsc_fn)GetProcAddress(d,"DirectSoundCreate");if(real_dsc)native32_redirect("DirectSoundCreate",(void*)dsc);}
    if(!tracing)return;{HANDLE t=CreateThread(nullptr,0,session_meter,nullptr,0,nullptr);if(t)CloseHandle(t);}HMODULE w=LoadLibraryA("winmm.dll");if(!w)return;
    real_write=(write_fn)GetProcAddress(w,"waveOutWrite");real_reset=(one_fn)GetProcAddress(w,"waveOutReset");real_close=(one_fn)GetProcAddress(w,"waveOutClose");
    real_pause=(one_fn)GetProcAddress(w,"waveOutPause");real_restart=(one_fn)GetProcAddress(w,"waveOutRestart");
    native32_redirect("waveOutWrite",(void*)write);native32_redirect("waveOutReset",(void*)reset);native32_redirect("waveOutClose",(void*)close);
    native32_redirect("waveOutPause",(void*)pause);native32_redirect("waveOutRestart",(void*)restart);fprintf(stderr,"[sfx] tracing waveOut and DirectSound\n");
}
}
static DWORD WINAPI session_start(LPVOID);
extern "C" void gnome_audio_init(const char *directory){
    audio_trace::init();
    const char *mute=getenv("PCRECOMP_MUTE"),*option=getenv("GNOME_MUTE");
    game_directory=directory;muted=(mute&&*mute&&strcmp(mute,"0"))||(option&&*option&&strcmp(option,"0"));
    /* The session's mute flag only: the player's own level for G-Nome in the volume mixer is theirs and is left alone. */
    if(HANDLE t=CreateThread(nullptr,0,session_start,(LPVOID)(INT_PTR)muted,0,nullptr)){WaitForSingleObject(t,2000);CloseHandle(t);}
    int found=0;for(int i=2;i<=20;i++)found+=wave_file(i,false);initialized=found==19;
    fprintf(stderr,"[music] validated %d/19 local PCM tracks\n",found);
    native32_redirect("mciSendCommandA",cd_command);native32_redirect("auxGetNumDevs",cd_aux_count);native32_redirect("auxGetDevCapsA",cd_aux_caps);native32_redirect("auxGetVolume",cd_aux_get);native32_redirect("auxSetVolume",cd_aux_set);
}
extern "C" void gnome_audio_set_gain(int percent){music_gain=std::max(0,std::min(100,percent))/100.0f;if(master)master->SetVolume(muted?0.0f:music_gain);}
extern "C" void gnome_audio_shutdown(){stop_voice();if(master){master->DestroyVoice();master=nullptr;}if(engine){engine->Release();engine=nullptr;}if(balance_com&&GetCurrentThreadId()==com_thread){CoUninitialize();balance_com=false;}}
namespace {
int test_notifications=0;
LRESULT CALLBACK music_test_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp){if(message==MM_MCINOTIFY&&wp==MCI_NOTIFY_SUCCESSFUL&&lp==disc_id){test_notifications++;return 0;}return DefWindowProcA(hwnd,message,wp,lp);}
}
extern "C" int gnome_audio_self_test(){
    if(!initialized)return 1;muted=true;
    WNDCLASSA cls{};cls.lpfnWndProc=music_test_proc;cls.hInstance=GetModuleHandleA(nullptr);cls.lpszClassName="GNomeMusicSelfTest";RegisterClassA(&cls);
    HWND window=CreateWindowExA(0,cls.lpszClassName,"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
    if(!window)return 1;
    MCI_OPEN_PARMSA open{};open.lpstrDeviceType="cdaudio";bool ok=!cd_command(0,MCI_OPEN,MCI_OPEN_TYPE,(DWORD_PTR)&open)&&open.wDeviceID==disc_id;
    MCI_SET_PARMS set{};set.dwTimeFormat=MCI_FORMAT_TMSF;ok=ok&&!cd_command(disc_id,MCI_SET,MCI_SET_TIME_FORMAT,(DWORD_PTR)&set);
    MCI_STATUS_PARMS status{};status.dwItem=MCI_STATUS_NUMBER_OF_TRACKS;ok=ok&&!cd_command(disc_id,MCI_STATUS,MCI_STATUS_ITEM,(DWORD_PTR)&status)&&status.dwReturn==20;
    MCI_PLAY_PARMS play{};play.dwCallback=(DWORD_PTR)window;play.dwFrom=MCI_MAKE_TMSF(2,0,1,0);play.dwTo=MCI_MAKE_TMSF(2,0,1,38);
    ok=ok&&!cd_command(disc_id,MCI_PLAY,MCI_FROM|MCI_TO|MCI_NOTIFY,(DWORD_PTR)&play);
    Sleep(80);DWORD advanced=position_samples();ok=ok&&advanced>44100;
    cd_command(disc_id,MCI_PAUSE,0,0);Sleep(40);DWORD paused=position_samples();Sleep(60);DWORD paused_again=position_samples();ok=ok&&paused==paused_again;
    cd_command(disc_id,MCI_RESUME,0,0);
    DWORD deadline=GetTickCount()+2000;while(mode==MCI_MODE_PLAY&&GetTickCount()<deadline){MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}Sleep(2);}
    MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageA(&msg);
    ok=ok&&mode==MCI_MODE_STOP&&test_notifications==1;
    fprintf(stdout,"{\"passed\":%s,\"tracks\":19,\"samples_after_80ms\":%lu,\"pause_position\":%lu,\"pause_position_later\":%lu,\"notifications\":%d,\"muted\":true}\n",ok?"true":"false",advanced,paused,paused_again,test_notifications);
    cd_command(disc_id,MCI_CLOSE,0,0);gnome_audio_shutdown();DestroyWindow(window);return ok?0:1;
}

/* The game in the background: heard or not is G-Nome's decision, not DirectSound's (see ds_create).
   Mutes this process's audio session (effects, dialogue, movies and music alike) while the game is
   behind another window, unless the player chose to keep it playing. The session mute is used, not
   a volume, so the player's own mixer level is never touched. On a worker thread so the game
   thread's COM apartment is left alone. */
static DWORD WINAPI session_mute(LPVOID on){
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);IMMDeviceEnumerator *en=nullptr;IMMDevice *dev=nullptr;IAudioSessionManager *sm=nullptr;ISimpleAudioVolume *sv=nullptr;
    if(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),(void**)&en))&&SUCCEEDED(en->GetDefaultAudioEndpoint(eRender,eConsole,&dev))
       &&SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager),CLSCTX_ALL,nullptr,(void**)&sm))&&SUCCEEDED(sm->GetSimpleAudioVolume(nullptr,FALSE,&sv)))sv->SetMute(on?TRUE:FALSE,nullptr);
    if(sv)sv->Release();if(sm)sm->Release();if(dev)dev->Release();if(en)en->Release();if(SUCCEEDED(com))CoUninitialize();return 0;
}
/* At start: the session muted for the "Mute all sound" option, otherwise unmuted (Windows remembers an app's
   mute flag, so a muted run would leave the next one silent). Earlier builds passed PCRECOMP_MUTE=0, whose
   waveOutSetVolume(NULL,0xFFFFFFFF) set this session's volume to 100% on every start, and PCRECOMP_MUTE=1 set it
   to 0: a level of exactly 0 can only be that leftover, so it alone is put back to full. Any other level stays. */
static DWORD WINAPI session_start(LPVOID on){
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);IMMDeviceEnumerator *en=nullptr;IMMDevice *dev=nullptr;IAudioSessionManager *sm=nullptr;ISimpleAudioVolume *sv=nullptr;
    if(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),(void**)&en))&&SUCCEEDED(en->GetDefaultAudioEndpoint(eRender,eConsole,&dev))
       &&SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager),CLSCTX_ALL,nullptr,(void**)&sm))&&SUCCEEDED(sm->GetSimpleAudioVolume(nullptr,FALSE,&sv))){
        float level=1.0f;if(!on&&SUCCEEDED(sv->GetMasterVolume(&level))&&level==0.0f)sv->SetMasterVolume(1.0f,nullptr);
        sv->SetMute(on?TRUE:FALSE,nullptr);
        fprintf(stderr,"[sound] session %s, mixer level %.0f%% (left as the player set it)\n",on?"muted":"unmuted",level*100);}
    if(sv)sv->Release();if(sm)sm->Release();if(dev)dev->Release();if(en)en->Release();if(SUCCEEDED(com))CoUninitialize();return 0;
}
/* GNOME_TRACE_AUDIO: once a second, this process's own audio-session peak (what the player would
   hear, measured by Windows) and whether the game window is in front: evidence for "is it audible". */
static DWORD WINAPI session_meter(LPVOID){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);IMMDeviceEnumerator *en=nullptr;IMMDevice *dev=nullptr;IAudioSessionManager2 *sm=nullptr;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),(void**)&en))||FAILED(en->GetDefaultAudioEndpoint(eRender,eConsole,&dev))
       ||FAILED(dev->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,(void**)&sm)))return 0;
    DWORD me=GetCurrentProcessId();
    for(;;){Sleep(1000);float peak=0;int found=0;IAudioSessionEnumerator *list=nullptr;
        if(SUCCEEDED(sm->GetSessionEnumerator(&list))){int n=0;list->GetCount(&n);
            for(int i=0;i<n;i++){IAudioSessionControl *c=nullptr;IAudioSessionControl2 *c2=nullptr;IAudioMeterInformation *m=nullptr;
                if(SUCCEEDED(list->GetSession(i,&c))&&SUCCEEDED(c->QueryInterface(__uuidof(IAudioSessionControl2),(void**)&c2))){DWORD pid=0;c2->GetProcessId(&pid);
                    if(pid==me&&SUCCEEDED(c->QueryInterface(__uuidof(IAudioMeterInformation),(void**)&m))){float v=0;m->GetPeakValue(&v);peak=std::max(peak,v);found++;m->Release();}}
                if(c2)c2->Release();if(c)c->Release();}
            list->Release();}
        HWND w=FindWindowA("VIEW_CLASS",nullptr);
        fprintf(stderr,"[meter] %.1fs peak=%.4f sessions=%d front=%d\n",audio_trace::now(),peak,found,w&&GetForegroundWindow()==w);}
}
extern "C" void gnome_audio_focus(int in_front){
    static int last=-1;if(muted||in_front==last)return;last=in_front;
    if(audio_trace::tracing)fprintf(stderr,"[sfx] %.2fs game %s: sound %s\n",audio_trace::now(),in_front?"in front":"in the background",in_front?"on":"muted");
    HANDLE t=CreateThread(nullptr,0,session_mute,(LPVOID)(INT_PTR)!in_front,0,nullptr);if(t)CloseHandle(t);
}
