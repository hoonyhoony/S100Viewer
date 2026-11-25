#ifndef NEXORA_S102_PUBLIC_H
#define NEXORA_S102_PUBLIC_H

#include "nexora.h"

#if defined(NEXORA_S102_BUILD)
#define NX_S102_API __declspec(dllexport)
#else
#define NX_S102_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NxS102CellImpl* NxS102Cell;
typedef struct NxS102LayerImpl* NxS102Layer;
/* Per-handle PROJ resource directory containing proj.db. Absolute UTF-8 path,
   copied during this owner-thread call. No environment or other handle changes.
   Missing files: NX_ERROR_IO; invalid database: NX_ERROR_DATA. Failure preserves
   existing configuration. Set before rendering; changing it rebuilds transforms.
   Legacy callers may omit this and retain PROJ's default discovery. */
NX_S102_API NxResult NX_CALL nxS102SetProjectionDataPath(NxS102Cell cell,
    const char* directory_utf8);
NX_S102_API NxResult NX_CALL nxS102SetLayerProjectionDataPath(NxS102Layer layer,
    const char* directory_utf8);

typedef struct NxS102CellMetadata {
    uint32_t struct_size;
    int32_t horizontal_crs_epsg;
    int32_t vertical_datum_code;
    uint32_t reserved;
    double west_longitude_degrees, south_latitude_degrees;
    double east_longitude_degrees, north_latitude_degrees;
    uint64_t columns, rows;
} NxS102CellMetadata;

typedef struct NxS102RenderView {
    uint32_t struct_size;
    uint32_t width, height, stride;
    double center_longitude_degrees, center_latitude_degrees;
    double mercator_radians_per_pixel;
    double clockwise_rotation_degrees;
} NxS102RenderView;

typedef struct NxS102RenderReport {
    uint32_t struct_size;
    uint32_t reserved;
    uint64_t painted_pixels;
    float minimum_depth, maximum_depth;
    int32_t horizontal_crs_epsg, vertical_datum_code;
} NxS102RenderReport;

typedef struct NxS102DepthPortrayalSettings {
    uint32_t struct_size;
    uint32_t four_shades; /* 0=two water shades, 1=four water shades */
    uint32_t palette; /* 0=Day, 1=Dusk, 2=Night */
    uint32_t reserved; /* must be zero */
    double shallow_contour_meters, safety_contour_meters, deep_contour_meters;
} NxS102DepthPortrayalSettings;

/* Loads an extracted S-102 3.0.0 portrayal_catalogue.xml and executes its
   restricted BathymetryCoverage Lua rule. Supports CoverageColor/LookupEntry/
   CoverageFill:depth with Day/Dusk/Night sRGB palettes. Uses [low,high) depth
   intervals; depth < 0 uses DEPIT. Finite nonnegative contours are required;
   four-shade mode additionally requires shallow <= safety <= deep.
   Rendering thereafter uses opaque PC colours, missing depth is transparent.
   The caller composites using S-98 ordering; this is not full PC/S-98 support.
   No signature/trust verification occurs. Only owner-thread calls are valid.
   Paths/settings are copied; failure preserves the existing configuration.
   NULL path restores diagnostic colouring (settings must then be NULL). */
NX_S102_API NxResult NX_CALL nxS102SetDepthPortrayal(NxS102Cell cell,
    const char* catalogue_xml_utf8, const NxS102DepthPortrayalSettings* settings);

/* Optional S-102 Edition 3.0.0 single-cell grid module. Supports diagnostic
   colour or the restricted BathymetryCoverage rule configured above. Full
   S-98 portrayal, vertical datum conversion, signature validation and
   navigation approval are not implemented. Opening loads one local HDF5 cell into
   memory. path_utf8 must be an absolute NUL-terminated UTF-8 file path.
   The returned handle belongs to the calling thread and is released only by
   nxS102CloseCell on that same thread. On failure *out_cell is NULL and
   out_metadata remains unchanged. */
NX_S102_API NxResult NX_CALL nxS102OpenCell(const char* path_utf8,
    NxS102Cell* out_cell, NxS102CellMetadata* out_metadata);

/* Fills a caller-owned top-down straight-alpha BGRA8 buffer. Missing depth
   remains transparent. Colour is an auto-stretched diagnostic gradient until
   nxS102SetDepthPortrayal configures PC depth intervals and palette.
   The view uses WGS-84 degrees and ellipsoidal Mercator projected radians per
   pixel, matching the planar NEXORA map; no globe rendering is supported.
   Outputs remain unchanged on failure. An open handle may be rendered again
   after pan/zoom with no second HDF5 read. The caller composites this buffer
   with its own scene; this function does not modify an NxContext. */
NX_S102_API NxResult NX_CALL nxS102RenderGrid(NxS102Cell cell,
    const NxS102RenderView* view, void* bgra, uint64_t buffer_bytes,
    NxS102RenderReport* out_report);

NX_S102_API NxResult NX_CALL nxS102CloseCell(NxS102Cell cell);

