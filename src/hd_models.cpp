#include "bh/hd_models.h"
#include "../RecompiledFuncs/daisy_hd_asset.h"
#include "../RecompiledFuncs/adam_hd_asset.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>

namespace bh::models {
namespace {
std::atomic_bool preference{true},daisy_ready{false},adam_ready{false};
std::mutex mutex;
std::map<uint32_t,std::shared_ptr<const Frame>> pending;
uint32_t next_token=0;
}
Matrix multiply(const Matrix& a,const Matrix& b){
    Matrix m{};
    for(int r=0;r<4;++r)for(int c=0;c<4;++c)for(int k=0;k<4;++k)m[r*4+c]+=a[r*4+k]*b[k*4+c];
    return m;
}
namespace {
bool uses_adam_rig(Model model){return model==Model::AdamField || model==Model::AdamShip;}
bool pack_ready(const std::filesystem::path& dir,std::span<const Material> pack_materials){
    bool valid=std::filesystem::is_regular_file(dir/"rt64.json");
    for(const auto& material:pack_materials){
        char name[24];
        std::snprintf(name,sizeof(name),"%016llx.png",(unsigned long long)material.hash);
        valid=valid && std::filesystem::is_regular_file(dir/name);
    }
    if(!valid)std::fprintf(stderr,"[bh-models] Incomplete model pack at %s. Using its original models.\n",dir.string().c_str());
    return valid;
}
}
void install(){
    daisy_ready=pack_ready(daisy_pack,asset::materials);
    adam_ready=pack_ready(adam_pack,adam_asset::materials);
}
void set_enabled(bool value){preference=value;}
bool enabled(Model model){
    return preference && (uses_adam_rig(model)?adam_ready.load():daisy_ready.load()) && !std::getenv("BH_NO_HD_MODELS");
}
const std::array<Vec3,16>& bind(Model model){return uses_adam_rig(model)?adam_asset::bind:asset::bind;}
const Mesh& mesh(Model model){
    if(model==Model::AdamField)return adam_asset::field;
    if(model==Model::AdamShip)return adam_asset::ship;
    return model==Model::DaisyField?asset::armor:asset::ship;
}
std::span<const Material> materials(Model model){
    if(uses_adam_rig(model))return adam_asset::materials;
    return asset::materials;
}
std::vector<Skinned> skin(const Frame& frame){
    const auto& source=mesh(frame.model);
    const auto& pivots=uses_adam_rig(frame.model)?adam_asset::world:asset::world;
    const auto& parents=uses_adam_rig(frame.model)?adam_asset::parents:asset::parents;
    auto world=frame.local;
    if(!frame.model_space)
        for(int j=1;j<16;++j)world[j]=multiply(frame.local[j],world[parents[j]]);
    auto normal_matrix=world;
    // The chair pose fits the baked proportions with non-uniform scales.
    // Normals transform by the inverse transpose of each bone's linear part.
    if(frame.model_space){
        for(auto& n:normal_matrix){
            const auto m=n;
            for(int row=0;row<3;++row)for(int col=0;col<3;++col){
                const int r1=(row+1)%3,r2=(row+2)%3,c1=(col+1)%3,c2=(col+2)%3;
                n[row*4+col]=m[r1*4+c1]*m[r2*4+c2]-m[r1*4+c2]*m[r2*4+c1];
            }
            const float det=m[0]*n[0]+m[1]*n[1]+m[2]*n[2];
            if(std::abs(det)>1e-8f)for(auto& component:n)component/=det;
        }
    }
    std::vector<Skinned> result;result.reserve(source.vertices.size());
    for(const auto& v:source.vertices){
        Skinned out{};
        for(int influence=0;influence<2;++influence){
            const int j=v.joints[influence];const float w=influence?1-v.weight:v.weight;
            const auto& m=world[j];
            for(int axis=0;axis<3;++axis){
                out.p[axis]+=w*m[12+axis];
                for(int k=0;k<3;++k){
                    out.p[axis]+=w*(v.p[k]-pivots[j][k])*m[k*4+axis];
                    out.n[axis]+=w*v.n[k]*normal_matrix[j][k*4+axis];
                }
            }
        }
        const float length=std::sqrt(out.n[0]*out.n[0]+out.n[1]*out.n[1]+out.n[2]*out.n[2]);
        for(int k=0;k<3;++k){out.p[k]+=frame.offset[k];out.n[k]/=std::max(length,.0001f);}
        result.push_back(out);
    }
    return result;
}
uint32_t publish(std::shared_ptr<const Frame> frame){
    std::lock_guard lock(mutex);
    if(++next_token==0)++next_token;
    pending[next_token]=std::move(frame);
    while(pending.size()>256)pending.erase(pending.begin());
    return next_token;
}
std::shared_ptr<const Frame> consume(uint32_t token){
    std::lock_guard lock(mutex);auto it=pending.find(token);
    if(it==pending.end())return {};
    auto result=it->second;pending.erase(it);return result;
}
}
