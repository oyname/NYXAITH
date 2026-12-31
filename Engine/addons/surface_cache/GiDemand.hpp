#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <vector>

namespace engine::renderer::addons::surface_cache {
namespace demand {
// Independent benchmark switches. No changes to the requested quality preset.
enum Option : unsigned { Regions=1, Budget=2, Relight=4, Views=8 };
inline bool enabled(Option option) {
    static const unsigned mask=[] {
        const auto* value=std::getenv("KROM_GI_COMPARE");
        return value ? unsigned(std::strtoul(value,nullptr,10)) : 15u;
    }();
    return (mask & option)!=0;
}
inline bool skipView(bool diagnostics, bool applies, bool farShadows, bool uncertain,
                     bool emptyBvh, bool noGeometry, bool noLayers) {
    if (diagnostics || uncertain) return false;
    return (!applies && !farShadows) || (emptyBvh && noGeometry) || noLayers;
}

// A delayed count only sizes the dispatch. The trace kernel still assigns
// rays from the original budget and the live count. Leave at least a quarter
// of the original cell lanes so even a sudden spike needs at most four rounds.
inline uint32_t rays(uint32_t limit, uint32_t perCell, uint32_t active, bool stable,
                     bool saturated, uint32_t frame) {
    if (!stable || saturated || !active || (frame & 3u)==0 || limit<=65536u) return limit;
    constexpr uint64_t surround = 8192u;
    const auto need=uint64_t(active)*std::clamp(perCell,1u,255u);
    const auto lanes=std::max(need+need/4u,(limit-surround+3u)/4u);
    return uint32_t(std::min<uint64_t>((lanes+surround+63u)&~uint64_t{63},limit));
}

// World-space cells survive a cut, but screen history and incomplete probe
// phases must never be blended into the new view.
struct Pose {
    std::array<float,3> eye{}, forward{};
    bool known=false;
    bool advance(const float* position, const float* direction, float reach) {
        float distance=0.f, dot=0.f;
        for (int k=0;k<3;++k) {
            distance=std::max(distance,std::abs(position[k]-eye[k])*(k==1 ? 2.f : 1.f));
            dot+=direction[k]*forward[k];
            eye[k]=position[k];
            forward[k]=direction[k];
        }
        const bool cut=known && (distance>=std::max(.1f,reach) || dot<.70710678f);
        known=true;
        return cut;
    }
};

// A material table is shared. Each view consumes its revision independently.
struct Emission {
    std::array<float,3> rgb{};
    uint32_t texture{};
    bool update(const float* factor, uint32_t map, bool graphEdited) {
        bool changed=false, luminous=false;
        for (int k=0;k<3;++k) {
            const float value=std::max(0.f,factor[k]);
            changed |= value!=rgb[k];
            luminous |= value>0.f;
            rgb[k]=value;
        }
        changed |= luminous && (texture!=map || graphEdited);
        texture=map;
        return changed;
    }
};

struct Stats {
    uint32_t input{}, regions{}, budget{}, overflows{}, peak{}, lightChange{};
    uint32_t extracted{}, reduced{}, relights{}, cuts{}, emissions{};
    bool grouped{}, skip{}, forced{}, uncertain{};
};

// Keep motion vectors until the upload limit. Beyond it keep up to four
// disjoint envelopes, including islands that first appear late in a frame.
// Intersecting groups must merge: the age shader stops at its first hit.
struct RegionsBuilder {
    static constexpr size_t stride=12, capacity=64, maxGroups=4;
    std::vector<float>& boxes;
    Stats& stats;
    bool group;
    size_t count=0;

    static void extend(float* dst,const float* v) {
        dst[3]=std::max(dst[3],v[3]);
        for (int k=0;k<3;++k) {
            dst[k]=std::min(dst[k],v[k]);
            dst[k+4]=std::max(dst[k+4],v[k+4]);
        }
    }
    static bool touches(const float* a,const float* b) {
        for (int k=0;k<3;++k)
            if (a[k+4]<b[k] || b[k+4]<a[k]) return false;
        return true;
    }
    void merge(const float* v) {
        float* first=boxes.data();
        if (!group || (count==1 && touches(first,v))) {
            extend(first,v);
            return;
        }
        size_t target=count;
        float best=0;
        for (size_t j=0;j<count;++j) {
            const float* p=first+stride*j;
            if (touches(p,v)) { target=j; break; }
            if (count<maxGroups) continue;
            float distance=0;
            for (int k=0;k<3;++k) {
                const float gap=std::max({0.f,p[k]-v[k+4],v[k]-p[k+4]});
                distance+=gap*gap;
            }
            if (j==0 || distance<best) { target=j; best=distance; }
        }
        if (target==count) {
            float* dst=first+stride*count++;
            if (v!=dst) std::copy_n(v,7,dst);
            return;
        }
        float* dst=first+stride*target;
        extend(dst,v);
        // Growing the chosen envelope can bridge more than one gap.
        for (size_t j=0;j<count;) {
            float* p=first+stride*j;
            if (p==dst || !touches(dst,p)) { ++j; continue; }
            extend(dst,p);
            float* last=first+stride*(--count);
            if (p!=last) std::copy_n(last,7,p);
            if (dst==last) dst=p;
            j=0;
        }
    }
    void add(const float* v) {
        ++stats.input;
        if (!count && boxes.size()<capacity*stride) {
            boxes.insert(boxes.end(),v,v+stride);
            return;
        }
        if (!count) {
            ++stats.overflows;
            count=1;
            // Compact in place. The number of groups cannot exceed the
            // number of records already consumed, so unread inputs are safe.
            for (size_t j=stride;j<boxes.size();j+=stride) merge(boxes.data()+j);
        }
        merge(v);
    }
    void finish() {
        if (count) {
            boxes.resize(count*stride);
            for (size_t j=0;j<count;++j) std::fill_n(boxes.data()+j*stride+7,5,0.f);
            stats.grouped=count>1;
        }
        stats.regions=uint32_t(boxes.size()/stride);
        stats.peak=std::max(stats.peak,stats.input);
    }
};
}
}
