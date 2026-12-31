#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
namespace bh::timing {
using Clock=std::chrono::steady_clock;
inline bool enabled() { static const bool on=std::getenv("BH_HD_FRAME_TRACE")!=nullptr;return on; }
struct Samples {
    std::array<double,2048> values{};
    size_t count=0; double maximum=0;unsigned late=0;
    Clock::time_point since=Clock::now();
    void add(const char* label,double ms) {
        maximum=std::max(maximum,ms);late+=ms>12.5;
        values[count++%values.size()]=ms;
        const auto now=Clock::now();
        if(std::chrono::duration<double>(now-since).count()<5) return;
        const auto n=std::min(count,values.size());
        std::sort(values.begin(),values.begin()+n);
        auto percentile=[&](double p){return values[size_t((n-1)*p)];};
        std::fprintf(stderr,"[bh-frame] %s samples=%zu p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f max_ms=%.3f over_12_5=%u\n",
            label,count,percentile(.50),percentile(.95),percentile(.99),maximum,late);
        count=0;maximum=0;late=0;since=now;
    }
};
struct Scope {
    Samples& samples;const char* label;Clock::time_point start;
    Scope(Samples& s,const char* l):samples(s),label(l),start(enabled()?Clock::now():Clock::time_point{}){}
    ~Scope(){if(enabled())samples.add(label,std::chrono::duration<double,std::milli>(Clock::now()-start).count());}
};
}
