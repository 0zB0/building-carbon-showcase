#ifndef BC_SCENARIO_BASE_PHYSICAL_H
#define BC_SCENARIO_BASE_PHYSICAL_H
#include "internal.h"
typedef struct {
    Sc *c;
    const BcScenarioSources *sources;
    ScRecordIndex *source_index;
    yyjson_val *scope, *lifecycle, *epd_source_sets;
    yyjson_mut_val *flows, *events, *selections;
    void *owner;
    bool (*reviewed)(void *, const char *, yyjson_val *, const char *);
    bool inspection_only;
    yyjson_val **scope_ids;
    size_t scope_count;
    ScRecordIndex *physical_index, *plan_index;
    bool average_checked, average_enabled;
    bool average_v2_resource_checked;
    yyjson_val *average_v2_resource;
} ScBasePhysical;
/* Appends only source-derived rows. All inputs and exact current review/source
 * records are borrowed; the caller discards its whole document on any error. */
BcStatus sc_base_physical_expand(ScBasePhysical *);
/* Appends one opaque B2 flow for an explicitly selected, reviewed binding only.
 * Called after the ordinary BASE selected-source arrays have been assembled. */
BcStatus sc_base_physical_maintenance(ScBasePhysical *, yyjson_mut_val *base_bundle);
/* Add a reviewed period aggregate to the genuine initial selection. The
 * attribution is mandatory; this emits no physical replacement or terminal row. */
BcStatus sc_base_physical_average(ScBasePhysical *, yyjson_mut_val *base_bundle);
#endif
