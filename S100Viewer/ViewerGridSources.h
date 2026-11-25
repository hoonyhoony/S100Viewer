#pragma once
#include <windows.h>
#include <nexora_s102.h>
#include <nexora_s104.h>
#include <nexora_s111.h>
#include <string>
#include <vector>
struct ViewerGridSource {std::string id,path;uint32_t flags=0,kind=0;};
inline std::vector<NxDataSource> ViewerNativeSources(const std::vector<ViewerGridSource>& s){std::vector<NxDataSource> out;for(auto& e:s)out.push_back({sizeof(NxDataSource),e.flags,e.kind,0,e.id.c_str(),e.path.c_str()});return out;}
inline NxResult ViewerOpenS102(HMODULE dll,const std::vector<ViewerGridSource>& s,const char* legacy,const NxS102LayerOptions* options,NxS102Layer* out){
 if(s.empty()){auto f=reinterpret_cast<decltype(&nxS102OpenLayer)>(GetProcAddress(dll,"nxS102OpenLayer"));return f?f(legacy,options,out):NX_ERROR_ABI_MISMATCH;}
 auto f=reinterpret_cast<decltype(&nxS102OpenSources)>(GetProcAddress(dll,"nxS102OpenSources"));auto defs=ViewerNativeSources(s);return f?f(defs.data(),uint32_t(defs.size()),options,out):NX_ERROR_ABI_MISMATCH;}
inline NxResult ViewerOpenS104(HMODULE dll,const std::vector<ViewerGridSource>& s,const NxS104OpenOptions* options,NxS104Layer* out){
 if(s.empty()){auto f=reinterpret_cast<decltype(&nxS104OpenCatalogue)>(GetProcAddress(dll,"nxS104OpenCatalogue"));return f?f(options,out):NX_ERROR_ABI_MISMATCH;}
 auto f=reinterpret_cast<decltype(&nxS104OpenSources)>(GetProcAddress(dll,"nxS104OpenSources"));auto defs=ViewerNativeSources(s);return f?f(defs.data(),uint32_t(defs.size()),options->feature_catalogue_path_utf8,out):NX_ERROR_ABI_MISMATCH;}
inline NxResult ViewerOpenS111(HMODULE dll,const std::vector<ViewerGridSource>& s,const NxS111OpenOptions* options,NxS111Layer* out){
 if(s.empty()){auto f=reinterpret_cast<decltype(&nxS111Open)>(GetProcAddress(dll,"nxS111Open"));return f?f(options,out):NX_ERROR_ABI_MISMATCH;}
 auto f=reinterpret_cast<decltype(&nxS111OpenSources)>(GetProcAddress(dll,"nxS111OpenSources"));auto defs=ViewerNativeSources(s);return f?f(defs.data(),uint32_t(defs.size()),options->feature_catalogue_path_utf8,out):NX_ERROR_ABI_MISMATCH;}
