#include "src/engine_bridge/action_observation.hpp"
#include <iostream>
using namespace supreme::engine::actions;
#define CHECK(x) do { if(!(x)){std::cerr<<__LINE__<<": "<<#x<<'\n';return 1;} } while(false)
int main(){
    const Scope expected{1,2,3,4};
    const Sample good{expected,Device::keyboard,Ownership::unique_human,{1,0,std::nullopt,-1000,1000}};
    auto s=project(expected,good);
    CHECK(s.status==Status::synthetic && same(s.scope,expected) && s.values==good.values);
    CHECK(project(expected,good).values==s.values);
    auto rejected=[&](Sample x,Status status){const auto p=project(expected,x);return p.status==status && !valid(p.scope) && p.values==Values{};};
    for(auto own:{Ownership::unknown,Ownership::nonhuman,Ownership::ambiguous,static_cast<Ownership>(99)}){
        auto x=good;x.ownership=own;
        CHECK(rejected(x,own==Ownership::ambiguous?Status::ambiguous:own==static_cast<Ownership>(99)?Status::malformed:Status::unavailable));
    }
    for(auto d:{Device::unknown,Device::mouse,Device::joystick,static_cast<Device>(99)}){
        auto x=good;x.device=d;
        CHECK(rejected(x,d==Device::unknown?Status::unavailable:d==static_cast<Device>(99)?Status::malformed:Status::unsupported));
    }
    for(auto field:{&Scope::session,&Scope::attempt,&Scope::owner,&Scope::sequence}){
        auto x=good;++(x.scope.*field);CHECK(rejected(x,Status::stale));
        x.scope.*field=0;CHECK(rejected(x,Status::malformed));
    }
    for(std::size_t i=0;i<good.values.size();++i){
        auto x=good;x.values[i]=i<3?2:1001;CHECK(rejected(x,Status::malformed));
        x.values[i]=i<3?-1:-1001;CHECK(rejected(x,Status::malformed));
        x.values[i]=std::nullopt;CHECK(project(expected,x).status==Status::synthetic);
    }
    CHECK(project({},good).status==Status::malformed);
    std::cout<<"Native action observation synthetic ownership, identity, device, range and missing-value tests PASS\n";
}
