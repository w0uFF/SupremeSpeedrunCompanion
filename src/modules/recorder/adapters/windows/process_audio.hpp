#pragma once
#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <audioclientactivationparams.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <stdexcept>
#include <utility>
#include "src/modules/recorder/public/live_audio_blocks.hpp"

namespace supreme::recorder::win {
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::FtmBase;
inline void check_audio(HRESULT hr,const char* stage) {
    if(FAILED(hr))throw std::runtime_error(stage);
}
// The callback owns its activation parameters and event, including when
// activation completes after the requesting thread's timeout.
class LoopbackCompletion final:public RuntimeClass<RuntimeClassFlags<ClassicCom>,FtmBase,IActivateAudioInterfaceCompletionHandler> {
    HANDLE ready_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    AUDIOCLIENT_ACTIVATION_PARAMS parameters_{};
    PROPVARIANT activation_{};
public:
    HRESULT result=E_PENDING;
    ComPtr<IAudioClient> client;
    LoopbackCompletion(){
        parameters_.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        parameters_.ProcessLoopbackParams.TargetProcessId=GetCurrentProcessId();
        parameters_.ProcessLoopbackParams.ProcessLoopbackMode=PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        activation_.vt=VT_BLOB;
        activation_.blob.cbSize=static_cast<ULONG>(sizeof(parameters_));
        activation_.blob.pBlobData=reinterpret_cast<BYTE*>(&parameters_);
    }
    ~LoopbackCompletion(){if(ready_)CloseHandle(ready_);}
    HRESULT activate(IActivateAudioInterfaceAsyncOperation** operation){
        if(!ready_)return E_OUTOFMEMORY;
        return ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),
                                           &activation_,this,operation);
    }
    bool wait()const noexcept{return ready_ && WaitForSingleObject(ready_,5000)==WAIT_OBJECT_0;}
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
        HRESULT activation=E_FAIL;
        ComPtr<IUnknown> unknown;
        result=operation->GetActivateResult(&activation,unknown.GetAddressOf());
        if(SUCCEEDED(result))result=activation;
        if(SUCCEEDED(result))result=unknown?unknown.As(&client):E_POINTER;
        SetEvent(ready_);
        return S_OK;
    }
};
class ProcessAudio {
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;
    bool running_=false,observed_=false,signal_=false;
    LiveAudioBlocks blocks_;
public:
    ProcessAudio(){
        auto completion=Make<LoopbackCompletion>();
        if(!completion)throw std::runtime_error("loopback completion allocation");
        ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
        check_audio(completion->activate(operation.GetAddressOf()),"process loopback activation");
        if(!completion->wait())throw std::runtime_error("process loopback timeout");
        check_audio(completion->result,"process loopback completion");
        client_=completion->client;
        WAVEFORMATEX format{};
        format.wFormatTag=WAVE_FORMAT_PCM;format.nChannels=2;format.nSamplesPerSec=48000;
        format.wBitsPerSample=16;format.nBlockAlign=4;format.nAvgBytesPerSec=192000;
        check_audio(client_->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,
                                        10000000,0,&format,nullptr),"process loopback format");
        check_audio(client_->GetService(IID_PPV_ARGS(capture_.GetAddressOf())),"process loopback service");
    }
    ProcessAudio(const ProcessAudio&)=delete;
    ProcessAudio& operator=(const ProcessAudio&)=delete;
    ~ProcessAudio(){if(running_)client_->Stop();}
    void start(){check_audio(client_->Start(),"process loopback start");running_=true;}
    void stop(){if(running_){check_audio(client_->Stop(),"process loopback stop");running_=false;}}
    bool signal()const noexcept{return signal_;}
    std::size_t trailing_frames()const noexcept{return blocks_.trailing_frames();}

    // Drain bounded batches to avoid starving video. A failure is an
    // incomplete capture; never use system-wide audio as a fallback.
    template<class Emit> void drain(std::uint64_t epoch,Emit emit){
        for(unsigned i=0;i<64;++i){
            UINT32 available=0;
            check_audio(capture_->GetNextPacketSize(&available),"loopback packet size");
            if(!available)return;
            BYTE* data=nullptr;UINT32 frames=0;DWORD flags=0;UINT64 position=0,qpc=0;
            check_audio(capture_->GetBuffer(&data,&frames,&flags,&position,&qpc),"loopback packet");
            try{
                if(!frames)throw std::runtime_error("empty loopback packet");
                if(flags&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)throw std::runtime_error("loopback invalid timestamp");
                if(observed_ && (flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))
                    throw std::runtime_error("loopback discontinuity");
                const bool silent=(flags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
                if(frames>mf::pcm_rate || (!silent&&!data))throw std::runtime_error("loopback packet layout");
                if(qpc>=epoch){
                    if(!silent && !signal_){
                        for(std::size_t j=0;j<static_cast<std::size_t>(frames)*mf::pcm_align;++j)
                            if(data[j]){signal_=true;break;}
                    }
                    blocks_.push(data,frames,position,qpc-epoch,silent,emit);
                    observed_=true;
                }else if(observed_)throw std::runtime_error("loopback timestamp reversed");
            }catch(...){(void)capture_->ReleaseBuffer(frames);throw;}
            check_audio(capture_->ReleaseBuffer(frames),"loopback release packet");
        }
    }
};
}
