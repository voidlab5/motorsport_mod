#include "sprite_list.hpp"
#include <cstring>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

using motorsport::sprites::Entry;
using motorsport::sprites::List;
using motorsport::sprites::capacity;

namespace {
int failures=0;
void check(bool ok,const char* what) {if(!ok){++failures;std::cout<<"FAIL "<<what<<'\n';}}

void put(Entry* e,uint32_t batch,uint32_t number) {std::memcpy(e->bytes,&batch,4);std::memcpy(e->bytes+4,&number,4);}
struct Seen {uint32_t batch,number;};
std::vector<Seen> drawn(List& list,uint64_t now) {
    std::vector<Seen> out;
    list.draw(now,100,[&](Entry* e){Seen s{};std::memcpy(&s.batch,e->bytes,4);std::memcpy(&s.number,e->bytes+4,4);out.push_back(s);});
    return out;
}
uint32_t fill(List& list,uint32_t batch,uint32_t count,uint64_t now) {
    list.begin();
    for(uint32_t i=0;i<count;++i)if(Entry* e=list.add())put(e,batch,i);
    return list.publish(now);
}
}

int main() {
    auto list=std::make_unique<List>();
    check(drawn(*list,0).empty(),"nothing before the first list");
    check(fill(*list,1,5,1000)==5,"five published");
    auto got=drawn(*list,1000);
    check(got.size()==5&&got[0].number==0&&got[4].number==4&&got[4].batch==1,"drawn in order");
    check(drawn(*list,1050).size()==5,"held for a frame that made no list");
    check(drawn(*list,1101).empty(),"an old list is not drawn");
    fill(*list,2,3,2000);fill(*list,3,4,2001);
    got=drawn(*list,2001);
    check(got.size()==4&&got[0].batch==3,"only the newest list");
    fill(*list,4,0,2002);
    check(drawn(*list,2002).empty(),"an empty list clears");
    check(fill(*list,5,capacity+3,3000)==capacity&&list->dropped()==3,"no more than it holds");
    check(drawn(*list,3000).size()==capacity,"a full list draws");

    // One thread makes lists while another draws them: each draw is one list,
    // whole, and never an older one than the draw before.
    auto shared=std::make_unique<List>();
    constexpr uint32_t batches=20000;
    std::thread writer([&]{for(uint32_t b=1;b<=batches;++b)fill(*shared,b,1+b%97,5000);});
    uint32_t last=0,torn=0,draws=0;
    while(last<batches&&draws<50000000){
        ++draws;
        uint32_t batch=0,count=0,bad=0;
        shared->draw(5000,100,[&](Entry* e){
            uint32_t b,n;std::memcpy(&b,e->bytes,4);std::memcpy(&n,e->bytes+4,4);
            if(!count)batch=b;
            if(b!=batch||n!=count)++bad;
            ++count;
        });
        if(!count)continue;
        if(bad||count!=1+batch%97||batch<last)++torn;
        last=batch;
    }
    writer.join();
    check(torn==0,"never half a list, never backwards");
    check(last==batches,"the last list arrives");

    if(!failures)std::cout<<"sprite list tests passed\n";
    return failures?1:0;
}
