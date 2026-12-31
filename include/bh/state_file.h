#pragma once
// Versioned, bounded outdoor game-state format. No host pointers or native stacks.
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>
namespace bh::states {
struct Range { uint32_t begin,end; };
inline constexpr std::array ranges={Range{0x476C0,0x476C4}, // random seed
    Range{0x47900,0x47F84}, Range{0x47F90,0x5BB20}, // game state, not EEPROM/OS queues
    Range{0x13B8F0,0x160300}, // outdoor data/BSS, ends before RSP task memory
    Range{0x1F1210,0x3DA800}}; // world, terrain, models; ends before Z buffer
inline constexpr uint32_t payload_size=[] { uint32_t n=0;for(auto r:ranges)n+=r.end-r.begin;return n; }();
inline constexpr uint32_t header_size=64, version=1;
struct Snapshot { uint32_t level=0,character=0;uint64_t timestamp=0;std::array<uint32_t,5> layout{};std::vector<uint8_t> bytes; };
inline uint64_t hash(const uint8_t* p,size_t n) {
    uint64_t h=0xcbf29ce484222325ull;for(size_t i=0;i<n;++i){h^=p[i];h*=0x100000001b3ull;}return h;
}
inline void put(std::vector<uint8_t>& out,size_t off,uint64_t v,unsigned n=4) {
    for(unsigned i=0;i<n;++i)out[off+i]=uint8_t(v>>(i*8));
}
inline uint64_t get(const std::vector<uint8_t>& in,size_t off,unsigned n=4) {
    uint64_t v=0;for(unsigned i=0;i<n;++i)v|=uint64_t(in.at(off+i))<<(i*8);return v;
}
inline std::vector<uint8_t> encode(const Snapshot& s) {
    if(s.level<1||s.level>5||s.character>2||s.bytes.size()!=payload_size)throw std::runtime_error("Invalid snapshot");
    std::vector<uint8_t> file(header_size+payload_size);
    std::memcpy(file.data(),"BHHDSTAT",8);put(file,8,version);put(file,12,payload_size);put(file,16,s.level);
    put(file,20,0x4E424845); // NBHE USA ROM layout (only supported revision)
    put(file,24,s.timestamp,8);
    for(unsigned i=0;i<5;++i)put(file,32+i*4,s.layout[i]);
    put(file,52,s.character); // formerly reserved: 0 legacy, 1 Adam, 2 Daisy
    std::memcpy(file.data()+header_size,s.bytes.data(),s.bytes.size());
    // Include all header fields except the checksum itself in integrity validation.
    put(file,56,hash(file.data(),56)^hash(file.data()+header_size,payload_size),8);return file;
}
inline Snapshot decode(const std::vector<uint8_t>& file) {
    if(file.size()!=header_size+payload_size||std::memcmp(file.data(),"BHHDSTAT",8)||get(file,8)!=version||
       get(file,12)!=payload_size||get(file,20)!=0x4E424845||get(file,16)<1||get(file,16)>5)
        throw std::runtime_error("Incompatible or incomplete savestate");
    if(get(file,56,8)!=(hash(file.data(),56)^hash(file.data()+header_size,payload_size)))
        throw std::runtime_error("Savestate checksum failed");
    Snapshot s;s.level=get(file,16);s.timestamp=get(file,24,8);
    s.character=get(file,52);if(s.character>2)throw std::runtime_error("Unknown snapshot character");
    for(unsigned i=0;i<5;++i)s.layout[i]=get(file,32+i*4);
    s.bytes.assign(file.begin()+header_size,file.end());return s;
}
inline std::vector<uint8_t> capture(const uint8_t* rdram) {
    std::vector<uint8_t> bytes(payload_size);size_t offset=0;
    for(auto r:ranges){std::memcpy(bytes.data()+offset,rdram+r.begin,r.end-r.begin);offset+=r.end-r.begin;}return bytes;
}
inline void restore(uint8_t* rdram,const std::vector<uint8_t>& bytes) {
    if(bytes.size()!=payload_size)throw std::runtime_error("Invalid state size");
    size_t offset=0;for(auto r:ranges){std::memcpy(rdram+r.begin,bytes.data()+offset,r.end-r.begin);offset+=r.end-r.begin;}
}
}
