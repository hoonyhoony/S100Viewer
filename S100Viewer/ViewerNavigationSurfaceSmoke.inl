// Real public-API surface fixture. Only --navigation-integration-smoke calls
// this on its owner/UI thread, with product workers absent. No HDF5 handle
// crosses to the integration worker; only the immutable numerical surface does.
static std::shared_ptr<S102ViewerSurface> PrepareNavigationSmokeSurface(const std::filesystem::path& data,
    const std::filesystem::path& directory)
{
    const auto check=[](NxResult code){if(code!=NX_OK)throw std::runtime_error("native surface setup result="+std::to_string(code));};
    const auto proc=[](HMODULE m,const char* name){auto p=GetProcAddress(m,name);if(!p)throw std::runtime_error(name);return p;};
    HMODULE water=LoadLibraryExW((directory/L"NEXORA.S104.dll").c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
    if(!water)throw std::runtime_error("S104 runtime");
    struct Water {HMODULE m;~Water(){FreeLibrary(m);}} module{water};
    const auto open4=reinterpret_cast<decltype(&nxS104OpenCatalogue)>(proc(water,"nxS104OpenCatalogue"));
    const auto close4=reinterpret_cast<decltype(&nxS104CloseLayer)>(proc(water,"nxS104CloseLayer"));
    const auto metadata=reinterpret_cast<decltype(&nxS104GetDatasetInfo)>(proc(water,"nxS104GetDatasetInfo"));
    const auto read=reinterpret_cast<decltype(&nxS104ReadWaterLevelGrid)>(proc(water,"nxS104ReadWaterLevelGrid"));
    const auto cat=(data/L"S104/NOAA/ed2.0.0/_CATALOG/CATALOG.XML").u8string();
    const auto fc=(data/L"FC/104_Feature_Catalogue/S-104/CATALOGUES/104_Feature Catalogue_2.0.0.xml").u8string();
    NxS104OpenOptions options4{sizeof(options4),NX_S104_OPEN_ALLOW_UNSIGNED_PLAINTEXT,cat.c_str(),fc.c_str()};
    NxS104Layer h4=nullptr;check(open4(&options4,&h4));
    struct Layer4 {NxS104Layer h;decltype(close4) f;~Layer4(){f(h);}} layer4{h4,close4};
    NxS104DatasetInfo info4{sizeof(info4)};check(metadata(h4,0,&info4));
    if(info4.rows*info4.columns>16000000)throw std::runtime_error("grid fixture bound");
    std::vector<NxWaterLevelSample> samples(static_cast<size_t>(info4.rows*info4.columns));
    NxWaterLevelGridInfo fieldInfo{sizeof(fieldInfo)};
    check(read(h4,0,info4.first_time_unix_seconds,info4.first_time_unix_seconds,0,16000000,samples.data(),samples.size()*sizeof(samples[0]),&fieldInfo));
    NxWaterLevelGrid grid{fieldInfo,samples.data(),samples.size()*sizeof(samples[0])};
    auto result=std::make_shared<S102ViewerSurface>();
    result->module=LoadLibraryExW((directory/L"NEXORA.S102.dll").c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
    if(!result->module)throw std::runtime_error("S102 runtime");
    const auto open2=reinterpret_cast<decltype(&nxS102OpenLayer)>(proc(result->module,"nxS102OpenLayer"));
    const auto close2=reinterpret_cast<decltype(&nxS102CloseLayer)>(proc(result->module,"nxS102CloseLayer"));
    const auto projection=reinterpret_cast<decltype(&nxS102SetLayerProjectionDataPath)>(proc(result->module,"nxS102SetLayerProjectionDataPath"));
    const auto prepare=reinterpret_cast<decltype(&nxS102PrepareWaterLevelSurface)>(proc(result->module,"nxS102PrepareWaterLevelSurface"));
    const auto metadata2=reinterpret_cast<decltype(&nxS102GetWaterLevelSurfaceInfo)>(proc(result->module,"nxS102GetWaterLevelSurfaceInfo"));
    result->close=reinterpret_cast<decltype(result->close)>(proc(result->module,"nxS102CloseWaterLevelSurface"));
    result->query=reinterpret_cast<decltype(result->query)>(proc(result->module,"nxS102QueryWaterLevelSurface"));
    const auto cat2=(data/L"S102/NOAA/ed3.0.0/_CATALOG/CATALOG.XML").u8string(),proj=(data/L"proj").u8string();
    NxS102LayerOptions options2{sizeof(options2),64,1024,0};NxS102Layer h2=nullptr;check(open2(cat2.c_str(),&options2,&h2));
    struct Layer2 {NxS102Layer h;decltype(close2) f;~Layer2(){f(h);}} layer2{h2,close2};check(projection(h2,proj.c_str()));
    NxGeoBounds bounds{sizeof(bounds),0,-79.9501,32.5499,-79.9499,32.5501};
    NxS102WaterLevelSurfaceOptions surface{sizeof(surface)};surface.maximum_mebibytes=1024;surface.display_scale_denominator=175000;
    check(prepare(h2,&bounds,&grid,1,&surface,&result->handle));check(metadata2(result->handle,&result->info));
    return result;
}
