#include "trophy_toast.hpp"
#include "achievements/core.hpp"
#include <openrac/openrac_mod.h>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <vector>
#include <unordered_set>
using namespace achievements;
namespace {int creates=0,destroys=0,images=0,icon_creates=0,text_creates=0;std::unordered_set<int> host_images;std::vector<float> glints;
int create(openrac_mod*,const openrac_overlay_image* i){assert(i&&i->rgba&&i->width>0&&i->height>0);if(i->width==128 && i->height==128) ++icon_creates; else ++text_creates;host_images.insert(++creates);return creates;}
int destroy(openrac_mod*,int id){++destroys;host_images.erase(id);return 0;}}
int main(int argc,char** argv){assert(argc==2);
 openrac_api api{};api.size=sizeof api;api.api_minor=42;api.overlay_image_create=create;api.overlay_image_destroy=destroy;auto* mod=reinterpret_cast<openrac_mod*>(1);
 {
 runtime::TrophyToast toast(std::filesystem::u8path(argv[1]),&api,mod);assert(toast.enqueue_preview_sequence());assert(!toast.enqueue_preview_sequence());
 std::size_t earned=0;for(std::size_t i=0;i<catalog().size();++i)if(catalog()[i].grade==Grade::bronze){earned=i;break;}toast.enqueue(earned);
 openrac_overlay o{};o.size=sizeof o;o.aspect=16.0f/9.0f;o.rect=[](void*,float x,float,float,float,uint32_t c){if((c&0xffffff00u)==0xe0fffb00u)glints.push_back(x);};o.text=[](void*,float,float,float,uint32_t,const char*){};o.text_width=[](void*,float h,const char* s){return h*.6f*static_cast<float>(std::strlen(s));};o.image=[](void*,int,float,float,float,float,float,uint32_t){++images;};
 auto now=std::chrono::steady_clock::time_point{}+std::chrono::seconds(1);std::vector<Grade> shown;
 for(int i=0;i<200;++i){if(toast.draw(o,now)){auto index=toast.active_index();assert(index);shown.push_back(catalog()[*index].grade);}now+=std::chrono::milliseconds(100);if(i==2)assert(!toast.enqueue_preview_sequence());}
 assert(shown.size()==5);assert(shown[0]==Grade::bronze&&shown[1]==Grade::silver&&shown[2]==Grade::gold&&shown[3]==Grade::platinum&&shown[4]==Grade::bronze);assert(toast.enqueue_preview_sequence());assert(creates>0&&images>0);assert(icon_creates>0 && text_creates>0);assert(glints.size()>10);bool moved=false;for(float x:glints)if(x!=glints.front())moved=true;assert(moved);
 }
 assert(destroys==0 && host_images.size()==static_cast<std::size_t>(creates));
 host_images.clear(); // Mock host unload/reset reclaims its owner's handles.
 assert(host_images.empty());
}
