#pragma once
#include "src/modules/recorder/adapters/windows/window_capture.hpp"
#include "src/modules/recorder/adapters/windows/process_audio.hpp"
#include "src/modules/recorder/adapters/windows/mf_writer.hpp"
#include "src/modules/recorder/adapters/filesystem_output.hpp"
#include "src/modules/recorder/public/quality.hpp"

namespace supreme::recorder::win {
class AvCodecFactory final:public staging::CodecFactory{
public:
    std::unique_ptr<Sink> make(const std::filesystem::path& path,const VideoFormat& format) override{
        if(!format.valid())throw std::invalid_argument("native video format");
        mf::VideoSpec spec{format.width,format.height,static_cast<DWORD>(format.frame_bytes()),format.bitrate};
        return std::make_unique<mf::Writer>(path.wstring(),true,spec,format.nominal_fps);
    }
};
// Keep the existing private output lease, including interruption markers.
// Audio packet sizes are the same bounded 40 ms PCM blocks as the AAC probe.
class AvSink final:public Sink{
    OutputProvider& provider_;
    OutputIdentity id_;
    VideoFormat format_;
    std::unique_ptr<OutputLease> lease_;
    std::unique_ptr<Sink> writer_;
    bool video_=false,audio_=false;
public:
    AvSink(OutputProvider& provider,OutputIdentity id,VideoFormat format)
        :provider_(provider),id_(std::move(id)),format_(format){}
    void begin()override{
        lease_=provider_.reserve(id_);
        if(!lease_ || !(lease_->identity()==id_))throw std::runtime_error("native output reservation");
        writer_=lease_->make_writer(format_);
        if(!writer_)throw std::runtime_error("native codec unavailable");
        writer_->begin();
    }
    void write(const Packet& packet)override{
        if(!writer_ || !lease_)throw std::logic_error("native sink inactive");
        writer_->write(packet);
        if(lease_->size_bytes()>id_.byte_budget)throw std::runtime_error("native capture byte budget exceeded");
        if(packet.stream==Stream::video)video_=true;else audio_=true;
    }
    void finalize()override{
        if(!video_ || !audio_ || !writer_ || !lease_)throw std::runtime_error("native capture missing stream");
        writer_->finalize();writer_.reset();lease_->seal();lease_.reset();
    }
    void abort()noexcept override{
        if(writer_){writer_->abort();writer_.reset();}
        if(lease_){lease_->incomplete();lease_.reset();}
    }
};
inline std::uint64_t capture_clock(){
    LARGE_INTEGER counter{},frequency{};
    if(!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&frequency) ||
       counter.QuadPart<0 || frequency.QuadPart<=0)throw std::runtime_error("QPC unavailable");
    const auto value=qpc_to_100ns(0,static_cast<std::uint64_t>(counter.QuadPart),
                                 static_cast<std::uint64_t>(frequency.QuadPart));
    if(!value)throw std::runtime_error("QPC conversion");
    return *value;
}
inline std::string capture_token(){
    GUID guid{};
    winrt::check_hresult(CoCreateGuid(&guid));
    const auto* bytes=reinterpret_cast<const unsigned char*>(&guid);
    const char* hex="0123456789abcdef";
    std::string result;result.reserve(32);
    for(std::size_t n=0;n<sizeof(guid);++n){result.push_back(hex[bytes[n]>>4]);result.push_back(hex[bytes[n]&15]);}
    return result;
}
// All capture/codec calls run off the game thread. The recorded game is
// exactly the window in this process that was focused when the user armed it.
template<class Stop,class Ready>
void record_game_window(HWND hwnd,const std::filesystem::path& root,std::uint64_t capture_id,
                        Stop stop,Ready ready){
    OwnWindowCapture video(hwnd);ProcessAudio audio;
    const auto format=video.format();
    staging::FilesystemStore store(root);AvCodecFactory factory;
    staging::Provider provider(store,factory);
    OutputIdentity id{capture_id,capture_token(),1024ull*1024*1024};
    AvSink sink(provider,id,format);
    const auto bytes=std::max<std::size_t>(format.frame_bytes(),mf::pcm_packet_bytes);
    const auto slots=std::min<std::size_t>(16,64ull*1024*1024/bytes);
    Worker worker(sink,slots,bytes);
    if(worker.wait_ready()!=State::running)throw std::runtime_error("native encoder could not start");
    const auto offer=[&](Packet&& packet){
        if(worker.offer(std::move(packet))!=Offer::accepted)
            throw std::runtime_error("native encoder queue could not keep up");
    };
    constexpr std::uint64_t frame_interval=333333, select_interval=300000, max_gap=5000000;
    const auto epoch=capture_clock();
    std::optional<TimedFrame> pending;
    std::size_t frames=0;
    auto last_arrival=epoch;
    audio.start();video.start();
    ready(id.token);
    while(!stop()){
        if(GetForegroundWindow()!=hwnd)
            throw std::runtime_error("Supreme lost focus while recording");
        if(worker.state()!=State::running)throw std::runtime_error("native encoder stopped");
        const auto now=capture_clock();
        if(now<epoch || now-epoch>10ull*60*10000000)
            throw std::runtime_error("native capture time limit");
        if(now-last_arrival>max_gap*4)throw std::runtime_error("Supreme frame delivery stopped");
        audio.drain(epoch,offer);
        if(auto frame=video.poll(pending?pending->time+select_interval:epoch)){
            last_arrival=now;
            if(frame->time<epoch || frame->time>now+10000000)
                throw std::runtime_error("native frame outside capture clock");
            if(pending){
                const auto delta=frame->time-pending->time;
                if(delta>max_gap)throw std::runtime_error("Supreme video frame gap");
                offer(Packet{Stream::video,pending->time-epoch,delta,std::move(pending->pixels)});
            }
            pending=std::move(frame);++frames;
        }
        Sleep(3);
    }
    video.close();
    audio.drain(epoch,offer);audio.stop();
    if(frames<2 || !pending || !audio.signal())
        throw std::runtime_error("native capture lacks video or audible game output");
    offer(Packet{Stream::video,pending->time-epoch,frame_interval,std::move(pending->pixels)});
    worker.stop();worker.join();
    if(worker.state()!=State::finalized)throw std::runtime_error("native capture finalization failed");
}
}
