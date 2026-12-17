#include "win.hpp"
#include <mmsystem.h>
#include <shlobj.h>
#include <fstream>
#include <filesystem>
namespace wt {
Str recordingPath(bool yellow) { wchar_t b[MAX_PATH]={}; if (SHGetFolderPathW(nullptr,CSIDL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,b)!=S_OK) return {}; Str d=Str(b)+L"\\WirelessTray"; CreateDirectoryW(d.c_str(),nullptr); return d+(yellow?L"\\yellow.wav":L"\\red.wav"); }
Str deviceRecording(const Str& id,bool yellow) {
    auto base=recordingPath(yellow); if(base.empty()) return {};
    std::uint64_t hash=14695981039346656037ULL;
    for(auto c:id){hash^=std::uint32_t(c);hash*=1099511628211ULL;}
    return base.substr(0,base.size()-4)+L"-"+std::to_wstring(hash)+L".wav";
}
void playRecording(const Str& path) { if (!path.empty()) PlaySoundW(path.c_str(),nullptr,SND_FILENAME|SND_ASYNC|SND_NODEFAULT); }
bool recordWav(HWND,const Str& path) {
    if (path.empty()) return false;
    WAVEFORMATEX fmt{}; fmt.wFormatTag=WAVE_FORMAT_PCM;fmt.nChannels=1;fmt.nSamplesPerSec=16000;fmt.wBitsPerSample=16;fmt.nBlockAlign=2;fmt.nAvgBytesPerSec=32000;
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr); if(!event) return false; HWAVEIN in=nullptr;
    if(waveInOpen(&in,WAVE_MAPPER,&fmt,(DWORD_PTR)event,0,CALLBACK_EVENT)!=MMSYSERR_NOERROR){CloseHandle(event);return false;}
    std::vector<BYTE> data(16000*2*5); WAVEHDR hdr{};hdr.lpData=(LPSTR)data.data();hdr.dwBufferLength=(DWORD)data.size();
    bool ok=waveInPrepareHeader(in,&hdr,sizeof(hdr))==MMSYSERR_NOERROR && waveInAddBuffer(in,&hdr,sizeof(hdr))==MMSYSERR_NOERROR && waveInStart(in)==MMSYSERR_NOERROR;
    if(ok) {
        ULONGLONG deadline=GetTickCount64()+5500;
        while (!(hdr.dwFlags & WHDR_DONE) && GetTickCount64()<deadline) WaitForSingleObject(event,100);
    }
    waveInReset(in); if(hdr.dwFlags&WHDR_PREPARED) waveInUnprepareHeader(in,&hdr,sizeof(hdr)); waveInClose(in); CloseHandle(event); if(!ok||!hdr.dwBytesRecorded) return false;
    std::ofstream out(std::filesystem::path(path),std::ios::binary); if(!out) return false; DWORD bytes=hdr.dwBytesRecorded, riff=36+bytes; out.write("RIFF",4);out.write((char*)&riff,4);out.write("WAVEfmt ",8);DWORD fmtSize=16;out.write((char*)&fmtSize,4);out.write((char*)&fmt,16);out.write("data",4);out.write((char*)&bytes,4);out.write((char*)data.data(),bytes); return bool(out);
}
}