typedef struct NxS102LayerOptions {
    uint32_t struct_size;
    uint32_t maximum_cells; /* 1..256; exceeding this fails without partial display */
    uint32_t maximum_mebibytes; /* 1..4096; decoded grid payload LRU budget */
    uint32_t reserved; /* zero */
} NxS102LayerOptions;

typedef struct NxS102LayerReport {
    uint32_t struct_size;
    uint32_t candidate_cells, rendered_cells, not_for_navigation_cells;
    uint64_t painted_pixels, cache_hits, cache_misses, cache_bytes, cache_evictions;
    float minimum_depth, maximum_depth;
    int32_t vertical_datum_code, vertical_datum_reference;
    uint32_t datum_conflict;
    uint32_t reserved;
} NxS102LayerReport;

#define NX_S102_DEPTH_HAS_UNCERTAINTY 1u
#define NX_S102_DEPTH_NOT_FOR_NAVIGATION 2u
#define NX_S102_DEPTH_CACHE_HIT 4u

typedef struct NxS102DepthInfo {
    uint32_t struct_size;
    uint32_t flags; /* NX_S102_DEPTH_* */
    double depth_meters, uncertainty_meters; /* uncertainty=0 if flag absent */
    double longitude_degrees, latitude_degrees; /* selected grid point, not input */
    double distance_meters; /* WGS-84 ellipsoidal geodesic to selected grid point */
    uint64_t row, column; /* zero-based grid indices */
    int32_t horizontal_crs_epsg, vertical_datum_reference, vertical_datum_code;
    uint32_t reserved;
    char dataset_id[256]; /* NUL-terminated UTF-8, copied into caller storage */
    char dataset_filename[256]; /* source file basename, not an absolute path */
} NxS102DepthInfo;

/* Query local catalogue coverage independently of displayed cells/scale/PC.
   Input order: WGS-84 longitude then latitude in degrees. On owner thread only.
   Uses the rendering grid LRU and per-handle PROJ data path. Candidates use the
   render priority order (approximate resolution, then path). At each candidate
   selects the nearest grid point; missing depth/outside grid tries next candidate.
   No interpolation or search for a distant valid sample in the same grid.
   NX_ERROR_NOT_FOUND means no local coverage/valid depth. Corrupt, unsupported,
   protected cells or configured limits return errors, not silent fallback.
   On failure *out_depth is unchanged; scene, BGRA and PC are never changed.
   Cache entries may be loaded/evicted. Returns one source datum without conversion;
   this is not S-101 Sounding, an S-98 combined depth or a navigation safety result.
   Does not authenticate source signatures. Output strings need no release. */
NX_S102_API NxResult NX_CALL nxS102QueryDepth(NxS102Layer layer,
    double longitude_degrees,double latitude_degrees,NxS102DepthInfo* out_depth);

/* Opens a plain S-102 3.0.0 exchange catalogue (not gzip or ZIP). Catalogue
   parsing uses the tested NOAA file:../ dataset URI layout under its exchange
   root (the parent directory of the catalogue's containing directory).
   entries with missing local files are not downloaded. Cell bounds are read
   during indexing, payloads lazily during rendering. No trust validation.
   Handle belongs to the creating thread; all layer calls use that thread.
   Failure sets *out_layer=NULL. Copied paths/options need not outlive the call. */
NX_S102_API NxResult NX_CALL nxS102OpenLayer(const char* catalogue_xml_utf8,
    const NxS102LayerOptions* options,NxS102Layer* out_layer);

/* Same PC contract as nxS102SetDepthPortrayal, applied to the entire layer.
   A failed update retains the current configuration. NULL/NULL resets it. */
NX_S102_API NxResult NX_CALL nxS102SetLayerDepthPortrayal(NxS102Layer layer,
    const char* catalogue_xml_utf8,const NxS102DepthPortrayalSettings* settings);

/* Selects local cells intersecting the rotated Mercator viewport. Positive
   catalogue approximateGridResolution ascending, then full path, is the
   deterministic priority order (unknown resolution last). The first valid
   depth wins; missing pixels fall back to the next cell. Colours are applied
   once after composition, so diagnostic stretching has no per-cell seams.
   Mixed vertical datum reference/code, corrupt cells, protected cells or an
   exceeded selection/cache limit fail and leave BGRA unchanged. On render
   failure out_report contains partial diagnostics, not a displayed scene.
   No local coverage succeeds with a transparent frame. Antimeridian crossing
   is unsupported. Cache payloads are evicted by LRU within maximum_mebibytes;
   transient HDF5, screen buffers and catalogue metadata are outside that cap.
   Size/mtime changes invalidate cached grids. Reopen after catalogue or
   coverage changes; clear cache for a forced reread. This is not S-98 scene
   composition and performs no vertical datum conversion or navigation test. */
NX_S102_API NxResult NX_CALL nxS102RenderLayer(NxS102Layer layer,
    const NxS102RenderView* view,void* bgra,uint64_t buffer_bytes,
    NxS102LayerReport* out_report);
NX_S102_API NxResult NX_CALL nxS102ClearLayerCache(NxS102Layer layer);
NX_S102_API NxResult NX_CALL nxS102CloseLayer(NxS102Layer layer);

#ifdef __cplusplus
}
#endif
#endif
