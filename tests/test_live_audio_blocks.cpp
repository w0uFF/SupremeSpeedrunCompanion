#include "src/modules/recorder/public/live_audio_blocks.hpp"
#include <algorithm>
#include <iostream>
using namespace supreme::recorder;
int main(){
    LiveAudioBlocks blocks;std::vector<Packet> out;
    auto emit=[&](Packet&& p){out.push_back(std::move(p));};
    std::vector<std::uint8_t> prefix(960u*4u,42);
    blocks.push(prefix.data(),960,100,150000,false,emit);
    blocks.push(nullptr,960,1060,350000,true,emit);
    if(out.size()!=1 || out[0].pts!=150000 || out[0].duration!=400000 ||
       out[0].bytes.size()!=7680 || !std::all_of(out[0].bytes.begin(),out[0].bytes.begin()+3840,[](auto b){return b==42;}) ||
       !std::all_of(out[0].bytes.begin()+3840,out[0].bytes.end(),[](auto b){return b==0;}))return 1;
    blocks.push(nullptr,1921,2020,550000,true,emit);
    if(out.size()!=2 || out[1].pts!=550000 || blocks.trailing_frames()!=1)return 2;
    try{blocks.push(nullptr,2,3942,950000,true,emit);return 3;}catch(const std::runtime_error&){}
    try{blocks.push(nullptr,1,3941,4000000,true,emit);return 4;}catch(const std::runtime_error&){}
    try{blocks.push(nullptr,1,3941,950000,false,emit);return 5;}catch(const std::invalid_argument&){}
    std::cout<<"Live audio blocks preserve PCM and reject gaps / clock drift\n";
}
