#ifndef BC_API_INTERNAL_H
#define BC_API_INTERNAL_H
#include "api.h"
#include "bc/jobs.h"
/* Service implementation only. Callers own an authorized transaction. */
BcStatus bc_api_error(BcError *, BcStatus, const char *);
BcStatus bc_api_guest_access(BcStore *, const BcApiRequest *, yyjson_val *, BcApiResponse *, BcError *);
/* Preserve one absolute deadline through nested calls; never renew a request. */
BcStatus bc_api_request_bound_deadline(const BcApiRequest *, BcApiRequest *, BcError *);
BcStatus bc_api_deadline_remaining(const BcApiRequest *, uint64_t *, BcError *);
bool bc_api_identifier(const char *);
BcStatus bc_api_new_id(char[37], BcError *);
bool bc_api_timestamp(char[32]);
BcStatus bc_api_serialize(yyjson_mut_doc *, BcString *, BcError *);
bool bc_api_put_string(yyjson_mut_doc *, yyjson_mut_val *, const char *, const char *);
bool bc_api_copy_member(yyjson_mut_doc *, yyjson_mut_val *, const char *, yyjson_val *);
BcStatus bc_api_db_query(BcStore *, const char *, int, const char *const *, PGresult **, BcError *);
BcStatus bc_api_bytea_json(PGresult *, int, int, BcJson *, BcError *);
BcStatus bc_api_generated_bytea_json(PGresult *, int, int, BcJson *, BcError *);
BcStatus bc_api_heavy_guard(BcStore *, BcError *);
BcStatus bc_api_generated_response(BcSchemaRegistry *, const char *, BcJson *, unsigned, BcApiResponse *,
                                   BcError *);
BcStatus bc_api_generated_response_for(BcSchemaRegistry *, const char *, const char *, BcJson *, unsigned,
                                       BcApiResponse *, BcError *);
BcStatus bc_api_json_response(BcSchemaRegistry *, const char *, BcJson *, unsigned, BcApiResponse *,
                              BcError *);
BcStatus bc_api_mut_response(BcSchemaRegistry *, const char *, yyjson_mut_doc *, unsigned, BcApiResponse *,
                             BcError *);
BcStatus bc_api_json_response_for(BcSchemaRegistry *, const char *, const char *, BcJson *, unsigned,
                                  BcApiResponse *, BcError *);
BcStatus bc_api_mut_response_for(BcSchemaRegistry *, const char *, const char *, yyjson_mut_doc *, unsigned,
                                 BcApiResponse *, BcError *);
BcStatus bc_api_record_lookup(BcStore *, const char *, const char *, const char *, BcJson *, char[37],
                              BcError *);
BcStatus bc_api_record_page(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *, const char *,
                            const char *, const char *, BcApiResponse *, BcError *);
BcStatus bc_api_dataset_records(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                BcApiResponse *, BcError *);
BcStatus bc_api_seal(yyjson_mut_doc *, char[65], BcError *);
BcStatus bc_api_replay(BcStore *, const BcApiRequest *, const char *, const char *, yyjson_val *, char[65],
                       bool *, BcApiResponse *, BcError *);
BcStatus bc_api_get_project(BcStore *, const char *, BcJson *, BcError *);
BcStatus bc_api_project_guard(BcStore *, const BcApiRequest *, const char *, bool, BcJson *, BcError *);
BcStatus bc_api_project_advance(BcStore *, BcSchemaRegistry *, const char *, BcJson *, BcError *);
BcStatus bc_api_artifact_content(const BcApiConfig *, BcStore *, const char *, BcApiResponse *, BcError *);
BcStatus bc_api_review(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                       yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_response_access(BcStore *, const BcApiResponse *, BcError *);
BcStatus bc_api_artifact_refs_access(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus bc_api_job(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *, yyjson_val *,
                    BcApiResponse *, BcError *);
BcStatus bc_api_job_access(BcStore *, const char *, char[37], BcError *);
BcStatus bc_api_inventory(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *, const char *,
                          yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_quantity_support(BcStore *, BcSchemaRegistry *, const char *, BcApiResponse *, BcError *);
BcStatus bc_api_quantity_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                 const char *, BcApiResponse *, BcError *);
BcStatus bc_api_quantity_commit(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_quantity_record_access(BcStore *, const char *, const char *, const char *, BcError *);
BcStatus bc_api_quantity_job_access(BcStore *, const char *, const char *, BcError *);
BcStatus bc_api_quantity_import_read(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                     const char *, BcApiResponse *, BcError *);
BcStatus bc_api_quantity_inventory_revisions(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                             const char *, BcApiResponse *, BcError *);
BcStatus bc_api_scenario_create(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_scenario_preview(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                 const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_scenario_record_access(BcStore *, const char *, const BcRecordRef *, BcError *);
BcStatus bc_api_scenario_head(BcStore *, BcSchemaRegistry *, const char *, const char *, BcApiResponse *,
                              BcError *);
BcStatus bc_api_mapping_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_mapping_commit(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                               const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_mapping_job_access(BcStore *, const char *, const char *, BcError *);
BcStatus bc_api_mapping_worker_once(const BcWorkerConfig *, bool *, BcError *);
BcStatus bc_api_mapping_resource_slot(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                      const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_mapping_resource_revision(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                          BcApiResponse *, BcError *);
BcStatus bc_api_assessment_transition(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                      const BcApiRequest *, const char *, yyjson_val *, BcApiResponse *,
                                      BcError *);
BcStatus bc_api_assessment_transition_view(BcStore *, BcSchemaRegistry *, const char *, BcApiResponse *,
                                           BcError *);
BcStatus bc_api_scenario_summary_store(BcStore *, BcSchemaRegistry *, const char *, yyjson_val *, BcError *);
BcStatus bc_api_ui_scenarios(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                             BcApiResponse *, BcError *);
BcStatus bc_api_ui_calculation(BcStore *, BcSchemaRegistry *, const char *, BcApiResponse *, BcError *);
BcStatus bc_api_ui_assessment_reviews(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                      BcApiResponse *, BcError *);
BcStatus bc_api_ui_coverage(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *, const char *,
                            BcApiResponse *, BcError *);
/* Return a closed resource revision; PUT compares the project head as well as
 * the resource's previous_revision and advances both in one transaction. */
BcStatus bc_api_project_resource_with_config(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                             const char *, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_project_resource_with_physical_choices(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,const char *,yyjson_val *,yyjson_val *,BcApiResponse *,BcError *);
BcStatus bc_api_project_resource(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *,
                                 const char *, yyjson_val *, BcApiResponse *, BcError *);
#endif
