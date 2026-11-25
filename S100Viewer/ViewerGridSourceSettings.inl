// Included within ViewerSourcePaths. Product/provider registration is host policy.
    struct GridSourceSettings {bool enabled=true,legacy=false;std::string format,trust="trusted";Path catalogue,data;};
    std::map<std::string,std::vector<std::string>> gridOrder;
    std::map<std::string,std::map<std::string,GridSourceSettings>> gridSettings;
    std::map<std::string,std::vector<ViewerGridSource>> gridSources;
    std::string gridError;
    static bool IsGridProduct(const std::string& p){return p=="S102"||p=="S104"||p=="S111";}
    bool SetGridSection(const std::string& section,const std::string& key,const std::string& value,const Path& directory){
        if(IsGridProduct(section)){
            if(key!="sources"||gridOrder.count(section))return false;auto& ids=gridOrder[section];size_t start=0;
            if(value.empty())return true;
            for(;;){auto end=value.find(',',start);auto id=value.substr(start,end==value.npos?end:end-start);auto a=id.find_first_not_of(" \t"),b=id.find_last_not_of(" \t");id=a==id.npos?"":id.substr(a,b-a+1);
                if(!ValidSourceId(id)||std::find(ids.begin(),ids.end(),id)!=ids.end()||ids.size()>=32)return false;ids.push_back(id);if(end==value.npos)break;start=end+1;}
            return true;
        }
        if(section.size()<=12||section.substr(4,8)!=".Source.")return false;auto product=section.substr(0,4),id=section.substr(12);if(!IsGridProduct(product)||!ValidSourceId(id))return false;auto& source=gridSettings[product][id];
        if(key=="enabled"||key=="allow_legacy_1_0"){if(value!="true"&&value!="false")return false;if(key=="enabled")source.enabled=value=="true";else source.legacy=value=="true";return true;}
        if(key=="trust_policy"){if(value!="trusted"&&value!="unsigned_plaintext")return false;source.trust=value;return true;}
        if(key=="format"){if(value!="exchange_set"&&value!="local_hdf5")return false;source.format=value;return true;}
        Path* path=key=="catalogue"?&source.catalogue:key=="data_path"?&source.data:nullptr;if(!path)return false;*path=std::filesystem::u8path(value);if(!path->empty()&&!path->is_absolute())*path=directory/(*path);*path=path->lexically_normal();return true;
    }
    bool FinalizeGridSources(bool allow104,uint32_t flags111){
        gridSources.clear();gridError.clear();
        for(auto& p:gridSettings)if(!gridOrder.count(p.first)){gridError=p.first+": sources 목록이 없습니다.";return false;}
        for(auto product:{"S102","S104","S111"}){
            if(!gridOrder.count(product))continue;
            auto& ids=gridOrder[product];auto& settings=gridSettings[product];auto& native=gridSources[product];
            for(auto& p:settings)if(std::find(ids.begin(),ids.end(),p.first)==ids.end()){gridError=std::string(product)+".Source."+p.first+": sources 목록에 없습니다.";return false;}
            for(auto& id:ids){auto found=settings.find(id);if(found==settings.end()){gridError=std::string(product)+".Source."+id+": 설정 절이 없습니다.";return false;}auto& source=found->second;if(!source.enabled)continue;
                const bool loose=std::string(product)=="S111";auto format=source.format.empty()?(loose?"local_hdf5":"exchange_set"):source.format;auto path=loose?source.data:source.catalogue;
                if(path.empty()||format!=(loose?"local_hdf5":"exchange_set")||source.trust!="unsigned_plaintext"||(!loose&&source.legacy)){
                    gridError=std::string(product)+".Source."+id+": 경로/format/trust_policy를 확인하세요. 현재 비보호 자료만 지원합니다.";return false;}
                native.push_back({id,path.u8string(),1u|(source.legacy?2u:0u),loose?2u:1u});}
            Path* old=std::string(product)=="S102"?&s102Root:(std::string(product)=="S104"?&s104Root:&s111Root);old->clear();
            if(!native.empty()){auto path=std::filesystem::u8path(native.front().path);*old=std::string(product)=="S111"?path:path.parent_path();}
        }
        // Legacy single-path settings remain supported; workers use old calls.
        (void)allow104;(void)flags111;return true;
    }
    const std::vector<ViewerGridSource>& GridSources(const std::string& product)const {static const std::vector<ViewerGridSource> empty;auto i=gridSources.find(product);return i==gridSources.end()?empty:i->second;}
