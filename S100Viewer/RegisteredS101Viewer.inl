NxResult CS100ViewerView::LoadPart15OemModule() {
    // The developer-only OEM module is staged with the application.
    // Configuration cannot redirect native code loading to a different path.
    const auto path = m_settingsPath.parent_path() / L"NEXORA.Part15OemTest.dll";
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return error ? NX_ERROR_IO : NX_OK;
    if (!path.is_absolute()) return NX_ERROR_IO;
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return NX_ERROR_IO;

    const auto getOperations = reinterpret_cast<NxPart15GetOemOperationsFn>(
        GetProcAddress(module, "nxPart15GetOemOperations"));
    NxPart15OemOperations operations{sizeof(operations), NX_PART15_OEM_OPERATIONS_VERSION};
    NxResult result = getOperations ? getOperations(&operations) : NX_ERROR_UNSUPPORTED;
    if (result == NX_OK) result = nxSetPart15OemOperations(m_context, &operations);
    if (result == NX_OK) m_part15OemModule = module;
    else FreeLibrary(module);
    return result;
}

NxResult CS100ViewerView::RegisterS101Sources() {
    const auto trustRoot=Utf8(m_sources.part15TrustRoot);
    const auto trustResult=nxSetPart15TrustRootPath(m_context,trustRoot.empty()?nullptr:trustRoot.c_str());
    if(trustResult!=NX_OK)return trustResult;
    if(!m_sources.UsesRegistry())return NX_OK;
    std::vector<std::array<std::string,4>> paths;
    std::vector<NxS101SourceOptions> sources;
    paths.reserve(m_sources.sourceOrder.size());sources.reserve(m_sources.sourceOrder.size());
    for(const auto& id:m_sources.sourceOrder) {
        auto& spec=m_sources.s101Sources.at(id);if(!spec.enabled)continue;
        paths.push_back({Utf8(spec.catalogue),Utf8(spec.update),Utf8(spec.permit),Utf8(spec.signature)});
        const auto& p=paths.back();const auto optional=[](const std::string& text){return text.empty()?nullptr:text.c_str();};
        NxS101SourceOptions source{};source.struct_size=sizeof(source);
        source.source_id=id.c_str();source.catalogue_path=p[0].c_str();
        source.trust_policy=spec.trust=="unsigned_plaintext"?NX_S101_SOURCE_ALLOW_UNSIGNED_PLAINTEXT:
            spec.trust=="trusted"?NX_S101_SOURCE_REQUIRE_TRUSTED:NX_S101_SOURCE_DEVELOPMENT_ALLOW_UNTRUSTED;
        source.update_catalogue_path=optional(p[1]);source.permit_path=optional(p[2]);source.permit_signature_path=optional(p[3]);
        sources.push_back(source);
    }
    return nxSetS101Sources(m_context,sources.empty()?nullptr:sources.data(),static_cast<uint32_t>(sources.size()));
}
void CS100ViewerView::ConfigureRegisteredRequest(NxExchangeSceneOptions& options) const {
    if(!m_sources.UsesRegistry())return;
    options.flags=0;options.base_catalogue_path=nullptr;options.update_catalogue_path=nullptr;
    options.permit_path=nullptr;options.permit_signature_path=nullptr;
    options.credential_callback=nullptr;options.credential_user_data=nullptr;
}
