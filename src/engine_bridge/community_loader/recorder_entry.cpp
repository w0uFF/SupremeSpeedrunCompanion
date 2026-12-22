// Separate opt-in native capture candidate. No engine-call hooks, injection
// mechanism, simulation reads/writes or external recorder. The reviewed
// community launcher must load this library; the original inert ABI is intact.
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <atomic>
#include <cwchar>
#include <iterator>
#include "src/modules/recorder/adapters/windows/native_recording.hpp"

namespace {
namespace fs=std::filesystem;
using namespace supreme::recorder::win;
std::atomic_bool started{false};
bool host_is_supreme()noexcept{
    wchar_t image[32768]{};
    const auto size=GetModuleFileNameW(nullptr,image,static_cast<DWORD>(std::size(image)));
    if(!size || size>=std::size(image))return false;
    const auto* base=wcsrchr(image,L'\\');
    return CompareStringOrdinal(base?base+1:image,-1,L"Supreme.exe",-1,TRUE)==CSTR_EQUAL;
}
bool down()noexcept{return (GetAsyncKeyState(VK_F9)&0x8000)!=0;}
fs::path capture_root(){
    PWSTR known=nullptr;
    winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&known));
    fs::path root;
    try{root=fs::path(known)/L"SupremeSpeedrunCompanion"/L"Recordings";}catch(...){CoTaskMemFree(known);throw;}
    CoTaskMemFree(known);
    // Verify each existing ancestor before creating the next directory.
    auto current=root.root_path();
    for(const auto& part:root.relative_path()){
        current/=part;
        const auto attr=GetFileAttributesW(current.c_str());
        if(attr==INVALID_FILE_ATTRIBUTES){
            if(!CreateDirectoryW(current.c_str(),nullptr))throw std::runtime_error("capture directory creation");
        }else if(!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("capture directory unsafe");
    }
    return root;
}
void debug(const char* message)noexcept{OutputDebugStringA(message);OutputDebugStringA("\n");}
void log(const fs::path& root,const std::string& message)noexcept{
    try{
        const auto path=root/L"ssc-recorder.log";
        const auto attr=GetFileAttributesW(path.c_str());
        if(attr!=INVALID_FILE_ATTRIBUTES && (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return;
        if(attr!=INVALID_FILE_ATTRIBUTES && (fs::hard_link_count(path)!=1 || fs::file_size(path)>1024*1024))return;
        std::ofstream out(path,std::ios::app);out<<message<<'\n';
    }catch(...){}
}
DWORD WINAPI capture_thread(void*)noexcept{
    try{
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment{~Apartment(){winrt::uninit_apartment();}} apartment;
        const auto root=capture_root();
        log(root,"Native capture available: F9 starts/stops when Supreme is focused. No automatic race identity.");
        bool prior=down();std::uint64_t capture_id=0;
        for(;;){
            const auto focused=GetForegroundWindow();
            const bool key=down();
            if(key && !prior && owned_window(focused)){
                bool was_down=true;
                log(root,"Manual recording requested.");
                try{
                    record_game_window(focused,root,++capture_id,[&](){
                        const bool next=down();
                        const bool pressed=next&&!was_down&&GetForegroundWindow()==focused;
                        was_down=next;return pressed;
                    },[&](const std::string& token){log(root,"Recording: "+token);});
                    log(root,"Recording finalized; original race time/identity unverified.");
                }catch(const winrt::hresult_error& e){log(root,"Capture incomplete: Windows capture error "+std::to_string(e.code().value));}
                 catch(const std::exception& e){log(root,std::string("Capture incomplete: ")+e.what());}
                prior=down(); // holding F9 never starts another recording.
                Sleep(25);continue;
            }
            prior=key;Sleep(25);
        }
    }catch(const std::exception& e){debug(e.what());}
     catch(...){debug("SSC capture initialization failed");}
    return 0;
}
}
extern "C" int __cdecl SSCInitialize() noexcept{
    if(!host_is_supreme())return 0;
    if(started.exchange(true))return 1;
    // The launcher retains loaded native mods until process exit.
    // No work from DllMain and no live unloading supported.
    const auto thread=CreateThread(nullptr,0,capture_thread,nullptr,0,nullptr);
    if(!thread){started=false;return 0;}
    CloseHandle(thread);return 1;
}
