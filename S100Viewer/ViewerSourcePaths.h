#pragma once
#include <filesystem>
#include "ViewerGridSources.h"
#include <map>
#include <vector>
#include <algorithm>
#include <string>

// Host settings only; SDK APIs still receive explicit absolute UTF-8 paths.
struct ViewerSourcePaths {
    using Path=std::filesystem::path;
    Path legacyRoot,s101Root,s101UpdateRoot,s101Feature,s101Portrayal;
    Path s104Root,s104Feature,s111Root,s111Feature;
    Path part15TrustRoot,s101Permit,s101Signature,s101Credentials,s102Root,s102Portrayal,projectionRoot;
    std::map<std::string,bool> explicitKeys;
#include "ViewerRegisteredSources.h"
#include "ViewerGridSourceSettings.inl"
    bool Set(const std::string& key,const std::string& value,const Path& settingsDirectory) {
        Path* destination=nullptr;
        if(key=="data_root") destination=&legacyRoot;
        else if(key=="S101_data_root") destination=&s101Root;
        else if(key=="S101_update_data_root") destination=&s101UpdateRoot;
        else if(key=="part15_trust_root") destination=&part15TrustRoot;
        else if(key=="S101_feature_catalogue") destination=&s101Feature;
        else if(key=="S101_portrayal_catalogue") destination=&s101Portrayal;
        else if(key=="S101_permit") destination=&s101Permit;
        else if(key=="S101_permit_signature") destination=&s101Signature;
        else if(key=="S101_credentials") destination=&s101Credentials;
        else if(key=="S111_data_root") destination=&s111Root;
        else if(key=="S111_feature_catalogue") destination=&s111Feature;
        else if(key=="S104_data_root") destination=&s104Root;
        else if(key=="S104_feature_catalogue") destination=&s104Feature;
        else if(key=="S102_data_root") destination=&s102Root;
        else if(key=="S102_portrayal_catalogue") destination=&s102Portrayal;
        else if(key=="projection_data_root") destination=&projectionRoot;
        else return false;
        auto path=std::filesystem::u8path(value);
        if(!path.empty() && !path.is_absolute()) path=settingsDirectory/path;
        *destination=path.lexically_normal(); explicitKeys[key]=true; return true;
    }
    void ResolveLegacyDefaults() {
        if(legacyRoot.empty()) return;
        const auto fallback=[&](const char* key,Path& target,const Path& relative) {
            if(!explicitKeys.count(key)) target=legacyRoot/relative;
        };
        fallback("S101_data_root",s101Root,L"S100_ROOT");
        fallback("S101_update_data_root",s101UpdateRoot,L"S100_ROOT_UPDATE");
        fallback("S101_feature_catalogue",s101Feature,L"101_Feature_Catalogue/S-101/CATALOGUES/101_Feature_Catalogue_2.0.0.xml");
        fallback("S101_portrayal_catalogue",s101Portrayal,L"101_Portrayal_Catalogue/S-101/CATALOGUES/101_Portrayal_Catalogue_2.0.0/PortrayalCatalog/portrayal_catalogue.xml");
        fallback("S101_permit",s101Permit,L"PERMIT.XML");
        fallback("S101_permit_signature",s101Signature,L"PERMIT.SIGN");
        fallback("S101_credentials",s101Credentials,L"NEXORA.Part15.settings");
        fallback("S102_data_root",s102Root,L"S102/NOAA/ed3.0.0/_CATALOG");
        fallback("S102_portrayal_catalogue",s102Portrayal,L"102_Portrayal_Catalogue/S-102/CATALOGUES/102_Portrayal_Catalogue_3.0.0/PortrayalCatalog/portrayal_catalogue.xml");
        fallback("projection_data_root",projectionRoot,L"proj");
    }
    Path S101Catalogue() const { return s101Root.empty()?Path{}:s101Root/L"CATALOG.XML"; }
    Path S101UpdateCatalogue() const { return s101UpdateRoot.empty()?Path{}:s101UpdateRoot/L"CATALOG.XML"; }
    Path S104Catalogue() const { return s104Root.empty()?Path{}:s104Root/L"CATALOG.XML"; }
    Path S102Catalogue() const { return s102Root.empty()?Path{}:s102Root/L"CATALOG.XML"; }
};