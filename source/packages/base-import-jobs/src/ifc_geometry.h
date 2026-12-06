#ifndef BC_IFC_GEOMETRY_H
#define BC_IFC_GEOMETRY_H
#include "bc/base_import_jobs.h"
#define BI_IFC_COORDINATE_BYTES 256u
typedef struct BiIfcGeometry BiIfcGeometry;
typedef struct {
    bool fingerprint_known, solid_verified;
    char geometry_hash[65], reason[128];
    char minimum[3][BI_IFC_COORDINATE_BYTES], maximum[3][BI_IFC_COORDINATE_BYTES];
    char volume[BI_IFC_COORDINATE_BYTES];
} BiIfcSolid;
/* Source has already passed the isolated native adapter and exact FS SHA check.
 * This bounded reader follows STEP references; it performs no filesystem access
 * or native kernel execution. IFCZIP uses the same limited in-memory decoder.
 * Numeric proof is restricted to one filled rectangular IfcExtrudedAreaSolid,
 * resolved SI length units and translation-only local placements. A proxy
 * IfcBoundingBox, openings, map conversion or unsupported shape never proves a
 * filled physical partition. Source geometry fingerprints are separate from
 * numerical solid acceptance. */
BcStatus bi_ifc_geometry_open(BcAllocator *, BcStringView, BiIfcGeometry **, BcError *);
void bi_ifc_geometry_close(BiIfcGeometry *);
BcStatus bi_ifc_geometry_solid(BiIfcGeometry *, uint32_t element_step_id, BiIfcSolid *, BcError *);
/* Exact decoded STEP member, borrowed for a source Evidence anchor. */
BcStringView bi_ifc_geometry_step_source(const BiIfcGeometry *);
/* Borrowed exact records from the bounded, already validated STEP source.
 * Quantitative projection uses these to follow explicit material/void/assembly
 * relationships without broadening the replacement solid proof contract. */
size_t bi_ifc_geometry_record_count(const BiIfcGeometry *);
uint32_t bi_ifc_geometry_record_id(const BiIfcGeometry *, size_t index);
BcStringView bi_ifc_geometry_record_type(BiIfcGeometry *, uint32_t step_id);
BcStringView bi_ifc_geometry_record_source(BiIfcGeometry *, uint32_t step_id);
BcStringView bi_ifc_geometry_record_argument(BiIfcGeometry *, uint32_t step_id, size_t index);
BcStatus bi_ifc_geometry_name(BiIfcGeometry *, uint32_t element_step_id, BcString *, BcError *);
/* Only verified solids; touching faces are allowed, interior overlap is not.
 * The pieces must exactly cover one containing solid, without rounding. */
BcStatus bi_ifc_geometry_partition(BcAllocator *, const BiIfcSolid *whole, const BiIfcSolid *pieces,
                                   size_t piece_count, BcError *);
#endif
