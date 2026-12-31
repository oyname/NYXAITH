#include "addons/surface_cache/GiDemand.hpp"
#include <cstdio>
#include <stdexcept>
using namespace engine::renderer::addons::surface_cache::demand;

static void check(bool result) {
    if (!result) throw std::runtime_error("GI demand invariant failed");
}

int main() {
    for (unsigned count : {0u,1u,63u,64u,65u,2000u,4000u}) {
        for (bool split : {false,true}) {
            std::vector<float> boxes;
            Stats stats;
            RegionsBuilder groups{boxes,stats,true};
            std::vector<std::array<float,12>> input;
            for (unsigned i=0;i<count;++i) {
                float x=(i%2 ? 0.f : 1.f)*(split ? 50.f : .1f);
                std::array<float,12> bounds{x,0,0,float(i),x+1,1,1,1,.1f,.2f,.3f,1};
                input.push_back(bounds);
                groups.add(bounds.data());
            }
            groups.finish();
            check(stats.input==count && stats.peak==count && stats.overflows==unsigned(count>64));
            check(stats.regions==(count<=64 ? count : split ? 2u : 1u));
            for (auto& b : input) {
                bool covered=false;
                for (size_t j=0;j<boxes.size();j+=12) {
                    bool inside=boxes[j+3]>=b[3];
                    for (int k=0;k<3;++k) inside &= boxes[j+k]<=b[k] && boxes[j+4+k]>=b[4+k];
                    if (count>64) for (int k=7;k<12;++k) check(boxes[j+k]==0);
                    covered |= inside;
                }
                check(covered);
            }
            std::printf("GI boxes=%u separated=%d regions=%u overflow=%u\n",count,int(split),stats.regions,stats.overflows);
        }
    }
    // A second island may first occur at the overflow itself, on either side.
    for (float end : {-100.f,100.f}) {
        Stats stats;
        std::vector<float> boxes;
        RegionsBuilder groups{boxes,stats,true};
        float a[12]={0,0,0,1,1,1,1};
        for (int i=0;i<64;++i) groups.add(a);
        a[0]+=end; a[4]+=end;
        groups.add(a);
        groups.finish();
        check(stats.grouped && stats.regions==2 && boxes[12]==end);
    }
    // A joining object makes the gap unsafe again.
    {
        Stats stats;
        std::vector<float> boxes;
        RegionsBuilder groups{boxes,stats,true};
        float a[12]={0,0,0,1,1,1,1};
        for (int i=0;i<64;++i) groups.add(a);
        a[0]=10; a[4]=11;
        groups.add(a);
        a[0]=1; a[4]=10; a[3]=3;
        groups.add(a);
        groups.finish();
        check(!stats.grouped && stats.regions==1 && boxes[0]==0 && boxes[4]==11 && boxes[3]==3);
    }
    // Islands first encountered after 65, including vertical separation.
    for (bool grouped : {false,true}) {
        Stats stats;
        std::vector<float> boxes;
        RegionsBuilder groups{boxes,stats,grouped};
        for (int i=0;i<4000;++i) {
            float x=i<1000 || i>=3000 ? -30.f : 30.f;
            float y=i<2000 ? 0.f : 20.f;
            float a[12]={x,y,-1,float(i),x+1,y+1,1,1,2,3,4,5};
            groups.add(a);
        }
        groups.finish();
        check(stats.regions==(grouped?4u:1u) && stats.grouped==grouped);
        for (unsigned j=0;j<stats.regions;++j) {
            const float* p=boxes.data()+12*j;
            if (grouped) check(p[4]-p[0]==1 && p[5]-p[1]==1 && p[3]==(j+1)*1000-1);
            else check(p[0]==-30 && p[4]==31 && p[3]==3999);
        }
    }
    // More than four islands and bridging boxes. Check containment, maximum
    // motion and disjointness after every permutation of the input order.
    for (int seed=1;seed<=23;++seed) {
        Stats stats;
        std::vector<float> boxes;
        RegionsBuilder groups{boxes,stats,true};
        std::vector<std::array<float,12>> input;
        for (int i=0;i<257;++i) {
            float x=float((i*seed)%29)*5.f;
            float z=float((i*17+seed)%13)*4.f;
            input.push_back({x,-1,z,float(i),x+float(i%7),2,z+2});
            groups.add(input.back().data());
        }
        groups.finish();
        check(stats.regions>=1 && stats.regions<=4);
        for (size_t i=0;i<boxes.size();i+=12)
            for (size_t j=0;j<i;j+=12)
                check(!RegionsBuilder::touches(boxes.data()+i,boxes.data()+j));
        for (const auto& b:input) {
            bool covered=false;
            for (size_t j=0;j<boxes.size();j+=12) {
                bool inside=boxes[j+3]>=b[3];
                for(int k=0;k<3;++k) inside &= boxes[j+k]<=b[k] && boxes[j+4+k]>=b[4+k];
                covered |= inside;
            }
            check(covered);
        }
    }
    {
        Pose view;
        float eye[]={1.f,0.f,0.f}, forward[]={0.f,0.f,-1.f};
        check(!view.advance(eye,forward,8.f));
        eye[0]+=0.5f;
        check(!view.advance(eye,forward,8.f));
        eye[1]+=4.f;
        check(view.advance(eye,forward,8.f));
        forward[2]=1.f;
        check(view.advance(eye,forward,8.f));
        check(!view.advance(eye,forward,8.f));
        Emission emission;
        float rgb[]={0.f,0.f,0.f};
        check(!emission.update(rgb,1,true));
        rgb[1]=3.f;
        check(emission.update(rgb,1,false));
        check(!emission.update(rgb,1,false));
        check(emission.update(rgb,2,false));
        check(emission.update(rgb,2,true));
        rgb[1]=0.f;
        check(emission.update(rgb,2,false));
        check(!emission.update(rgb,2,false));
    }
    check(!skipView(true,false,false,false,true,true,true));
    check(!skipView(false,true,true,true,true,true,true));
    check(!skipView(false,true,false,false,false,true,false));
    check(!skipView(false,false,true,false,false,false,false));
    check(skipView(false,true,true,false,true,true,false));
    check(skipView(false,false,false,false,false,false,false));
    check(skipView(false,true,true,false,false,false,true));
    check(rays(128000,32,1,true,false,1)==38144);
    // A spike between readbacks still assigns each original ray exactly once.
    for (auto limit : {65537u,96000u,128000u,512000u}) {
        const auto dispatch=rays(limit,32,1,true,false,1);
        const auto lanes=dispatch-8192;
        check(dispatch%64==0 && lanes*4>=limit-8192);
        std::vector<unsigned> seen(limit);
        for (unsigned tid=0;tid<dispatch;++tid) {
            if (tid>=lanes) ++seen[tid+limit-dispatch];
            else for (unsigned id=tid;id<limit-8192;id+=lanes) ++seen[id];
        }
        for (auto n:seen) check(n==1);
    }
    check(rays(128000,32,1000,true,false,4)==128000);
    check(rays(128000,32,1000,false,false,1)==128000);
    check(rays(128000,32,1000,true,true,1)==128000);
    check(rays(128000,32,10000,true,false,1)==128000);
    check(rays(64000,32,100,true,false,1)==64000);
    std::puts("PASS GI coverage, fallback, view demand, budget and periodic full update");
}
