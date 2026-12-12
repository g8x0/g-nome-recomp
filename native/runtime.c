/* Ensure callbacks execute the compiled lift even on DEP-disabled hosts.
 * The policy is confined to this program's child process. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
static BOOL WINAPI gnome_create_process(LPCSTR app,LPSTR cmd,LPSECURITY_ATTRIBUTES pa,
    LPSECURITY_ATTRIBUTES ta,BOOL inherit,DWORD flags,LPVOID env,LPCSTR cwd,
    LPSTARTUPINFOA startup,LPPROCESS_INFORMATION process) {
    STARTUPINFOEXA ex={0};SIZE_T size=0;
    ex.StartupInfo=*startup;ex.StartupInfo.cb=sizeof ex;
    InitializeProcThreadAttributeList(NULL,1,0,&size);
    ex.lpAttributeList=HeapAlloc(GetProcessHeap(),0,size);
    if(!ex.lpAttributeList)return FALSE;
    DWORD policy=PROCESS_CREATION_MITIGATION_POLICY_DEP_ENABLE;
    BOOL ok=InitializeProcThreadAttributeList(ex.lpAttributeList,1,0,&size);
    if(ok)ok=UpdateProcThreadAttribute(ex.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY,&policy,sizeof policy,NULL,NULL);
    if(ok)ok=CreateProcessA(app,cmd,pa,ta,inherit,flags|EXTENDED_STARTUPINFO_PRESENT,env,cwd,&ex.StartupInfo,process);
    DWORD error=GetLastError();DeleteProcThreadAttributeList(ex.lpAttributeList);HeapFree(GetProcessHeap(),0,ex.lpAttributeList);SetLastError(error);return ok;
}
#define CreateProcessA gnome_create_process
#include "../.tools/pcrecomp/runtime/native32/native32.c"
