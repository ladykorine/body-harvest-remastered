#include "bh/hd_scene.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <mutex>

namespace bh::hd {
namespace {
std::atomic_bool active{true};
std::mutex pending_mutex;
std::deque<std::pair<uint32_t, std::shared_ptr<const Frame>>> pending;
uint32_t next_token = 0;
}
bool enabled() {
    static const bool off = [] { const char* v = std::getenv("BH_NO_HD_SCENE"); return v && *v && *v != '0'; }();
    return active.load(std::memory_order_relaxed) && !off;
}
void set_enabled(bool value) { active = value; }
uint32_t publish(std::shared_ptr<const Frame> frame) {
    std::lock_guard lock(pending_mutex);
    // The game has two outstanding graphics slots. Keep ample headroom, but
    // never allow a stopped renderer or a dropped task to grow memory forever.
    while (pending.size() >= 8) pending.pop_front();
    if (++next_token == 0) ++next_token;
    pending.emplace_back(next_token, std::move(frame));
    return next_token;
}
std::shared_ptr<const Frame> consume(uint32_t token) {
    std::lock_guard lock(pending_mutex);
    auto it = std::find_if(pending.begin(), pending.end(), [=](const auto& p) { return p.first == token; });
    if (it == pending.end()) return {};
    auto result = std::move(it->second);
    pending.erase(it);
    return result;
}
void clear_pending() { std::lock_guard lock(pending_mutex); pending.clear(); }
void TerrainCache::clear() { initialized_ = false; chunks_.fill({}); }

size_t TerrainCache::update(const Samples& samples) {
    size_t rebuilt = 0;
    for (int cz = 0; cz < 16; ++cz) for (int cx = 0; cx < 16; ++cx) {
        const int x0 = cx * 16, z0 = cz * 16;
        const int x1 = std::min(x0 + 16, 255), z1 = std::min(z0 + 16, 255);
        bool dirty = !initialized_;
        for (int z = z0; z <= z1 && !dirty; ++z)
            for (int x = x0; x <= x1; ++x)
                if (!(samples[z*256+x] == previous_[z*256+x])) { dirty = true; break; }
        if (!dirty) continue;
        auto chunk = std::make_shared<Chunk>();
        chunk->id = cz * 16 + cx;
        chunk->bounds = {float((x0-128)*256), 65536, float((z0-128)*256),
                         float((x1-128)*256), -65536, float((z1-128)*256)};
        const int width = x1-x0+1;
        for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
            const auto& s = samples[z*256+x];
            // A small vertical overlap puts the native textured surface above
            // this distant base without z fighting in the transition band.
            const float y = float(s.height) - 4.0f;
            chunk->vertices.push_back({float((x-128)*256), y, float((z-128)*256), s.color[0],s.color[1],s.color[2],255});
            chunk->bounds.min_y = std::min(chunk->bounds.min_y, y);
            chunk->bounds.max_y = std::max(chunk->bounds.max_y, y);
        }
        for (int z = 0; z < z1-z0; ++z) for (int x = 0; x < x1-x0; ++x) {
            const uint32_t a = z*width+x, b = a+1, c = a+width, d = c+1;
            chunk->indices.insert(chunk->indices.end(), {a,c,b,b,c,d});
            chunk->cells.push_back({a,b,c,d,samples[(z0+z)*256+x0+x].material});
        }
        chunks_[chunk->id] = std::move(chunk);
        ++rebuilt;
    }
    previous_ = samples;
    initialized_ = true;
    return rebuilt;
}

std::vector<Boundary> boundaries(const std::vector<Area>& regions) {
    // Coordinate compression handles partial shared edges and holes, unlike
    // classifying a shield by the active area's bounding box alone.
    std::vector<int> xs, zs;
    auto corners=[&](const Region& r) {
        if (r.min_x < r.max_x && r.min_z < r.max_z) {
            xs.insert(xs.end(), {r.min_x,r.max_x}); zs.insert(zs.end(), {r.min_z,r.max_z});
        }
    };
    for (const auto& area : regions) { corners(area.main); for (const auto& hole:area.holes) corners(hole); }
    auto unique = [](auto& v) { std::sort(v.begin(),v.end()); v.erase(std::unique(v.begin(),v.end()),v.end()); };
    unique(xs); unique(zs);
    auto owner = [&](float x,float z) {
        for (size_t i=0;i<regions.size();++i) {
            auto contains=[&](const Region& r) { return x>r.min_x && x<r.max_x && z>r.min_z && z<r.max_z; };
            const auto& area=regions[i];
            if (contains(area.main) && !contains(area.holes[0]) && !contains(area.holes[1])) return int(i);
        }
        return -1;
    };
    std::vector<Boundary> result;
    auto edge = [&](float x0,float z0,float x1,float z1,int a,int b) {
        if (a == b) return;
        result.push_back({x0,z0,x1,z1,a<0 || b<0 ? BoundaryKind::Outer : BoundaryKind::Internal});
    };
    for (int x : xs) for (size_t z=1;z<zs.size();++z) {
        float mid=(zs[z-1]+zs[z])*0.5f;
        edge(float(x),float(zs[z-1]),float(x),float(zs[z]),owner(x-0.25f,mid),owner(x+0.25f,mid));
    }
    for (int z : zs) for (size_t x=1;x<xs.size();++x) {
        float mid=(xs[x-1]+xs[x])*0.5f;
        edge(float(xs[x-1]),float(z),float(xs[x]),float(z),owner(mid,z-0.25f),owner(mid,z+0.25f));
    }
    return result;
}
} // namespace bh::hd
