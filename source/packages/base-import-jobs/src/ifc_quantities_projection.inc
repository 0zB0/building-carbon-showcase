/* Included by ifc_candidates.c: one bounded C17 projection and allocator. */
static const char *quantitative_algorithm="carbon.ifc.filled-orthogonal-solids/1.0.0";
static bool eq(BcStringView value,const char *text_value) {return value.data && value.len==strlen(text_value) && !memcmp(value.data,text_value,value.len);}
static yyjson_mut_val *quantitative_find(Projection *p,const char *array,const char *id) {
    yyjson_mut_val *values=yyjson_mut_obj_get(p->records,array);
    for(size_t i=0;i<yyjson_mut_arr_size(values);i++) {
        yyjson_mut_val *value=yyjson_mut_arr_get(values,i),*key=yyjson_mut_obj_get(value,"id");
        if(yyjson_mut_is_str(key) && !strcmp(yyjson_mut_get_str(key),id))return value;
    }
    return NULL;
}
static BcStatus quantitative_freeze(Projection *p,yyjson_mut_val *value,BcJson *out) {
    return value?bi_freeze(p->allocator,p->doc,value,BC_BASE_IMPORT_SOURCE_BYTES,out,p->error):bi_error(p->error,BC_INVALID_INPUT,"IFC_QUANTITATIVE_RECORD_MISSING");
}
static yyjson_mut_val *quantitative_pin(Projection *p,yyjson_val *value) {
    yyjson_mut_val *pin=yyjson_mut_obj(p->doc);
    return pin && bi_copy(p->doc,pin,"id",get(value,"id")) && bi_copy(p->doc,pin,"content_hash",get(value,"content_hash"))?pin:NULL;
}
static BcStatus quantitative_anchor(Projection *p) {
    BcStatus st=identifier(p,"quantitative-exact-step-source",0,p->quantitative_evidence_id);
    BcStringView source=bi_ifc_geometry_step_source(iq_geometry_step(p->geometry));
    yyjson_mut_val *v=yyjson_mut_obj(p->doc),*locator=yyjson_mut_obj(p->doc);
    bool ok=common(p,v,p->quantitative_evidence_id) && locator && source.data && source.len &&
        bi_string(p->doc,v,"source_document_id",p->source->artifact_id) && bi_string(p->doc,v,"source_content_hash",p->source->artifact.sha256) &&
        bi_string(p->doc,locator,"kind","manual") && bi_string(p->doc,locator,"author",p->metadata->created_by) && bi_string(p->doc,locator,"reason","Complete exact validated STEP member; quantitative source closure includes units, placements, filled-solid profiles, openings and material relationships. Original archive/source SHA remains authoritative.") &&
        yyjson_mut_obj_add_val(p->doc,v,"locator",locator) && yyjson_mut_obj_add_strncpy(p->doc,v,"source_text",source.data,source.len) &&
        bi_string(p->doc,v,"supported_claim","Exact original IFC source for explicit quantitative derivation. Numeric results are unreviewed candidates; material/geometry quality and measurement meanings remain separate.");
    if(st==BC_OK)st=ok?seal(p,"evidence","Evidence",v):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK && !yyjson_mut_obj_add_val(p->doc,p->records,"ifc_quantity_derivations",yyjson_mut_arr(p->doc)))st=bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    return st;
}
static yyjson_val *quantitative_unit(Projection *p,const char *dimension_name,const char *name) {
    yyjson_arr_iter it=yyjson_arr_iter_with(get(p->registry,"units"));yyjson_val *unit,*found=NULL;
    while((unit=yyjson_arr_iter_next(&it)))if(equal(unit,"dimension",dimension_name) && equal(unit,"unit_id",name) && equal(unit,"scale_to_si","1")) {if(found)return NULL;found=unit;}
    return found;
}
static BcStatus quantitative_observation(Projection *p,Entry *entry,const char *element,const char *metric,
    const char *meaning,const char *amount,const char *dimension_name,const char *unit_name,const char *net_gross,
    const char *method,const char *basis,const char *identity_role,uint32_t component,char out[37]) {
    BcStatus st=identifier(p,identity_role,component?component:entry->id,out);yyjson_val *unit=quantitative_unit(p,dimension_name,unit_name);
    bool known=amount && unit;yyjson_mut_val *v=yyjson_mut_obj(p->doc),*evidence=yyjson_mut_arr(p->doc),*state=yyjson_mut_obj(p->doc);
    char path[300];int n=snprintf(path,sizeof(path),"ifc-quantitative:element:#%zu/%s/component:#%u",entry->id,metric,component);
    bool ok=common(p,v,out) && evidence && state && n>0 && (size_t)n<sizeof(path) &&
        bi_string(p->doc,v,"subject_id",element) && bi_string(p->doc,v,"raw_value",amount?amount:"__UNRESOLVED_VALIDATED_GEOMETRY__") &&
        bi_string(p->doc,v,"raw_unit",unit_name) && bi_string(p->doc,v,"value_state",known?"known":"unknown") &&
        bi_string(p->doc,v,"quantity_semantics",meaning) && bi_string(p->doc,v,"net_gross",net_gross) &&
        bi_string(p->doc,v,"measurement_basis",basis) && bi_string(p->doc,v,"method",method) && bi_string(p->doc,v,"source_path",path) &&
        add_evidence(p,evidence,p->quantitative_evidence_id) && yyjson_mut_obj_add_val(p->doc,v,"evidence_ids",evidence) &&
        bi_string(p->doc,v,"geometry_quality",amount?"usable":"incomplete") && bi_string(p->doc,v,"algorithm_revision",quantitative_algorithm) &&
        bi_string(p->doc,state,"acquisition","structured_import") && bi_string(p->doc,state,"review","candidate") && bi_string(p->doc,state,"representativeness","generic") &&
        yyjson_mut_obj_add_val(p->doc,v,"status",state);
    if(known)ok=ok && bi_string(p->doc,v,"value",amount) && yyjson_mut_obj_add_val(p->doc,v,"unit",unit_ref(p,unit));
    if(st==BC_OK)st=ok?seal(p,"quantities","QuantityObservation",v):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    return st;
}
static BcStatus quantitative_candidates(Projection *p,Entry *entry,const char *element,const IqShape *shape) {
    static const char *kinds[]={"geometry_net_volume","geometry_gross_volume","geometry_net_side_area","geometry_gross_side_area",
        "geometry_net_footprint_area","geometry_gross_footprint_area","geometry_total_surface_area"};
    static const char *meanings[]={"installed_net_volume","installed_gross_volume","installed_net_side_area","installed_gross_side_area",
        "installed_net_footprint_area","installed_gross_footprint_area","installed_total_surface_area"};
    static const char *bases[]={"Exact filled-solid net volume after each explicit IfcRelVoidsElement source opening is subtracted once",
        "Exact filled-solid gross volume before source openings; not a bounding-box estimate",
        "Union of one-sided element-local X/Z projections after openings; not all exterior faces",
        "Union of one-sided element-local X/Z projections before openings; not all exterior faces",
        "Union of element-local X/Y footprints after openings; distinct from side and all-face area",
        "Union of element-local X/Y footprints before openings; distinct from side and all-face area",
        "All exterior boundary faces of the net filled-solid union, including opening reveals; internal coincident faces counted zero"};
    const char *values[]={shape->net_volume,shape->gross_volume,shape->net_side_area,shape->gross_side_area,
        shape->net_footprint_area,shape->gross_footprint_area,shape->total_surface_area};
    BcStatus st=BC_OK;size_t count=shape->usable?7:1;
    for(size_t i=0;st==BC_OK && i<count;i++) {
        char id[37],role[128];(void)snprintf(role,sizeof(role),"%s:%zu",kinds[i],entry->id);
        st=quantitative_observation(p,entry,element,kinds[i],meanings[i],shape->usable?values[i]:NULL,i<2?"volume":"area",i<2?"m3":"m2",
            i==1 || i==3 || i==5?"gross":"net","geometry",bases[i],role,0,id);
    }
    if(st==BC_OK && !shape->usable)st=issue(p,shape->reason[0]?shape->reason:"IFC_QUANTITATIVE_GEOMETRY_UNRESOLVED",
        "The source is outside the validated filled-solid profile. Geometric candidates contain no invented numeric amount; independent valid QTO values remain available.");
    return st;
}
static const char *quantitative_kind(yyjson_val *q) {
    if(equal(q,"method","geometry")) {
        const char *source=text(q,"source_path"),*marker=strchr(source,'/');
        static const char *kinds[]={"geometry_net_volume","geometry_gross_volume","geometry_net_side_area","geometry_gross_side_area","geometry_net_footprint_area","geometry_gross_footprint_area","geometry_total_surface_area"};
        for(size_t i=0;marker && i<7;i++)if(!strncmp(marker+1,kinds[i],strlen(kinds[i])) && marker[1+strlen(kinds[i])]=='/')return kinds[i];
    }
    const char *meaning=text(q,"quantity_semantics");
    if(!strcmp(meaning,"installed_net_volume"))return "source_qto_net_volume";
    if(!strcmp(meaning,"installed_gross_volume"))return "source_qto_gross_volume";
    if(!strcmp(meaning,"installed_net_area") || !strcmp(meaning,"installed_net_side_area") || !strcmp(meaning,"installed_net_footprint_area"))return "source_qto_net_area";
    if(!strcmp(meaning,"installed_gross_area") || !strcmp(meaning,"installed_gross_side_area") || !strcmp(meaning,"installed_gross_footprint_area"))return "source_qto_gross_area";
    if(!strcmp(meaning,"installed_net_mass"))return "source_qto_net_mass";
    if(!strcmp(meaning,"installed_gross_mass"))return "source_qto_gross_mass";
    return NULL;
}
static bool quantitative_push_id(uint32_t ids[2048],size_t *count,uint32_t id) {
    if(!id)return true;
    for(size_t i=0;i<*count;i++)if(ids[i]==id)return true;
    if(*count==2048)return false;
    ids[(*count)++]=id;return true;
}
static bool quantitative_source_closure(Projection *p,uint32_t ids[2048],size_t *count) {
    BiIfcGeometry *step=iq_geometry_step(p->geometry);
    for(size_t i=0;i<*count;i++) {
        BcStringView raw=bi_ifc_geometry_record_source(step,ids[i]);bool quoted_value=false,comment=false;
        for(size_t at=0;at<raw.len;at++) {
            if(comment){if(raw.data[at]=='*' && at+1<raw.len && raw.data[at+1]=='/'){comment=false;at++;}continue;}
            if(!quoted_value && raw.data[at]=='/' && at+1<raw.len && raw.data[at+1]=='*'){comment=true;at++;continue;}
            if(raw.data[at]=='\''){if(quoted_value && at+1<raw.len && raw.data[at+1]=='\''){at++;continue;}quoted_value=!quoted_value;continue;}
            if(quoted_value)continue;
            if(raw.data[at]=='#'){size_t start=at++;while(at<raw.len && raw.data[at]>='0' && raw.data[at]<='9')at++;if(!quantitative_push_id(ids,count,(uint32_t)reference((DpStepView){raw.data+start,at-start})))return false;if(at)at--;}
        }
    }
    return true;
}
typedef struct {uint32_t material,relation,type_relation,type_material_relation,occurrence_relation,type_id;bool ambiguous;} QuantitativeMaterial;
static BcStringView quantitative_arg(Projection *p,uint32_t id,size_t index) {return bi_ifc_geometry_record_argument(iq_geometry_step(p->geometry),id,index);}
static uint32_t quantitative_ref(Projection *p,uint32_t id,size_t index) {BcStringView v=quantitative_arg(p,id,index);return (uint32_t)reference((DpStepView){v.data,v.len});}
static bool quantitative_type(Projection *p,uint32_t id,const char *type_name) {BcStringView v=bi_ifc_geometry_record_type(iq_geometry_step(p->geometry),id);return literal((DpStepView){v.data,v.len},type_name);}
static bool quantitative_has(Projection *p,uint32_t id,size_t field,uint32_t member) {
    BcStringView raw=quantitative_arg(p,id,field);DpStepView v={raw.data,raw.len};size_t at=0,found=0;
    while(list_next(v,&at,&found))if(found==member)return true;
    return false;
}
static QuantitativeMaterial quantitative_material(Projection *p,uint32_t owner) {
    QuantitativeMaterial out={0};size_t count=bi_ifc_geometry_record_count(iq_geometry_step(p->geometry));
    for(size_t i=0;i<count;i++) {
        uint32_t id=bi_ifc_geometry_record_id(iq_geometry_step(p->geometry),i);
        if(quantitative_type(p,id,"IFCRELDEFINESBYTYPE") && quantitative_has(p,id,4,owner)) {
            if(out.type_relation)out.ambiguous=true;
            out.type_relation=id;out.type_id=quantitative_ref(p,id,5);
        }
    }
    for(size_t i=0;i<count;i++) {
        uint32_t id=bi_ifc_geometry_record_id(iq_geometry_step(p->geometry),i);if(!quantitative_type(p,id,"IFCRELASSOCIATESMATERIAL"))continue;
        if(quantitative_has(p,id,4,owner)){if(out.occurrence_relation)out.ambiguous=true;out.occurrence_relation=id;}
        if(out.type_id && quantitative_has(p,id,4,out.type_id)){if(out.type_material_relation)out.ambiguous=true;out.type_material_relation=id;}
    }
    out.relation=out.occurrence_relation?out.occurrence_relation:out.type_material_relation;
    out.material=quantitative_ref(p,out.relation,5);return out;
}
static BcStatus quantitative_physical_scope(Projection *p,Entry *entry,char out[37]) {
    const char *guid=text(entry->row,"global_id");char name[256];
    int n=snprintf(name,sizeof(name),"ifc-element:%s:%zu:%s",*guid?guid:p->source->artifact.sha256,*guid?0:entry->id,*guid?"":p->source->artifact.sha256);
    return n<0 || (size_t)n>=sizeof(name)?bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_IDENTITY_LIMIT"):bi_uuid(p->model_revision_id,name,out,p->error);
}
static BcStatus quantitative_assembly_path(Projection *p,Entry *entry,yyjson_mut_val *use) {
    uint32_t seen[64]={(uint32_t)entry->id},owner=(uint32_t)entry->id;size_t depth=1;
    char parent_scopes[64][37];
    yyjson_mut_val *path=yyjson_mut_obj_get(use,"assembly_path");
    while(owner) {
        uint32_t parent=0;size_t count=bi_ifc_geometry_record_count(iq_geometry_step(p->geometry));
        for(size_t i=0;i<count;i++) {
            uint32_t relation=bi_ifc_geometry_record_id(iq_geometry_step(p->geometry),i);
            if(!quantitative_type(p,relation,"IFCRELAGGREGATES") && !quantitative_type(p,relation,"IFCRELNESTS"))continue;
            if(!quantitative_has(p,relation,5,owner))continue;
            uint32_t candidate=quantitative_ref(p,relation,4);Entry *record=find(p,candidate);
            if(!record || !equal(record->row,"kind","ifc_element"))continue;
            if(parent && parent!=candidate)return bi_issue(p->doc,p->issues,"IFC_ASSEMBLY_PARENT_AMBIGUOUS","blocking","/files",
                "A physical element belongs to several aggregate parents; no unique whole-versus-parts ownership can be inferred.","Resolve the exact source ownership before activating the model.",p->error);
            parent=candidate;
        }
        if(!parent)break;
        for(size_t i=0;i<depth;i++)if(seen[i]==parent)return bi_issue(p->doc,p->issues,"IFC_ASSEMBLY_OWNERSHIP_CYCLE","blocking","/files",
            "Cyclic assembly ancestry cannot define exclusive physical ownership.","Repair the source assembly graph.",p->error);
        if(depth==64)return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_ASSEMBLY_DEPTH_LIMIT");
        char physical[37];BcStatus st=quantitative_physical_scope(p,find(p,parent),physical);
        if(st!=BC_OK)return st;
        memcpy(parent_scopes[depth-1],physical,37);
        seen[depth++]=parent;owner=parent;
    }
    for(size_t i=depth-1;i>0;i--)if(!yyjson_mut_arr_add_strcpy(p->doc,path,parent_scopes[i-1]))return bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    return BC_OK;
}
static BcStatus quantitative_proof(Projection *p,Entry *entry,yyjson_val *element,yyjson_val *mu,yyjson_val *q,
    const IqShape *shape,const char *kind,const char *basis,yyjson_mut_val *component,uint32_t extra_source_id) {
    uint32_t ids[2048]={(uint32_t)entry->id};size_t count=1;BiIfcGeometry *step=iq_geometry_step(p->geometry);
    for(size_t i=0;i<p->count;i++)if(equal(p->entries[i].row,"ifc_class","IfcProject"))if(!quantitative_push_id(ids,&count,(uint32_t)p->entries[i].id))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    if(!quantitative_push_id(ids,&count,extra_source_id))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    QuantitativeMaterial material=quantitative_material(p,(uint32_t)entry->id);
    if(!quantitative_push_id(ids,&count,material.occurrence_relation) || !quantitative_push_id(ids,&count,material.type_relation) ||
       !quantitative_push_id(ids,&count,material.type_material_relation))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    for(size_t i=0;i<shape->opening_count;i++)if(!quantitative_push_id(ids,&count,shape->opening_ids[i]))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    if(!quantitative_source_closure(p,ids,&count))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    /* IFC inverse relationships are not reachable from a product's STEP
     * arguments. Preserve the relation that makes each cutter an opening,
     * including cutters of declared aggregate children. Map conversion also
     * lives on an inverse context relationship. */
    size_t records=bi_ifc_geometry_record_count(step);
    for(size_t i=0;i<records;i++) {
        uint32_t relationship=bi_ifc_geometry_record_id(step,i);
        bool include=quantitative_type(p,relationship,"IFCMAPCONVERSION");
        if(quantitative_type(p,relationship,"IFCRELVOIDSELEMENT")) {
            uint32_t owner=quantitative_ref(p,relationship,4);
            for(size_t j=0;j<count;j++)if(ids[j]==owner){include=true;break;}
        }
        if(quantitative_type(p,relationship,"IFCRELDEFINESBYPROPERTIES") && quantitative_has(p,relationship,4,(uint32_t)entry->id))include=true;
        if(include && !quantitative_push_id(ids,&count,relationship))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    }
    if(!quantitative_source_closure(p,ids,&count))return bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_QUANTITATIVE_SOURCE_INPUT_LIMIT");
    yyjson_mut_val *v=yyjson_mut_obj(p->doc),*source_ids=yyjson_mut_arr(p->doc),*inputs=yyjson_mut_arr(p->doc),*evidence=yyjson_mut_arr(p->doc),*openings=yyjson_mut_arr(p->doc),*artifact=yyjson_mut_obj(p->doc);
    yyjson_mut_val *binding=yyjson_mut_obj(p->doc);bool effective=!material.ambiguous && material.relation && material.material;
    Entry *effective_definition=effective?find(p,material.material):NULL;const char *definition_name=effective_definition?text(effective_definition->row,"name"):"";
    bool binding_ok=binding && bi_string(p->doc,binding,"origin",material.ambiguous?"ambiguous":!effective?"unassigned":material.occurrence_relation?"occurrence":"type") &&
        (effective?yyjson_mut_obj_add_uint(p->doc,binding,"selected_relationship_step_id",material.relation):yyjson_mut_obj_add_null(p->doc,binding,"selected_relationship_step_id")) &&
        (effective?yyjson_mut_obj_add_uint(p->doc,binding,"selected_material_definition_step_id",material.material):yyjson_mut_obj_add_null(p->doc,binding,"selected_material_definition_step_id")) &&
        (material.type_relation?yyjson_mut_obj_add_uint(p->doc,binding,"type_assignment_step_id",material.type_relation):yyjson_mut_obj_add_null(p->doc,binding,"type_assignment_step_id")) &&
        (material.type_material_relation?yyjson_mut_obj_add_uint(p->doc,binding,"type_material_relationship_step_id",material.type_material_relation):yyjson_mut_obj_add_null(p->doc,binding,"type_material_relationship_step_id")) &&
        (*definition_name?bi_string(p->doc,binding,"definition_name",definition_name):yyjson_mut_obj_add_null(p->doc,binding,"definition_name"));
    char derivation[6000];
    int described=snprintf(derivation,sizeof(derivation),"%s. Source material association: %s #%u; type material relation #%u and type assignment #%u remain preserved. No product mapping or fraction basis is inferred.",
        text(q,"measurement_basis"),material.ambiguous?"ambiguous":material.occurrence_relation?"occurrence overrides type":material.relation?"type fallback":"not assigned",material.relation,material.type_material_relation,material.type_relation);
    bool ok=common(p,v,text(q,"id")) && source_ids && inputs && evidence && openings && artifact && binding_ok && described>0 && (size_t)described<sizeof(derivation) &&
        bi_string(p->doc,v,"project_id",text(p->support,"project_id")) && bi_string(p->doc,v,"import_id",p->metadata->import_id) &&
        bi_copy(p->doc,v,"quantity",q) && yyjson_mut_obj_add_val(p->doc,v,"material_use_revision",quantitative_pin(p,mu)) &&
        yyjson_mut_obj_add_val(p->doc,v,"element_revision",quantitative_pin(p,element)) && bi_copy(p->doc,v,"model_revision",get(element,"model_revision")) &&
        bi_string(p->doc,artifact,"id",p->source->artifact_id) && bi_string(p->doc,artifact,"content_hash",p->source->artifact.sha256) && yyjson_mut_obj_add_val(p->doc,v,"source_artifact",artifact) &&
        bi_string(p->doc,v,"basis",basis) && bi_string(p->doc,v,"measurement_kind",kind) && bi_string(p->doc,v,"derivation",derivation) &&
        bi_copy(p->doc,v,"geometry_quality",get(q,"geometry_quality")) && yyjson_mut_obj_add_val(p->doc,v,"issues",yyjson_mut_arr(p->doc)) &&
        yyjson_mut_obj_add_val(p->doc,v,"component",component?component:yyjson_mut_null(p->doc)) && yyjson_mut_obj_add_val(p->doc,v,"material_binding",binding);
    for(size_t i=0;ok && i<count;i++) {
        BcStringView raw=bi_ifc_geometry_record_source(step,ids[i]),type_name=bi_ifc_geometry_record_type(step,ids[i]);yyjson_mut_val *input=yyjson_mut_obj(p->doc);
        if(!raw.data || !raw.len || raw.len>65536 || !type_name.data){ok=false;break;}
        ok=input && yyjson_mut_arr_add_uint(p->doc,source_ids,ids[i]) && yyjson_mut_obj_add_uint(p->doc,input,"step_id",ids[i]) &&
            yyjson_mut_obj_add_strncpy(p->doc,input,"ifc_class",type_name.data,type_name.len) && bi_string(p->doc,input,"attribute","exact STEP record") &&
            yyjson_mut_obj_add_strncpy(p->doc,input,"lexical_value",raw.data,raw.len) && yyjson_mut_arr_append(inputs,input);
    }
    yyjson_arr_iter refs=yyjson_arr_iter_with(get(q,"evidence_ids"));yyjson_val *id;BcStatus st=BC_OK;
    while(ok && (id=yyjson_arr_iter_next(&refs))) {
        BcJson ev={0};st=quantitative_freeze(p,quantitative_find(p,"evidence",yyjson_get_str(id)),&ev);
        if(st==BC_OK)ok=yyjson_mut_arr_append(evidence,quantitative_pin(p,yyjson_doc_get_root(ev.doc)));
        bc_json_free(&ev);if(st!=BC_OK)break;
    }
    for(size_t i=0;ok && i<shape->opening_count;i++)ok=yyjson_mut_arr_add_uint(p->doc,openings,shape->opening_ids[i]);
    yyjson_mut_val *settings=!strcmp(basis,"source_qto")?yyjson_mut_null(p->doc):yyjson_mut_obj(p->doc);
    if(strcmp(basis,"source_qto"))ok=ok && settings && bi_string(p->doc,settings,"algorithm_revision",quantitative_algorithm) && bi_copy(p->doc,settings,"source_schema",get(p->extraction,"schema")) &&
        yyjson_mut_obj_add_true(p->doc,settings,"opening_subtractions") && bi_string(p->doc,settings,"coordinate_mode",iq_geometry_coordinate_mode(p->geometry)) &&
        bi_string(p->doc,settings,"georeference_state",iq_geometry_georeference_state(p->geometry)) && bi_string(p->doc,settings,"absolute_length_tolerance_m","0") && bi_string(p->doc,settings,"relative_quantity_tolerance","0");
    ok=ok && settings && yyjson_mut_obj_add_val(p->doc,v,"source_step_ids",source_ids) && yyjson_mut_obj_add_val(p->doc,v,"source_inputs",inputs) &&
        yyjson_mut_obj_add_val(p->doc,v,"evidence_revisions",evidence) && yyjson_mut_obj_add_val(p->doc,v,"opening_step_ids",openings) && yyjson_mut_obj_add_val(p->doc,v,"geometry_settings",settings);
    BcJson proof={0};if(st==BC_OK)st=ok?bi_seal(p->allocator,p->doc,v,"content_hash","record",&proof,p->error):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)st=bc_schema_validate_ex(p->schemas,"ifc_rt","QuantityDerivationProof",yyjson_doc_get_root(proof.doc),BC_CALCULATION_PRIVATE_SCHEMA_STEPS,p->error);
    if(st==BC_OK && !yyjson_mut_arr_append(yyjson_mut_obj_get(p->records,"ifc_quantity_derivations"),yyjson_val_mut_copy(p->doc,yyjson_doc_get_root(proof.doc))))st=bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    bc_json_free(&proof);return st;
}
static BcStatus quantitative_proofs(Projection *p,Entry *entry,const char *element_id,const IqShape *shape,size_t start,size_t count) {
    char use_id[37];BcStatus st=identifier(p,"material-use",entry->id,use_id);BcJson element={0},use={0};
    yyjson_mut_val *mu=quantitative_find(p,"material_uses",use_id);
    if(st==BC_OK && !mu)return BC_OK;
    if(st==BC_OK)st=quantitative_freeze(p,mu,&use);
    if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"element_revisions",element_id),&element);
    yyjson_mut_val *quantities=yyjson_mut_obj_get(p->records,"quantities");
    for(size_t i=0;st==BC_OK && i<count;i++) {
        BcJson q={0};st=quantitative_freeze(p,yyjson_mut_arr_get(quantities,start+i),&q);yyjson_val *value=yyjson_doc_get_root(q.doc);
        const char *kind=quantitative_kind(value);uint32_t source_id=0;
        if(equal(value,"method","ifc_qto")){const char *path=text(value,"source_path"),*at=strstr(path,"ifc-step:#");if(at){at+=10;size_t n=0;while(at[n]>='0' && at[n]<='9')n++;source_id=(uint32_t)reference((DpStepView){at-1,n+1});}}
        if(st==BC_OK && kind)st=quantitative_proof(p,entry,yyjson_doc_get_root(element.doc),yyjson_doc_get_root(use.doc),value,shape,kind,equal(value,"method","ifc_qto")?"source_qto":"geometry",NULL,source_id);
        bc_json_free(&q);
    }
    bc_json_free(&element);bc_json_free(&use);return st;
}
static BcStatus quantitative_math(Projection *p,BcDecimalOperation operation,const char *a,const char *b,char out[BI_IFC_COORDINATE_BYTES]) {
    BcString value={0};uint32_t flags=0;BcStatus st=bc_decimal_calculate(p->allocator,operation,BC_DECIMAL_STRICT_V1,(BcStringView){a,strlen(a)},(BcStringView){b,strlen(b)},&value,&flags,p->error);
    if(st==BC_OK && (flags || value.len>=BI_IFC_COORDINATE_BYTES))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_QUANTITATIVE_EXACT_PRECISION");
    if(st==BC_OK)memcpy(out,value.data,value.len+1);
    bc_string_free(&value);return st;
}
static int quantitative_compare(const char *a,const char *b) {int result=0;(void)bc_decimal_compare_numbers((BcStringView){a,strlen(a)},(BcStringView){b,strlen(b)},&result,NULL);return result;}
static const char *quantitative_material_name(Projection *p,uint32_t id,char fallback[100]) {
    Entry *material=find(p,id);const char *name=material?text(material->row,"name"):"";
    if(*name)return name;
    (void)snprintf(fallback,100,"Unnamed source material #%u",id);return fallback;
}
static BcStatus quantitative_component(Projection *p,const QuantitativeMaterial *material,const char *role,
    uint32_t source_id,uint32_t material_id,const char *parent_scope,const char *coverage,BcStringView source_fraction,yyjson_mut_val **out) {
    *out=NULL;
    yyjson_mut_val *v=yyjson_mut_obj(p->doc);char fallback[100];
    bool ok=v && bi_string(p->doc,v,"role",role) && yyjson_mut_obj_add_uint(p->doc,v,"source_step_id",source_id) &&
        (material_id?yyjson_mut_obj_add_uint(p->doc,v,"material_step_id",material_id):yyjson_mut_obj_add_null(p->doc,v,"material_step_id")) &&
        bi_string(p->doc,v,"material_name",quantitative_material_name(p,material_id,fallback)) &&
        bi_string(p->doc,v,"association_origin",material->occurrence_relation?"occurrence":"type") &&
        yyjson_mut_obj_add_uint(p->doc,v,"relationship_step_id",material->relation) &&
        (material->occurrence_relation && material->type_material_relation?yyjson_mut_obj_add_uint(p->doc,v,"overridden_relationship_step_id",material->type_material_relation):yyjson_mut_obj_add_null(p->doc,v,"overridden_relationship_step_id")) &&
        bi_string(p->doc,v,"parent_physical_scope_id",parent_scope) && bi_string(p->doc,v,"coverage",coverage) &&
        bi_string(p->doc,v,"source_fraction_basis","unknown");
    BcString fraction={0};BcStatus st=BC_OK;
    if(source_fraction.data && source_fraction.len && !eq(source_fraction,"$")) {
        st=bc_decimal_normalize_number(p->allocator,source_fraction,&fraction,p->error);
        if(st==BC_OK && (quantitative_compare(fraction.data,"0")<0 || quantitative_compare(fraction.data,"1")>0))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SOURCE_FRACTION_INVALID");
    }
    if(st==BC_OK)ok=ok && (fraction.data?bi_string(p->doc,v,"source_fraction",fraction.data):yyjson_mut_obj_add_null(p->doc,v,"source_fraction"));
    bc_string_free(&fraction);
    if(st==BC_OK && !ok)st=bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(st==BC_OK)*out=v;
    return st;
}
static BcStatus quantitative_component_records(Projection *p,Entry *entry,yyjson_val *element,yyjson_val *whole,
    const IqShape *shape,const QuantitativeMaterial *material,const char *role,const char *kind,uint32_t source_id,
    uint32_t material_id,uint32_t proof_source_id,const char *amount,const char *basis,BcStringView source_fraction) {
    char key[128],quantity_id[37],use_id[37],physical[37];(void)snprintf(key,sizeof(key),"%s-quantity:%zu",role,entry->id);
    BcStatus st=quantitative_observation(p,entry,text(element,"id"),kind,kind,amount,"volume","m3","net","assembly_derivation",basis,key,source_id,quantity_id);
    (void)snprintf(key,sizeof(key),"%s-material-use:%zu",role,entry->id);
    if(st==BC_OK)st=identifier(p,key,source_id,use_id);
    if(st==BC_OK)st=bi_uuid(p->model_revision_id,use_id,physical,p->error);
    yyjson_mut_val *mu=yyjson_mut_obj(p->doc),*path=yyjson_val_mut_copy(p->doc,get(whole,"assembly_path"));
    bool ok=common(p,mu,use_id) && path && yyjson_mut_arr_add_strcpy(p->doc,path,text(whole,"physical_scope_id")) &&
        bi_string(p->doc,mu,"element_revision_id",text(element,"id")) && bi_string(p->doc,mu,"physical_scope_id",physical) &&
        yyjson_mut_obj_add_val(p->doc,mu,"assembly_path",path) && bi_string(p->doc,mu,"quantity_observation_id",quantity_id) &&
        bi_copy(p->doc,mu,"application_requirements_revision_id",get(whole,"application_requirements_revision_id")) && bi_string(p->doc,mu,"inclusion","unresolved");
    if(st==BC_OK)st=ok?seal(p,"material_uses","MaterialUseRevision",mu):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcJson use={0},quantity={0};
    if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"material_uses",use_id),&use);
    if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"quantities",quantity_id),&quantity);
    yyjson_mut_val *component=NULL;
    if(st==BC_OK)st=quantitative_component(p,material,role,source_id,material_id,text(whole,"physical_scope_id"),!strcmp(role,"layer")?"complete_layer_partition":"disjoint_filled_solid_partition",source_fraction,&component);
    if(st==BC_OK)st=quantitative_proof(p,entry,element,yyjson_doc_get_root(use.doc),yyjson_doc_get_root(quantity.doc),shape,kind,role,component,proof_source_id);
    bc_json_free(&use);bc_json_free(&quantity);return st;
}
static BcStatus quantitative_layer_reference(Projection *p,Entry *entry,size_t axis,char out[BI_IFC_COORDINATE_BYTES]) {
    memcpy(out,"0",2);
    if(axis==2 && (!strcmp(text(entry->row,"ifc_class"),"IfcSlab") || !strcmp(text(entry->row,"ifc_class"),"IfcSlabStandardCase")))return BC_OK;
    if(axis!=1 || (strcmp(text(entry->row,"ifc_class"),"IfcWall") && strcmp(text(entry->row,"ifc_class"),"IfcWallStandardCase")))return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_ELEMENT_AXIS_PROFILE_UNSUPPORTED");
    uint32_t shape=quantitative_ref(p,(uint32_t)entry->id,6);BcStringView reps=quantitative_arg(p,shape,2);size_t at=0,id=0;uint32_t line=0;
    while(list_next((DpStepView){reps.data,reps.len},&at,&id))if(eq(quantitative_arg(p,(uint32_t)id,1),"'Axis'")) {
        if(line)return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_AMBIGUOUS");
        BcStringView values=quantitative_arg(p,(uint32_t)id,3);size_t pos=0,item=0;
        if(!list_next((DpStepView){values.data,values.len},&pos,&item) || list_next((DpStepView){values.data,values.len},&pos,&id))return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_ITEMS");
        line=(uint32_t)item;
    }
    if(!quantitative_type(p,line,"IFCPOLYLINE"))return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_REQUIRED");
    BcStringView points=quantitative_arg(p,line,0);at=0;size_t count=0;char first_x[BI_IFC_COORDINATE_BYTES],first_z[BI_IFC_COORDINATE_BYTES];bool nonzero_x=false;
    while(list_next((DpStepView){points.data,points.len},&at,&id)) {
        if(!quantitative_type(p,(uint32_t)id,"IFCCARTESIANPOINT"))return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_POINT");
        BcStringView tuple_value=quantitative_arg(p,(uint32_t)id,0);size_t start=1,dimensions=0;char point[3][BI_IFC_COORDINATE_BYTES]={{0}};
        memcpy(point[2],"0",2);
        if(tuple_value.len<3 || tuple_value.data[0]!='(' || tuple_value.data[tuple_value.len-1]!=')')return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_POINT");
        for(size_t end=1;end<tuple_value.len;end++)if(tuple_value.data[end]==',' || tuple_value.data[end]==')') {
            if(dimensions==3 || end==start)return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_POINT");
            BcStatus st=iq_geometry_scale_length(p->geometry,(BcStringView){tuple_value.data+start,end-start},point[dimensions++],p->error);
            if(st!=BC_OK)return st;
            start=end+1;
        }
        if(dimensions<2)return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_POINT");
        if(count && (strcmp(out,point[1]) || strcmp(first_z,point[2])))return bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_NOT_LOCAL_X");
        if(!count){memcpy(first_x,point[0],strlen(point[0])+1);memcpy(first_z,point[2],strlen(point[2])+1);}
        else if(strcmp(first_x,point[0]))nonzero_x=true;
        memcpy(out,point[1],strlen(point[1])+1);count++;
    }
    return count>=2 && nonzero_x?BC_OK:bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_REFERENCE_AXIS_REQUIRED");
}
static BcStatus quantitative_layers(Projection *p,Entry *entry,yyjson_val *element,yyjson_val *whole,const IqShape *shape,const QuantitativeMaterial *material) {
    if(!shape->usable || shape->gross_count!=1)return issue(p,"IFC_LAYER_GEOMETRY_UNRESOLVED","Layer allocation requires one validated filled constant-thickness solid and an exact layer placement; no whole volume is repeated per material.");
    uint32_t usage=material->material,set=quantitative_ref(p,usage,0);BcStringView direction=quantitative_arg(p,usage,1),sense=quantitative_arg(p,usage,2);
    size_t axis=eq(direction,".AXIS1.")?0:eq(direction,".AXIS2.")?1:eq(direction,".AXIS3.")?2:3;bool positive=eq(sense,".POSITIVE.");
    if(axis==3 || (!positive && !eq(sense,".NEGATIVE.")) || !quantitative_type(p,set,"IFCMATERIALLAYERSET"))return issue(p,"IFC_LAYER_SOURCE_SEMANTICS_UNRESOLVED","Layer set, axis and direction must be explicit and supported.");
    IqBox *gross=bc_alloc(p->allocator,sizeof(IqBox)*IQ_SOLIDS),*net=bc_alloc(p->allocator,sizeof(IqBox)*IQ_SOLIDS);if(!gross || !net){bc_free(p->allocator,gross);bc_free(p->allocator,net);return bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    size_t gross_count=0,net_count=0;BcStatus st=iq_geometry_local_boxes(p->geometry,shape,false,gross,&gross_count,p->error);
    if(st==BC_OK)st=iq_geometry_local_boxes(p->geometry,shape,true,net,&net_count,p->error);
    char start[BI_IFC_COORDINATE_BYTES],origin[BI_IFC_COORDINATE_BYTES];
    if(st==BC_OK)st=quantitative_layer_reference(p,entry,axis,origin);
    if(st==BC_OK)st=iq_geometry_scale_length(p->geometry,quantitative_arg(p,usage,3),start,p->error);
    if(st==BC_OK)st=quantitative_math(p,BC_DECIMAL_ADD,start,origin,start);
    if(st==BC_OK && strcmp(start,positive?gross[0].minimum[axis]:gross[0].maximum[axis]))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_OFFSET_DOES_NOT_MATCH_FILLED_BODY");
    uint32_t layers[128],material_ids[128];char thicknesses[128][BI_IFC_COORDINATE_BYTES],amounts[128][BI_IFC_COORDINATE_BYTES];size_t count=0,at=0,id=0;BcStringView values=quantitative_arg(p,set,0);
    while(st==BC_OK && list_next((DpStepView){values.data,values.len},&at,&id)) {
        if(count==128 || !quantitative_type(p,(uint32_t)id,"IFCMATERIALLAYER") || !eq(quantitative_arg(p,(uint32_t)id,2),".F.")){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_FILLED_MATERIAL_OR_VENTILATION_UNRESOLVED");break;}
        uint32_t mat=quantitative_ref(p,(uint32_t)id,0);if(!quantitative_type(p,mat,"IFCMATERIAL")){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_MATERIAL_MISSING");break;}
        layers[count]=(uint32_t)id;material_ids[count]=mat;st=iq_geometry_scale_length(p->geometry,quantitative_arg(p,(uint32_t)id,1),thicknesses[count],p->error);
        if(st==BC_OK && quantitative_compare(thicknesses[count],"0")<=0)st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_POSITIVE_THICKNESS_REQUIRED");
        count++;
    }
    if(st==BC_OK && !count)st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_SET_EMPTY");
    char total[BI_IFC_COORDINATE_BYTES],width[BI_IFC_COORDINATE_BYTES];memcpy(total,"0",2);
    for(size_t i=0;st==BC_OK && i<count;i++)st=quantitative_math(p,BC_DECIMAL_ADD,total,thicknesses[i],total);
    if(st==BC_OK)st=quantitative_math(p,BC_DECIMAL_SUBTRACT,gross[0].maximum[axis],gross[0].minimum[axis],width);
    if(st==BC_OK && strcmp(total,width))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_THICKNESS_DOES_NOT_COVER_FILLED_BODY");
    for(size_t i=0;st==BC_OK && i<count;i++) {
        IqBox slice=gross[0];char end[BI_IFC_COORDINATE_BYTES];st=quantitative_math(p,positive?BC_DECIMAL_ADD:BC_DECIMAL_SUBTRACT,start,thicknesses[i],end);
        if(st==BC_OK){memcpy(slice.minimum[axis],positive?start:end,strlen(positive?start:end)+1);memcpy(slice.maximum[axis],positive?end:start,strlen(positive?end:start)+1);memcpy(amounts[i],"0",2);}
        for(size_t j=0;st==BC_OK && j<net_count;j++){IqBox overlap;bool found=false;st=iq_geometry_intersection(p->allocator,&slice,net+j,&overlap,&found,p->error);if(st==BC_OK && found){char volume[BI_IFC_COORDINATE_BYTES];st=iq_geometry_box_volume(p->allocator,&overlap,volume,p->error);if(st==BC_OK)st=quantitative_math(p,BC_DECIMAL_ADD,amounts[i],volume,amounts[i]);}}
        if(st==BC_OK)memcpy(start,end,strlen(end)+1);
    }
    memcpy(total,"0",2);for(size_t i=0;st==BC_OK && i<count;i++)st=quantitative_math(p,BC_DECIMAL_ADD,total,amounts[i],total);
    if(st==BC_OK && strcmp(total,shape->net_volume))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_LAYER_NET_VOLUME_NOT_CONSERVED");
    if(st!=BC_OK && st!=BC_OUT_OF_MEMORY && st!=BC_RESOURCE_LIMIT){char code[128];(void)snprintf(code,sizeof(code),"%s",p->error->code);*p->error=(BcError){0};st=issue(p,code,"Layer geometry, thickness, source axis/offset or physical coverage is unresolved. No layer quantities or approval were invented.");count=0;}
    for(size_t i=0;st==BC_OK && i<count;i++) {
        char basis[1600];int n=snprintf(basis,sizeof(basis),"Exact layer #%u; IfcMaterialLayerSetUsage #%u axis %zu %s; thickness %s m. Intersect this one disjoint filled layer with the host net solid after each source opening was subtracted once. Absolute volume %s m3; layer sum equals host net %s m3. No density or source fraction is assumed.",layers[i],usage,axis+1,positive?"positive":"negative",thicknesses[i],amounts[i],shape->net_volume);
        if(n<0 || (size_t)n>=sizeof(basis)){st=bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_LAYER_DERIVATION_LIMIT");break;}
        st=quantitative_component_records(p,entry,element,whole,shape,material,"layer","layer_net_volume",layers[i],material_ids[i],usage,amounts[i],basis,(BcStringView){0});
    }
    bc_free(p->allocator,gross);bc_free(p->allocator,net);return st;
}
static BcStatus quantitative_constituents(Projection *p,Entry *entry,yyjson_val *element,yyjson_val *whole,const IqShape *shape,const QuantitativeMaterial *material) {
    if(!shape->usable)return issue(p,"IFC_CONSTITUENT_GEOMETRY_UNRESOLVED","Constituent quantities require an actual filled shape partition; an unqualified source Fraction is not a volume or mass basis.");
    uint32_t set=material->material,parts[128],material_ids[128],aspects[128];char amounts[128][BI_IFC_COORDINATE_BYTES];
    bool covered[IQ_SOLIDS]={0};size_t count=0,at=0,id=0;BcStatus st=BC_OK;BcStringView members=quantitative_arg(p,set,2);
    uint32_t product_shape=quantitative_ref(p,(uint32_t)entry->id,6);
    while(st==BC_OK && list_next((DpStepView){members.data,members.len},&at,&id)) {
        uint32_t part=(uint32_t)id;if(count==128 || !quantitative_type(p,part,"IFCMATERIALCONSTITUENT")){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SET_LIMIT_OR_TYPE");break;}
        BcStringView name=quantitative_arg(p,part,0);uint32_t material_id=quantitative_ref(p,part,2),aspect=0;
        if(!name.data || name.len<3 || name.data[0]!='\'' || !quantitative_type(p,material_id,"IFCMATERIAL")){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_NAME_OR_MATERIAL_MISSING");break;}
        size_t records=bi_ifc_geometry_record_count(iq_geometry_step(p->geometry));
        for(size_t i=0;st==BC_OK && i<records;i++) {
            uint32_t candidate=bi_ifc_geometry_record_id(iq_geometry_step(p->geometry),i);
            if(!quantitative_type(p,candidate,"IFCSHAPEASPECT") || quantitative_ref(p,candidate,4)!=product_shape)continue;
            BcStringView keyword=quantitative_arg(p,candidate,1);
            if(keyword.len!=name.len || memcmp(keyword.data,name.data,name.len))continue;
            if(aspect){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SHAPE_ASPECT_AMBIGUOUS");break;}aspect=candidate;
        }
        if(st==BC_OK && !aspect){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_FRACTION_BASIS_OR_SHAPE_MISSING");break;}
        bool selected[IQ_SOLIDS]={0};BcStringView representations=quantitative_arg(p,aspect,0);size_t rep_at=0,rep_id=0,items_count=0;
        while(st==BC_OK && list_next((DpStepView){representations.data,representations.len},&rep_at,&rep_id)) {
            if(!quantitative_type(p,(uint32_t)rep_id,"IFCSHAPEREPRESENTATION")){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SHAPE_REPRESENTATION");break;}
            BcStringView items=quantitative_arg(p,(uint32_t)rep_id,3);size_t item_at=0,item=0;
            while(st==BC_OK && list_next((DpStepView){items.data,items.len},&item_at,&item)) {
                size_t owner=shape->gross_count;for(size_t i=0;i<shape->gross_count;i++)if(shape->gross[i].item_id==(uint32_t)item)owner=i;
                if(owner==shape->gross_count || selected[owner] || covered[owner]){st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SOURCE_SHAPE_NOT_DISJOINT_OWNED");break;}
                selected[owner]=true;covered[owner]=true;items_count++;
            }
        }
        if(st==BC_OK && !items_count)st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SHAPE_EMPTY");
        memcpy(amounts[count],"0",2);
        for(size_t i=0;st==BC_OK && i<shape->net_count;i++) {
            bool owns=false;for(size_t j=0;j<shape->gross_count;j++)if(selected[j] && shape->gross[j].item_id==shape->net[i].item_id)owns=true;
            if(owns){char volume[BI_IFC_COORDINATE_BYTES];st=iq_geometry_box_volume(p->allocator,shape->net+i,volume,p->error);if(st==BC_OK)st=quantitative_math(p,BC_DECIMAL_ADD,amounts[count],volume,amounts[count]);}
        }
        parts[count]=part;material_ids[count]=material_id;aspects[count]=aspect;count++;
    }
    if(st==BC_OK && !count)st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SET_EMPTY");
    for(size_t i=0;st==BC_OK && i<shape->gross_count;i++)if(!covered[i])st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_SOURCE_SHAPE_COVERAGE_INCOMPLETE");
    char total[BI_IFC_COORDINATE_BYTES];memcpy(total,"0",2);for(size_t i=0;st==BC_OK && i<count;i++)st=quantitative_math(p,BC_DECIMAL_ADD,total,amounts[i],total);
    if(st==BC_OK && strcmp(total,shape->net_volume))st=bi_error(p->error,BC_INVALID_INPUT,"IFC_CONSTITUENT_NET_VOLUME_NOT_CONSERVED");
    if(st!=BC_OK && st!=BC_OUT_OF_MEMORY && st!=BC_RESOURCE_LIMIT){char code[128];(void)snprintf(code,sizeof(code),"%s",p->error->code);*p->error=(BcError){0};return issue(p,code,"A complete unique constituent Name-to-ShapeAspect-to-filled-solid partition is not proven. Source Fraction has no inferred mass/volume basis; no constituent amount was invented.");}
    for(size_t i=0;st==BC_OK && i<count;i++) {
        char basis[1600];int n=snprintf(basis,sizeof(basis),"Exact constituent #%u matched by its source Name to unique IfcShapeAspect #%u and disjoint owned filled body items. Absolute net volume %s m3; complete constituent sum equals host net %s m3. Source Fraction is preserved with unknown basis and is not an allocation input.",parts[i],aspects[i],amounts[i],shape->net_volume);
        if(n<0 || (size_t)n>=sizeof(basis)){st=bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_CONSTITUENT_DERIVATION_LIMIT");break;}
        st=quantitative_component_records(p,entry,element,whole,shape,material,"constituent","constituent_net_volume",parts[i],material_ids[i],aspects[i],amounts[i],basis,quantitative_arg(p,parts[i],3));
    }
    return st;
}
static BcStatus quantitative_material_components(Projection *p,Entry *entry,const char *element_id,const IqShape *shape) {
    QuantitativeMaterial material=quantitative_material(p,(uint32_t)entry->id);
    if(material.ambiguous)return issue(p,"IFC_MATERIAL_ASSOCIATION_AMBIGUOUS","Occurrence/type material associations are ambiguous. Exact source records remain visible; no material allocation is inferred.");
    bool layers=quantitative_type(p,material.material,"IFCMATERIALLAYERSETUSAGE"),constituents=quantitative_type(p,material.material,"IFCMATERIALCONSTITUENTSET");
    if(layers && !material.occurrence_relation)return issue(p,"IFC_LAYER_USAGE_REQUIRES_OCCURRENCE_ASSOCIATION","IfcMaterialLayerSetUsage must locate layers on an individual occurrence. A type-only usage cannot establish occurrence layer placement; no component quantities were allocated.");
    if(!layers && !constituents)return BC_OK;
    char use_id[37];BcStatus st=identifier(p,"material-use",entry->id,use_id);BcJson element={0},whole={0};
    if(st==BC_OK && !quantitative_find(p,"material_uses",use_id))return BC_OK;
    if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"element_revisions",element_id),&element);
    if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"material_uses",use_id),&whole);
    if(st==BC_OK)st=layers?quantitative_layers(p,entry,yyjson_doc_get_root(element.doc),yyjson_doc_get_root(whole.doc),shape,&material):
        quantitative_constituents(p,entry,yyjson_doc_get_root(element.doc),yyjson_doc_get_root(whole.doc),shape,&material);
    bc_json_free(&element);bc_json_free(&whole);return st;
}
/* A sum of child extents is not an assembly quantity. Every explicitly
 * declared child must have a usable filled body; its net pieces must lie in
 * the parent's net body, be disjoint from all other children, and together
 * cover that body exactly. No GUID, name, Fraction or bounding box matching
 * participates in this proof. Children retain their own quantities and
 * ancestor scope, so the ordinary scenario ownership gate forbids counting
 * the accepted whole and its accepted parts together. */
static BcStatus quantitative_assembly(Projection *p,Entry *entry,uint32_t relation) {
    IqShape *parent=bc_alloc(p->allocator,sizeof(*parent)),*child=bc_alloc(p->allocator,sizeof(*child));
    IqBox *pieces=bc_alloc(p->allocator,sizeof(*pieces)*IQ_SOLIDS);
    if(!parent || !child || !pieces){bc_free(p->allocator,parent);bc_free(p->allocator,child);bc_free(p->allocator,pieces);return bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    BcStatus st=iq_geometry_shape(p->geometry,(uint32_t)entry->id,parent,p->error);
    bool supported=st==BC_OK && parent->usable;size_t child_count=0,piece_count=0,at=0,id=0;uint32_t children[128];char sum[BI_IFC_COORDINATE_BYTES]="0";
    BcStringView related=quantitative_arg(p,relation,5);
    while(st==BC_OK && supported && list_next((DpStepView){related.data,related.len},&at,&id)) {
        Entry *record=find(p,id);
        if(!record || !equal(record->row,"kind","ifc_element") || id==entry->id || child_count==128){supported=false;break;}
        for(size_t i=0;i<child_count;i++)if(children[i]==id)supported=false;
        if(!supported)break;
        children[child_count++]=(uint32_t)id;
        st=iq_geometry_shape(p->geometry,(uint32_t)id,child,p->error);
        if(st!=BC_OK || !child->usable){supported=false;break;}
        for(size_t i=0;st==BC_OK && supported && i<child->net_count;i++) {
            if(piece_count==IQ_SOLIDS){supported=false;break;}
            char amount[BI_IFC_COORDINATE_BYTES],covered[BI_IFC_COORDINATE_BYTES]="0";
            st=iq_geometry_box_volume(p->allocator,child->net+i,amount,p->error);
            for(size_t j=0;st==BC_OK && supported && j<piece_count;j++) {
                IqBox overlap;bool intersects=false;st=iq_geometry_intersection(p->allocator,child->net+i,pieces+j,&overlap,&intersects,p->error);
                if(st==BC_OK && intersects)supported=false;
            }
            for(size_t j=0;st==BC_OK && supported && j<parent->net_count;j++) {
                IqBox overlap;bool intersects=false;st=iq_geometry_intersection(p->allocator,child->net+i,parent->net+j,&overlap,&intersects,p->error);
                if(st==BC_OK && intersects){char volume[BI_IFC_COORDINATE_BYTES];st=iq_geometry_box_volume(p->allocator,&overlap,volume,p->error);if(st==BC_OK)st=quantitative_math(p,BC_DECIMAL_ADD,covered,volume,covered);}
            }
            if(st==BC_OK && supported && strcmp(amount,covered))supported=false;
            if(st==BC_OK && supported){pieces[piece_count++]=child->net[i];st=quantitative_math(p,BC_DECIMAL_ADD,sum,amount,sum);}
        }
        for(size_t i=0;st==BC_OK && supported && i<child->opening_count;i++) {
            bool duplicate=false;for(size_t j=0;j<parent->opening_count;j++)if(parent->opening_ids[j]==child->opening_ids[i])duplicate=true;
            if(!duplicate){if(parent->opening_count==IQ_OPENINGS){supported=false;break;}parent->opening_ids[parent->opening_count++]=child->opening_ids[i];}
        }
    }
    supported=supported && child_count>=2 && piece_count && !strcmp(sum,parent->net_volume);
    if(st==BC_OK && supported) {
        char element_id[37],use_id[37],quantity_id[37],basis[1600];
        st=identifier(p,"element-revision",entry->id,element_id);
        if(st==BC_OK)st=identifier(p,"material-use",entry->id,use_id);
        yyjson_mut_val *use=st==BC_OK?quantitative_find(p,"material_uses",use_id):NULL;
        if(st==BC_OK && use) {
            int n=snprintf(basis,sizeof(basis),"Exact source aggregate relationship #%u declares %zu physical parts. Their validated net filled solids are mutually disjoint, lie wholly within this assembly's net filled solid, and exactly cover its %s m3 volume. Each source opening is applied once to its owning product. Select either this whole physical scope or its reviewed parts, never both.",relation,child_count,sum);
            if(n<0 || (size_t)n>=sizeof(basis))st=bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_ASSEMBLY_DERIVATION_LIMIT");
            if(st==BC_OK)st=quantitative_observation(p,entry,element_id,"assembly_net_volume","assembly_net_volume",sum,"volume","m3","net","assembly_derivation",basis,"assembly-quantity",0,quantity_id);
            BcJson element={0},whole={0},q={0};
            if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"element_revisions",element_id),&element);
            if(st==BC_OK)st=quantitative_freeze(p,use,&whole);
            if(st==BC_OK)st=quantitative_freeze(p,quantitative_find(p,"quantities",quantity_id),&q);
            if(st==BC_OK)st=quantitative_proof(p,entry,yyjson_doc_get_root(element.doc),yyjson_doc_get_root(whole.doc),yyjson_doc_get_root(q.doc),parent,"assembly_net_volume","assembly",NULL,relation);
            bc_json_free(&element);bc_json_free(&whole);bc_json_free(&q);
        }
    } else if(st==BC_OK)st=issue(p,"IFC_ASSEMBLY_PARTITION_UNRESOLVED","The declared physical parts do not prove a complete disjoint partition of the actual filled assembly body. No aggregate sum, fraction allocation or ownership approval was invented.");
    bc_free(p->allocator,parent);bc_free(p->allocator,child);bc_free(p->allocator,pieces);return st;
}
static BcStatus quantitative_assemblies(Projection *p) {
    size_t records=bi_ifc_geometry_record_count(iq_geometry_step(p->geometry));BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<p->count;i++) {
        Entry *entry=p->entries+i;if(!equal(entry->row,"kind","ifc_element"))continue;
        uint32_t relationship=0;bool ambiguous=false;
        for(size_t j=0;j<records;j++) {
            uint32_t id=bi_ifc_geometry_record_id(iq_geometry_step(p->geometry),j);
            if((quantitative_type(p,id,"IFCRELAGGREGATES") || quantitative_type(p,id,"IFCRELNESTS")) && quantitative_ref(p,id,4)==entry->id) {
                if(relationship)ambiguous=true;
                relationship=id;
            }
        }
        if(ambiguous)st=issue(p,"IFC_ASSEMBLY_RELATIONSHIP_AMBIGUOUS","Several aggregate relationships describe this physical whole; a unique complete quantitative partition is not inferred.");
        else if(relationship)st=quantitative_assembly(p,entry,relationship);
    }
    return st;
}
