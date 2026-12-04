# NASA Blue Marble Asset Attribution & Offline Packaging Notice

## 1. Asset Metadata
- **Title**: Blue Marble Next Generation — July 2004 (Global, 5400 × 2700)
- **Source Page**: https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/base-map/
- **Direct Download URL**: `https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/bmng-base/july/world.200407.3x5400x2700.jpg`
- **Original Filename**: `world.200407.3x5400x2700.jpg`
- **Image Dimensions**: `5400 × 2700` pixels (Equirectangular / Plate Carrée, RGB JPEG)
- **File Size**: `1,617,810` bytes
- **SHA-256**: `f55226d46d27e05511f2118dc6aa24f5dbf9b6b2cddc87cc6e0e7dd067c00b11`
- **Local Runtime Path**: `<EXE_DIR>\assets\world.200407.3x5400x2700.jpg`

## 2. NASA Media Usage Guidelines & Attribution
Per [NASA Media Usage Guidelines](https://www.nasa.gov/nasa-brand-center/images-and-media/):
- **Credit**: *NASA Earth Observatory / Blue Marble Next Generation (Reto Stöckli, NASA Goddard Space Flight Center)*
- NASA imagery is generally not copyrighted and may be used for educational, informational, and software visualization purposes without prior permission, provided NASA is acknowledged as the source and the imagery is not used to imply NASA endorsement of the product or organization.
- No NASA logo, insignia, or seal is used in this application.

## 3. Offline & Fallback Behavior
- The asset is bundled locally at build time via `S100Viewer.vcxproj` post-build deployment (`$(OutDir)assets\world.200407.3x5400x2700.jpg`).
- The application never initiates network requests, remote tile fetches, or runtime downloads.
- If the local JPEG is missing or corrupted at runtime, `GlobeSurfaceRenderer` logs the diagnostic reason once and falls back seamlessly to the local NEXORA Globe background renderer.
