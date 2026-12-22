#pragma once
#include "src/modules/recorder/public/mf_packet.hpp"
#include <algorithm>
#include <limits>
#include <optional>

namespace supreme::recorder {
// Process-loopback PCM is already 48 kHz stereo. Preserve every complete
// packet's actual samples and position. Never invent samples for a gap.
class LiveAudioBlocks {
    std::uint64_t first_position_=0, origin_pts_=0, next_position_=0, emitted_=0;
    bool started_=false;
    std::vector<std::uint8_t> pending_;
public:
    std::size_t trailing_frames() const noexcept {return pending_.size()/mf::pcm_align;}
    template<class Emit>
    void push(const std::uint8_t* samples,std::uint32_t frames,std::uint64_t position,
              std::uint64_t pts,bool silent,Emit emit) {
        if(!frames || frames>mf::pcm_rate || (!silent && !samples) ||
           position>std::numeric_limits<std::uint64_t>::max()-frames)
            throw std::invalid_argument("invalid loopback packet");
        if(!started_){
            started_=true;first_position_=position;next_position_=position;origin_pts_=pts;
        }
        if(position!=next_position_ || position-first_position_>6ull*60*60*mf::pcm_rate)
            throw std::runtime_error("loopback position gap");
        // Clock drift beyond 100 ms is explicit failure, not stretched audio.
        const auto expected=origin_pts_+(position-first_position_)*10000000ull/mf::pcm_rate;
        if((pts>expected?pts-expected:expected-pts)>1000000ull)
            throw std::runtime_error("loopback clock discontinuity");
        std::size_t offset=0,bytes=static_cast<std::size_t>(frames)*mf::pcm_align;
        while(offset<bytes){
            const auto take=std::min(bytes-offset,mf::pcm_packet_bytes-pending_.size());
            if(silent)pending_.insert(pending_.end(),take,0);
            else pending_.insert(pending_.end(),samples+offset,samples+offset+take);
            offset+=take;
            if(pending_.size()==mf::pcm_packet_bytes) {
                Packet packet{Stream::audio,origin_pts_+emitted_*400000ull,400000ull,std::move(pending_)};
                pending_.clear();++emitted_;emit(std::move(packet));
            }
        }
        next_position_=position+frames;
    }
};
}
