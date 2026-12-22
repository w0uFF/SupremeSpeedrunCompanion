#pragma once
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <optional>
#include "src/modules/recorder/public/pixel_conversion.hpp"
#include "src/modules/recorder/public/timed_frames.hpp"
#include "src/modules/recorder/public/owned_video_sink.hpp"

namespace supreme::recorder::win {
namespace cap=winrt::Windows::Graphics::Capture;
namespace dx=winrt::Windows::Graphics::DirectX;
inline bool owned_window(HWND window)noexcept{
    DWORD pid=0;
    return window && IsWindow(window) && IsWindowVisible(window) &&
           GetWindowThreadProcessId(window,&pid) && pid==GetCurrentProcessId();
}
class OwnWindowCapture {
    HWND window_;
    winrt::com_ptr<ID3D11Device> device_;
    winrt::com_ptr<ID3D11DeviceContext> context_;
    winrt::com_ptr<ID3D11Texture2D> staging_;
    dx::Direct3D11::IDirect3DDevice runtime_{nullptr};
    cap::GraphicsCaptureItem item_{nullptr};
    cap::Direct3D11CaptureFramePool pool_{nullptr};
    cap::GraphicsCaptureSession session_{nullptr};
    std::uint32_t width_=0,height_=0;
    std::int32_t content_width_=0,content_height_=0;
public:
    explicit OwnWindowCapture(HWND window):window_(window){
        if(!owned_window(window) || !cap::GraphicsCaptureSession::IsSupported())
            throw std::runtime_error("Supreme window capture unavailable");
        auto factory=winrt::get_activation_factory<cap::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        winrt::check_hresult(factory->CreateForWindow(window,winrt::guid_of<cap::GraphicsCaptureItem>(),winrt::put_abi(item_)));
        const auto size=item_.Size();
        if(size.Width<2 || size.Height<2 || size.Width>4096 || size.Height>4096)
            throw std::runtime_error("unsupported capture dimensions");
        content_width_=size.Width;content_height_=size.Height;
        width_=static_cast<std::uint32_t>(size.Width)&~1u;
        height_=static_cast<std::uint32_t>(size.Height)&~1u;
        if(!format().valid())throw std::runtime_error("capture exceeds bounds");
        winrt::check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                                nullptr,0,D3D11_SDK_VERSION,device_.put(),nullptr,context_.put()));
        auto dxgi=device_.as<IDXGIDevice>();winrt::com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(),inspectable.put()));
        runtime_=inspectable.as<dx::Direct3D11::IDirect3DDevice>();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=width_;desc.Height=height_;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        winrt::check_hresult(device_->CreateTexture2D(&desc,nullptr,staging_.put()));
        pool_=cap::Direct3D11CaptureFramePool::CreateFreeThreaded(runtime_,dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,2,size);
        try{session_=pool_.CreateCaptureSession(item_);}catch(...){pool_.Close();throw;}
    }
    OwnWindowCapture(const OwnWindowCapture&)=delete;
    OwnWindowCapture& operator=(const OwnWindowCapture&)=delete;
    ~OwnWindowCapture(){close();}
    void close()noexcept{
        if(session_){try{session_.Close();}catch(...){}session_=nullptr;}
        if(pool_){try{pool_.Close();}catch(...){}pool_=nullptr;}
    }
    VideoFormat format()const noexcept{return {width_,height_,30,8000000};}
    void start(){session_.StartCapture();}
    std::optional<TimedFrame> poll(std::uint64_t min_time){
        if(!owned_window(window_) || IsIconic(window_))throw std::runtime_error("Supreme window closed or minimized");
        winrt::check_hresult(device_->GetDeviceRemovedReason());
        auto frame=pool_.TryGetNextFrame();
        if(!frame)return {};
        const auto time=frame.SystemRelativeTime().count();
        if(time<0)throw std::runtime_error("invalid frame timestamp");
        if(static_cast<std::uint64_t>(time)<min_time)return {};
        const auto size=frame.ContentSize();
        if(size.Width!=content_width_ || size.Height!=content_height_)
            throw std::runtime_error("Supreme window resized while recording");
        auto access=frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D),texture.put_void()));
        D3D11_TEXTURE2D_DESC source{};texture->GetDesc(&source);
        if(source.Format!=DXGI_FORMAT_B8G8R8A8_UNORM || source.SampleDesc.Count!=1 ||
           source.Width<width_ || source.Height<height_)throw std::runtime_error("unexpected frame layout");
        const D3D11_BOX box{0,0,0,width_,height_,1};
        context_->CopySubresourceRegion(staging_.get(),0,0,0,0,texture.get(),0,&box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        winrt::check_hresult(context_->Map(staging_.get(),0,D3D11_MAP_READ,0,&mapped));
        try{
            if(mapped.RowPitch<width_*4 || mapped.RowPitch>1024*1024)
                throw std::runtime_error("invalid capture stride");
            auto pixels=bgra_to_nv12(static_cast<const std::uint8_t*>(mapped.pData),
                        static_cast<std::size_t>(mapped.RowPitch)*height_,mapped.RowPitch,width_,height_);
            context_->Unmap(staging_.get(),0);
            return TimedFrame{static_cast<std::uint64_t>(time),std::move(pixels)};
        }catch(...){context_->Unmap(staging_.get(),0);throw;}
    }
};
}
