#include "env.h"
// Original CD commands drive local PCM tracks through native XAudio2.9.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <xaudio2.h>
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
    static unsigned diagnostic_calls;if(getenv("GNOME_NATIVE_PROBE")&&diagnostic_calls++<30)fprintf(stderr,"[cd-command] msg=%X flags=%08lX\n",message,(DWORD)flags);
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
extern "C" void gnome_audio_init(const char *directory){
    game_directory=directory;const char *mute=getenv("PCRECOMP_MUTE");muted=mute&&*mute&&strcmp(mute,"0");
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
