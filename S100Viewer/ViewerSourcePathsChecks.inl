// No chart data needed: verifies explicit paths, relative paths and legacy precedence.
inline bool ViewerSourcePathChecks(const std::filesystem::path& directory) {
    ViewerSourcePaths paths;
    const auto root=directory/L"arbitrary renamed folders";
    paths.Set("S101_data_root",(root/L"Korea ENC").u8string(),directory);
    paths.Set("S104_data_root","custom/water level",directory);
    paths.Set("S104_feature_catalogue","catalogues/S104.xml",directory);
    paths.Set("S102_data_root","custom/bathymetry",directory);
    paths.Set("S101_update_data_root","",directory);
    paths.Set("S102_portrayal_catalogue","styles/custom.xml",directory);
    paths.Set("projection_data_root","projection database",directory);
    paths.Set("data_root",(root/L"old layout").u8string(),directory);
    paths.ResolveLegacyDefaults();
    return paths.S104Catalogue()==directory/L"custom/water level/CATALOG.XML" &&
        paths.s104Feature==directory/L"catalogues/S104.xml" && paths.S101Catalogue()==root/L"Korea ENC/CATALOG.XML" &&
        paths.S102Catalogue()==directory/L"custom/bathymetry/CATALOG.XML" &&
        paths.S101UpdateCatalogue().empty() &&
        paths.s102Portrayal==directory/L"styles/custom.xml" &&
        paths.projectionRoot==directory/L"projection database" &&
        paths.s101Permit==root/L"old layout/PERMIT.XML";
}