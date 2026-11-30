// Included inside ViewerSourcePaths; host configuration, not SDK ABI.
    struct S101Source {
        bool enabled=true;
        Path catalogue,update,permit,signature;
        std::string trust="trusted";
    };
    bool sourceListPresent=false;
    std::vector<std::string> sourceOrder;
    std::map<std::string,S101Source> s101Sources;
    static bool ValidSourceId(const std::string& id) {
        return !id.empty() && id.size()<=63 && std::all_of(id.begin(),id.end(),[](char c){
            return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';
        });
    }
    bool SetSection(const std::string& section,const std::string& key,const std::string& value,const Path& directory) {
        if(section=="S101") {
            if(key!="sources" || sourceListPresent)return false;
            sourceListPresent=true;
            size_t start=0;
            while(start<value.size()) {
                const auto end=value.find(',',start);auto id=value.substr(start,end==std::string::npos?end:end-start);
                const auto a=id.find_first_not_of(" \t"),b=id.find_last_not_of(" \t");
                id=a==std::string::npos?"":id.substr(a,b-a+1);
                if(!ValidSourceId(id) || std::find(sourceOrder.begin(),sourceOrder.end(),id)!=sourceOrder.end())return false;
                sourceOrder.push_back(id);if(sourceOrder.size()>32)return false;
                if(end==std::string::npos)break;start=end+1;
                if(start==value.size())return false;
            }
            return !sourceOrder.empty();
        }
        const std::string prefix="S101.Source.";
        if(section.compare(0,prefix.size(),prefix)!=0)return false;
        const auto id=section.substr(prefix.size());if(!ValidSourceId(id))return false;
        auto& source=s101Sources[id];
        if(key=="enabled") {if(value!="true"&&value!="false")return false;source.enabled=value=="true";return true;}
        if(key=="trust_policy") {if(value!="trusted"&&value!="development"&&value!="unsigned_plaintext")return false;source.trust=value;return true;}
        if (key == "credentials") return true; // Legacy setting; never opened.
        Path* path=key=="catalogue"?&source.catalogue:key=="update_catalogue"?&source.update:
            key=="permit"?&source.permit:key=="permit_signature"?&source.signature:nullptr;
        if(!path)return false;
        *path=std::filesystem::u8path(value);
        if(!path->empty()&&!path->is_absolute())*path=directory/(*path);
        *path=path->lexically_normal();return true;
    }
    bool FinalizeSources() {
        if(!sourceListPresent)return s101Sources.empty();
        s101Root.clear();s101UpdateRoot.clear();
        for(const auto& item:s101Sources)if(std::find(sourceOrder.begin(),sourceOrder.end(),item.first)==sourceOrder.end())return false;
        for(const auto& id:sourceOrder) {
            const auto found=s101Sources.find(id);if(found==s101Sources.end())return false;
            const auto& source=found->second;
            if(!source.enabled)continue;
            if(source.catalogue.empty())return false;
            if(s101Root.empty())s101Root=source.catalogue.parent_path();
        }
        return true;
    }
    bool UsesRegistry() const {return sourceListPresent;}
