#ifndef BC_IFC_QUANTITATIVE_GEOMETRY_H
#define BC_IFC_QUANTITATIVE_GEOMETRY_H
#include "ifc_geometry.h"
#define IQ_SOLIDS 128u
#define IQ_OPENINGS 128u
typedef struct {
    char minimum[3][BI_IFC_COORDINATE_BYTES], maximum[3][BI_IFC_COORDINATE_BYTES];
    uint32_t item_id;
} IqBox;
typedef struct {
    int axis[3][3];
    char offset[3][BI_IFC_COORDINATE_BYTES];
} IqTransform;
typedef struct {
    IqBox gross[IQ_SOLIDS], net[IQ_SOLIDS];
    size_t gross_count, net_count, opening_count;
    uint32_t opening_ids[IQ_OPENINGS];
    IqTransform product_transform;
    char gross_volume[BI_IFC_COORDINATE_BYTES], net_volume[BI_IFC_COORDINATE_BYTES];
    char gross_side_area[BI_IFC_COORDINATE_BYTES], net_side_area[BI_IFC_COORDINATE_BYTES];
    char gross_footprint_area[BI_IFC_COORDINATE_BYTES], net_footprint_area[BI_IFC_COORDINATE_BYTES];
    char total_surface_area[BI_IFC_COORDINATE_BYTES];
    bool usable, georeferenced;
    char reason[128];
} IqShape;
typedef struct IqGeometry IqGeometry;
/* An exact analytic subset of fully filled IFC solids, not extents. Signed
 * orthogonal axis placements, disjoint solid unions and rectangular voids are
 * resolved in engineering SI coordinates. Map conversion must preserve the
 * declared physical unit scale; its translation/axis rotation is provenance.
 * No triangulation, guessed density or float-to-decimal conversion is used. */
BcStatus iq_geometry_open(BcAllocator *, BcStringView, IqGeometry **, BcError *);
void iq_geometry_close(IqGeometry *);
BiIfcGeometry *iq_geometry_step(IqGeometry *);
BcStatus iq_geometry_shape(IqGeometry *, uint32_t product_id, IqShape *, BcError *);
BcStatus iq_geometry_local_boxes(IqGeometry *, const IqShape *, bool net,
                                  IqBox out[IQ_SOLIDS], size_t *, BcError *);
BcStatus iq_geometry_box_volume(BcAllocator *, const IqBox *, char out[BI_IFC_COORDINATE_BYTES], BcError *);
BcStatus iq_geometry_intersection(BcAllocator *, const IqBox *, const IqBox *, IqBox *, bool *, BcError *);
BcStatus iq_geometry_scale_length(IqGeometry *, BcStringView, char out[BI_IFC_COORDINATE_BYTES], BcError *);
const char *iq_geometry_georeference_state(const IqGeometry *);
const char *iq_geometry_coordinate_mode(const IqGeometry *);
#endif
