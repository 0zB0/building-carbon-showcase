#include "ifc_candidates.h"
#include "internal.h"
#include "bc/decimal.h"
#include "bc/calculation.h"
#include "ifc_quantitative_geometry.h"
#include "../../document-parsers/native/step.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {size_t id, ordinal; yyjson_val *row;} Entry;
typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    const char *workspace;
    const BcBaseImportMetadata *metadata;
    const BcBaseImportSource *source;
    yyjson_val *support, *registry, *extraction;
    yyjson_mut_doc *doc;
    yyjson_mut_val *records, *issues;
    Entry *entries;
    size_t count;
    char model_id[37], model_revision_id[37];
    IqGeometry *geometry;
    char quantitative_evidence_id[37];
    BcError *error;
} Projection;
typedef struct {
    const char *dimension, *si;
    BcString scale;
    yyjson_val *target, *original, *source;
    bool resolved;
} Unit;
static yyjson_val *get(yyjson_val *v, const char *key) {return yyjson_obj_get(v, key);}
static const char *text(yyjson_val *v, const char *key) {return bi_text(v, key);}
static bool equal(yyjson_val *v, const char *key, const char *value) {return !strcmp(text(v, key), value);}
static size_t natural(yyjson_val *v) {
    BcStringView raw = bc_json_number(v); size_t n = 0;
    if (!raw.len || raw.len > 10) return 0;
    for (size_t i=0;i<raw.len;i++) {
        if (raw.data[i]<'0' || raw.data[i]>'9' || n>UINT32_MAX/10u) return 0;
        n=n*10u+(size_t)(raw.data[i]-'0');
        if (n>UINT32_MAX) return 0;
    }
    return n;
}
static int compare(const void *a, const void *b) {
    size_t x=((const Entry *)a)->id, y=((const Entry *)b)->id;
    return x<y?-1:x>y?1:0;
}
static Entry *find(Projection *p, size_t id) {
    Entry key={id,0,NULL};return bsearch(&key,p->entries,p->count,sizeof(*p->entries),compare);
}
static DpStepView step(yyjson_val *row) {
    yyjson_val *v=get(row,"source_step");return (DpStepView){yyjson_get_str(v),yyjson_get_len(v)};
}
static DpStepView argument(yyjson_val *row,size_t index) {
    DpStepView v={0};(void)ds_argument(step(row),index,&v);return v;
}
static bool literal(DpStepView v,const char *s) {return v.data && v.length==strlen(s) && !memcmp(v.data,s,v.length);}
static size_t reference(DpStepView v) {
    if(v.length<2 || v.data[0]!='#')return 0;
    size_t n=0;
    for(size_t i=1;i<v.length;i++) {
        if(v.data[i]<'0' || v.data[i]>'9' || n>UINT32_MAX/10u)return 0;
        n=n*10u+(size_t)(v.data[i]-'0');if(n>UINT32_MAX)return 0;
    }
    return n;
}
static bool space(char c) {return c==' ' || c=='\t' || c=='\r' || c=='\n';}
static bool list_next(DpStepView v,size_t *at,size_t *id) {
    if(!v.data || v.length<3 || v.data[0]!='(' || v.data[v.length-1]!=')')return false;
    size_t i=*at?*at:1;
    while(i<v.length-1 && (space(v.data[i]) || v.data[i]==','))i++;
    size_t start=i;if(i<v.length-1 && v.data[i]=='#')i++;else return false;
    while(i<v.length-1 && v.data[i]>='0' && v.data[i]<='9')i++;
    *id=reference((DpStepView){v.data+start,i-start});*at=i;
    return *id && (i==v.length-1 || space(v.data[i]) || v.data[i]==',');
}
static BcStatus issue(Projection *p,const char *code,const char *detail) {
    return bi_issue(p->doc,p->issues,code,"warning","/files",detail,
        "Review the exact IFC source and pinned registry, then choose and review immutable quantity and material candidates.",p->error);
}
static bool common(Projection *p,yyjson_mut_val *v,const char *id) {
    return v && bi_string(p->doc,v,"id",id) && bi_string(p->doc,v,"workspace_id",p->workspace) &&
        bi_string(p->doc,v,"created_at",p->metadata->created_at) && bi_string(p->doc,v,"created_by",p->metadata->created_by);
}
static BcStatus identifier(Projection *p,const char *role,size_t id,char out[37]) {
    char name[160];int n=snprintf(name,sizeof(name),"%s:%s:%zu",p->source->artifact_id,role,id);
    return n<0 || (size_t)n>=sizeof(name)?bi_error(p->error,BC_RESOURCE_LIMIT,"IFC_IDENTITY_LIMIT"):
        bi_uuid(p->metadata->import_id,name,out,p->error);
}
static BcStatus seal(Projection *p,const char *array,const char *definition,yyjson_mut_val *v) {
    if(!v)return bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    BcJson frozen={0};BcStatus status=bi_seal(p->allocator,p->doc,v,"content_hash","record",&frozen,p->error);
    if(status==BC_OK)status=bc_schema_validate(p->schemas,"base",definition,yyjson_doc_get_root(frozen.doc),p->error);
    yyjson_mut_val *target=yyjson_mut_obj_get(p->records,array);
    if(status==BC_OK && (!target || !yyjson_mut_arr_append(target,yyjson_val_mut_copy(p->doc,yyjson_doc_get_root(frozen.doc)))))
        status=bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    bc_json_free(&frozen);return status;
}
static yyjson_mut_val *unit_ref(Projection *p,yyjson_val *definition) {
    yyjson_mut_val *v=yyjson_mut_obj(p->doc);
    return v && bi_copy(p->doc,v,"registry_revision_id",get(p->registry,"id")) &&
        bi_copy(p->doc,v,"unit_id",get(definition,"unit_id")) && bi_copy(p->doc,v,"dimension",get(definition,"dimension"))?v:NULL;
}
static BcStatus multiply(Projection *p,BcStringView a,BcStringView b,BcString *out) {
    uint32_t flags=0;BcStatus status=bc_decimal_calculate(p->allocator,BC_DECIMAL_MULTIPLY,BC_DECIMAL_STRICT_V1,a,b,out,&flags,p->error);
    if(status==BC_OK && flags) {
        bc_string_free(out);status=bi_error(p->error,BC_INVALID_INPUT,"IFC_EXACT_NORMALIZATION_PRECISION");
    }
    return status;
}
static const char *dimension(DpStepView type,const char **si,int *power) {
    *power=1;
    if(literal(type,".LENGTHUNIT.")){*si="m";return "length";}
    if(literal(type,".AREAUNIT.")){*si="m2";*power=2;return "area";}
    if(literal(type,".VOLUMEUNIT.")){*si="m3";*power=3;return "volume";}
    if(literal(type,".MASSUNIT.")){*si="kg";return "mass";}
    if(literal(type,".TIMEUNIT.")){*si="second";return "time";}
    return NULL;
}
static bool prefix(DpStepView v,int *power) {
    static const char *names[]={".ATTO.",".FEMTO.",".PICO.",".NANO.",".MICRO.",".MILLI.",".CENTI.",".DECI.",
        "$",".DECA.",".HECTO.",".KILO.",".MEGA.",".GIGA.",".TERA.",".PETA.",".EXA."};
    static const int powers[]={-18,-15,-12,-9,-6,-3,-2,-1,0,1,2,3,6,9,12,15,18};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++)if(literal(v,names[i])){*power=powers[i];return true;}
    return false;
}
static BcStatus unit_scale(Projection *p,yyjson_val *row,unsigned depth,Unit *out) {
    if(!row || depth>8)return BC_OK;
    const char *si=NULL;int power=1;
    const char *dim=dimension(argument(row,1),&si,&power);if(!dim)return BC_OK;
    if(equal(row,"ifc_class","IfcSIUnit")) {
        const char *name=!strcmp(dim,"length")?".METRE.":!strcmp(dim,"area")?".SQUARE_METRE.":
            !strcmp(dim,"volume")?".CUBIC_METRE.":!strcmp(dim,"mass")?".GRAM.":".SECOND.";
        int exponent=0;
        if(!literal(argument(row,0),"*") || !literal(argument(row,3),name) || !prefix(argument(row,2),&exponent))return BC_OK;
        exponent=exponent*power-(!strcmp(dim,"mass")?3:0);
        char raw[32];int n=snprintf(raw,sizeof(raw),"1e%d",exponent);
        BcStatus status=bc_decimal_normalize_number(p->allocator,(BcStringView){raw,n>0?(size_t)n:0},&out->scale,p->error);
        if(status==BC_OK){out->dimension=dim;out->si=si;out->resolved=true;out->source=row;}
        return status;
    }
    if(!equal(row,"ifc_class","IfcConversionBasedUnit"))return BC_OK;
    Entry *dimensions=find(p,reference(argument(row,0)));
    if(!dimensions || !equal(dimensions->row,"ifc_class","IfcDimensionalExponents"))return BC_OK;
    for(size_t i=0;i<7;i++) {
        char expected[8];int value=0;
        if(i==0 && (!strcmp(dim,"length") || !strcmp(dim,"area") || !strcmp(dim,"volume")))value=power;
        if(i==1 && !strcmp(dim,"mass"))value=1;
        if(i==2 && !strcmp(dim,"time"))value=1;
        (void)snprintf(expected,sizeof(expected),"%d",value);
        if(!literal(argument(dimensions->row,i),expected))return BC_OK;
    }
    Entry *measure=find(p,reference(argument(row,3)));
    if(!measure || !equal(measure->row,"ifc_class","IfcMeasureWithUnit"))return BC_OK;
    Entry *base=find(p,reference(argument(measure->row,1)));Unit nested={0};
    BcStatus status=unit_scale(p,base?base->row:NULL,depth+1,&nested);
    DpStepView typed=argument(measure->row,0);size_t start=0;
    while(start<typed.length && typed.data[start]!='(')start++;
    const char *expected=!strcmp(dim,"length")?"IFCLENGTHMEASURE":!strcmp(dim,"area")?"IFCAREAMEASURE":
        !strcmp(dim,"volume")?"IFCVOLUMEMEASURE":!strcmp(dim,"mass")?"IFCMASSMEASURE":"IFCTIMEMEASURE";
    bool valid=typed.length>start+2 && literal((DpStepView){typed.data,start},expected) && typed.data[typed.length-1]==')';
    BcString factor={0};
    if(status==BC_OK && nested.resolved && !strcmp(nested.dimension,dim) && valid)
        status=bc_decimal_normalize_number(p->allocator,(BcStringView){typed.data+start+1,typed.length-start-2},&factor,p->error);
    int order=0;
    if(status==BC_OK && factor.data)status=bc_decimal_compare_numbers((BcStringView){factor.data,factor.len},(BcStringView){"0",1},&order,p->error);
    if(status==BC_OK && factor.data && order>0) {
        status=multiply(p,(BcStringView){nested.scale.data,nested.scale.len},(BcStringView){factor.data,factor.len},&out->scale);
        if(status==BC_OK){out->dimension=dim;out->si=si;out->resolved=true;out->source=row;}
    }
    bc_string_free(&factor);bc_string_free(&nested.scale);return status;
}
static BcStatus resolve_unit(Projection *p,yyjson_val *row,Unit *out) {
    BcStatus status=unit_scale(p,row,0,out);
    if(status!=BC_OK || !out->resolved)return status;
    yyjson_arr_iter it=yyjson_arr_iter_with(get(p->registry,"units"));yyjson_val *v;size_t original_count=0;
    while((v=yyjson_arr_iter_next(&it))) {
        if(!equal(v,"dimension",out->dimension) || !equal(v,"si_unit_id",out->si))continue;
        if(equal(v,"scale_to_si","1") && equal(v,"unit_id",out->si))out->target=v;
        if(equal(v,"scale_to_si",out->scale.data)) {
            original_count++;out->original=v;
        }
    }
    if(original_count!=1)out->original=NULL;
    if(!out->target)out->resolved=false;
    return status;
}
static const char *quantity_dimension(yyjson_val *row) {
    const char *a=text(row,"value_attribute");
    return !strcmp(a,"VolumeValue")?"volume":!strcmp(a,"AreaValue")?"area":!strcmp(a,"LengthValue")?"length":
        !strcmp(a,"WeightValue")?"mass":!strcmp(a,"TimeValue")?"time":!strcmp(a,"CountValue")?"count":"";
}
static Entry *default_unit(Projection *p,const char *dim) {
    Entry *project=NULL;
    for(size_t i=0;i<p->count;i++)if(equal(p->entries[i].row,"ifc_class","IfcProject")) {
        if(project)return NULL;
        project=p->entries+i;
    }
    Entry *assignment=project?find(p,reference(argument(project->row,8))):NULL;
    if(!assignment || !equal(assignment->row,"ifc_class","IfcUnitAssignment"))return NULL;
    DpStepView list=argument(assignment->row,0);size_t at=0,id=0;Entry *found=NULL;
    while(list_next(list,&at,&id)) {
        Entry *entry=find(p,id);const char *si=NULL;int power=1;
        const char *actual=entry?dimension(argument(entry->row,1),&si,&power):NULL;
        if(actual && !strcmp(dim,actual)){if(found)return NULL;found=entry;}
    }
    return found;
}
static const char *evidence_id(Projection *p,size_t ordinal) {
    yyjson_mut_val *all=yyjson_mut_obj_get(p->records,"evidence"),*v=yyjson_mut_arr_get(all,ordinal);
    const char *id=yyjson_mut_get_str(yyjson_mut_obj_get(v,"id"));return id?id:"";
}
static bool add_evidence(Projection *p,yyjson_mut_val *ids,const char *id) {
    if(!bi_id(id))return false;
    size_t n=yyjson_mut_arr_size(ids);
    for(size_t i=0;i<n;i++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_arr_get(ids,i)),id))return true;
    return yyjson_mut_arr_add_strcpy(p->doc,ids,id);
}
static bool owner_evidence(Projection *p,yyjson_mut_val *ids,size_t owner) {
    Entry *element=find(p,owner);if(!element || !add_evidence(p,ids,evidence_id(p,element->ordinal)))return false;
    for(size_t i=0;i<p->count;i++) {
        yyjson_val *r=p->entries[i].row;
        if(equal(r,"ifc_class","IfcProject") || equal(r,"ifc_class","IfcUnitAssignment") ||
           !strncmp(text(r,"ifc_class"),"IfcMaterial",11)) {
            if(!add_evidence(p,ids,evidence_id(p,p->entries[i].ordinal)))return false;
        }
        if(equal(r,"ifc_class","IfcRelAssociatesMaterial")) {
            DpStepView list=argument(r,4);size_t at=0,id=0;
            while(list_next(list,&at,&id))if(id==owner) {
                if(!add_evidence(p,ids,evidence_id(p,p->entries[i].ordinal)))return false;
            }
        }
    }
    return true;
}
static BcStatus quantity(Projection *p,yyjson_val *row,size_t ordinal,const char *subject,char out[37]) {
    size_t property=natural(get(row,"step_id")),owner=natural(get(row,"owner_step_id"));
    char role[64];(void)snprintf(role,sizeof(role),"quantity:%zu",owner);
    BcStatus status=identifier(p,role,property,out);Unit unit={0};
    const char *dim=quantity_dimension(row);size_t id=natural(get(row,"unit_step_id"));
    Entry *entry=id?find(p,id):default_unit(p,dim);
    if(status==BC_OK)status=resolve_unit(p,entry?entry->row:NULL,&unit);
    BcString value={0},raw={0};bool valid=true;
    const char *lexeme=text(row,"raw_value");
    if(status==BC_OK)status=bc_decimal_normalize_number(p->allocator,(BcStringView){lexeme,strlen(lexeme)},&raw,p->error);
    int order=0;
    if(status==BC_OK)status=bc_decimal_compare_numbers((BcStringView){raw.data,raw.len},(BcStringView){"0",1},&order,p->error);
    if(status==BC_OK && order<0)valid=false;
    if(status==BC_OK && unit.resolved && !strcmp(unit.dimension,dim) && valid) {
        if(!strcmp(unit.scale.data,"1")) {
            value=raw;raw=(BcString){0};
        } else status=multiply(p,(BcStringView){raw.data,raw.len},(BcStringView){unit.scale.data,unit.scale.len},&value);
    }
    if(status!=BC_OK && status!=BC_OUT_OF_MEMORY) {
        valid=false;*p->error=(BcError){0};status=BC_OK;
    }
    bool known=status==BC_OK && value.data;
    yyjson_mut_val *v=yyjson_mut_obj(p->doc),*ids=yyjson_mut_arr(p->doc),*state=yyjson_mut_obj(p->doc);
    const char *name=text(row,"property_name"),*net="unknown",*semantics="ifc_qto_unclassified";
    if(!strcmp(name,"NetVolume") && !strcmp(dim,"volume")){net="net";semantics="installed_net_volume";}
    else if(!strcmp(name,"GrossVolume") && !strcmp(dim,"volume")){net="gross";semantics="installed_gross_volume";}
    else if(!strcmp(name,"NetArea") && !strcmp(dim,"area")){net="net";semantics="installed_net_area";}
    else if(!strcmp(name,"GrossArea") && !strcmp(dim,"area")){net="gross";semantics="installed_gross_area";}
    else if(!strcmp(name,"NetSideArea") && !strcmp(dim,"area")){net="net";semantics="installed_net_side_area";}
    else if(!strcmp(name,"GrossSideArea") && !strcmp(dim,"area")){net="gross";semantics="installed_gross_side_area";}
    else if(!strcmp(name,"NetFootprintArea") && !strcmp(dim,"area")){net="net";semantics="installed_net_footprint_area";}
    else if(!strcmp(name,"GrossFootprintArea") && !strcmp(dim,"area")){net="gross";semantics="installed_gross_footprint_area";}
    else if(!strcmp(name,"NetWeight") && !strcmp(dim,"mass")){net="net";semantics="installed_net_mass";}
    else if(!strcmp(name,"GrossWeight") && !strcmp(dim,"mass")){net="gross";semantics="installed_gross_mass";}
    char path[384];const char *member=text(get(p->extraction,"container"),"entry_name");
    (void)snprintf(path,sizeof(path),"%s%s%sifc-step:#%zu/%s/owner:#%zu",*member?"ifczip:":"",member,*member?"/":"",property,text(row,"value_attribute"),owner);
    bool ok=common(p,v,out) && ids && state && bi_string(p->doc,v,"subject_id",subject) &&
        bi_string(p->doc,v,"raw_value",lexeme) && bi_string(p->doc,v,"raw_unit",entry?text(entry->row,"source_step"):"__UNRESOLVED_IFC_PROJECT_UNIT__") &&
        bi_string(p->doc,v,"value_state",known?"known":valid?"unknown":"invalid") &&
        bi_string(p->doc,v,"quantity_semantics",semantics) && bi_string(p->doc,v,"net_gross",net) &&
        bi_string(p->doc,v,"measurement_basis",name) && bi_string(p->doc,v,"method","ifc_qto") &&
        bi_string(p->doc,v,"source_path",path) && add_evidence(p,ids,evidence_id(p,ordinal)) &&
        owner_evidence(p,ids,owner) && (!entry || add_evidence(p,ids,evidence_id(p,entry->ordinal))) &&
        yyjson_mut_obj_add_val(p->doc,v,"evidence_ids",ids) && bi_string(p->doc,v,"geometry_quality","unchecked") &&
        bi_string(p->doc,v,"algorithm_revision","carbon.ifc.exact-qto/1.0.0") &&
        bi_string(p->doc,state,"acquisition","structured_import") && bi_string(p->doc,state,"review","candidate") &&
        bi_string(p->doc,state,"representativeness","generic") && yyjson_mut_obj_add_val(p->doc,v,"status",state);
    if(known)ok=ok && bi_string(p->doc,v,"value",value.data) && yyjson_mut_obj_add_val(p->doc,v,"unit",unit_ref(p,unit.target));
    if(status==BC_OK)status=ok?seal(p,"quantities","QuantityObservation",v):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK && !known)status=issue(p,"IFC_QUANTITY_UNIT_OR_VALUE_UNRESOLVED",
        "An exact QTO source value could not be normalized without guessing a project unit, dimension, registry unit or decimal precision. It has no numeric value/unit and cannot be used as zero.");
    bc_string_free(&value);bc_string_free(&raw);bc_string_free(&unit.scale);return status;
}
static BcStatus quantitative_assembly_path(Projection *,Entry *,yyjson_mut_val *);
static BcStatus material_use(Projection *p,Entry *entry,const char *element,size_t start,size_t count) {
    if(!count)return issue(p,"IFC_ELEMENT_QUANTITY_MISSING","An IFC element has no supported explicit QTO result. Its presence is preserved; no zero quantity or geometry-derived amount is invented.");
    yyjson_val *applications=get(get(p->support,"application_requirements_resource"),"payload");
    if(yyjson_arr_size(applications)!=1)return issue(p,"IFC_APPLICATION_REQUIREMENTS_UNRESOLVED",
        "The pinned project has no unique application requirement set. Quantities and elements remain reviewable; no material use is assigned to a guessed requirement set.");
    char use_id[37]={0},quantity_id[37]={0},physical[37]={0};
    BcStatus status=identifier(p,"material-use",entry->id,use_id);
    yyjson_mut_val *quantities=yyjson_mut_obj_get(p->records,"quantities");
    if(count==1) {
        const char *id=yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(quantities,start),"id"));
        if(id)memcpy(quantity_id,id,37);else status=bi_error(p->error,BC_INTERNAL_ERROR,"IFC_QUANTITY_ID_MISSING");
    } else if(status==BC_OK) {
        status=identifier(p,"quantity-selection-unresolved",entry->id,quantity_id);
        yyjson_mut_val *q=yyjson_mut_obj(p->doc),*ids=yyjson_mut_arr(p->doc),*state=yyjson_mut_obj(p->doc);
        bool ok=common(p,q,quantity_id) && ids && state && owner_evidence(p,ids,entry->id);
        for(size_t i=0;ok && i<count;i++) {
            yyjson_mut_val *record=yyjson_mut_arr_get(quantities,start+i),*list=yyjson_mut_obj_get(record,"evidence_ids");
            for(size_t j=0;ok && j<yyjson_mut_arr_size(list);j++)ok=add_evidence(p,ids,yyjson_mut_get_str(yyjson_mut_arr_get(list,j)));
        }
        char path[96];(void)snprintf(path,sizeof(path),"ifc-step:#%zu/explicit-quantity-choice-required",entry->id);
        ok=ok && bi_string(p->doc,q,"subject_id",element) && bi_string(p->doc,q,"raw_value","__MULTIPLE_IFC_QTO_CANDIDATES__") &&
            bi_string(p->doc,q,"raw_unit","__EXPLICIT_SOURCE_QUANTITY_SELECTION_REQUIRED__") && bi_string(p->doc,q,"value_state","ambiguous") &&
            bi_string(p->doc,q,"quantity_semantics","ifc_qto_selection_unresolved") && bi_string(p->doc,q,"net_gross","unknown") &&
            bi_string(p->doc,q,"measurement_basis","Multiple source QTO candidates; no implicit priority") && bi_string(p->doc,q,"method","ifc_qto") &&
            bi_string(p->doc,q,"source_path",path) && yyjson_mut_obj_add_val(p->doc,q,"evidence_ids",ids) &&
            bi_string(p->doc,q,"geometry_quality","unchecked") && bi_string(p->doc,q,"algorithm_revision","carbon.ifc.exact-qto/1.0.0") &&
            bi_string(p->doc,state,"acquisition","structured_import") && bi_string(p->doc,state,"review","candidate") &&
            bi_string(p->doc,state,"representativeness","generic") && yyjson_mut_obj_add_val(p->doc,q,"status",state);
        if(status==BC_OK)status=ok?seal(p,"quantities","QuantityObservation",q):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        if(status==BC_OK)status=issue(p,"IFC_QUANTITY_SELECTION_REQUIRED",
            "Several source QTO candidates belong to one physical element. Its material use points to an ambiguous nonnumeric observation until a reviewer explicitly chooses a quantity; native source order is not a priority rule.");
    }
    const char *guid=text(entry->row,"global_id");char name[256];
    (void)snprintf(name,sizeof(name),"ifc-element:%s:%zu:%s",*guid?guid:p->source->artifact.sha256,*guid?0:entry->id,*guid?"":p->source->artifact.sha256);
    if(status==BC_OK)status=bi_uuid(p->model_revision_id,name,physical,p->error);
    yyjson_mut_val *v=yyjson_mut_obj(p->doc);
    bool ok=common(p,v,use_id) && bi_string(p->doc,v,"element_revision_id",element) &&
        bi_string(p->doc,v,"physical_scope_id",physical) && yyjson_mut_obj_add_val(p->doc,v,"assembly_path",yyjson_mut_arr(p->doc)) &&
        bi_string(p->doc,v,"quantity_observation_id",quantity_id) &&
        bi_string(p->doc,v,"application_requirements_revision_id",text(yyjson_arr_get(applications,0),"id")) &&
        bi_string(p->doc,v,"inclusion","unresolved");
    if(status==BC_OK)status=ok?quantitative_assembly_path(p,entry,v):bi_error(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    if(status==BC_OK)status=seal(p,"material_uses","MaterialUseRevision",v);
    if(status==BC_OK)status=issue(p,"IFC_MATERIAL_ASSOCIATION_REVIEW_REQUIRED",
        "Material associations, layer/profile/constituent source records and systems remain separate source Evidence. A material-use candidate represents the whole physical element with unresolved inclusion; no layer fraction, product mapping or calculation ownership was inferred.");
    return status;
}

#include "ifc_quantities_projection.inc"

BcStatus bi_ifc_candidates(BcAllocator *a,BcSchemaRegistry *schemas,const char *workspace,
    const BcBaseImportMetadata *m,const BcBaseImportSource *source,BcStringView bytes,const char *model_slot_id,yyjson_val *support,
    yyjson_val *extraction,yyjson_mut_doc *doc,yyjson_mut_val *records,yyjson_mut_val *issues,BcError *e) {
    BcStatus status=bc_quantity_support_validate(a,schemas,support,e);
    if(status!=BC_OK)return status;
    if(strcmp(text(support,"workspace_id"),workspace))return bi_error(e,BC_INVALID_INPUT,"IFC_SUPPORT_SCOPE");
    Projection p={.allocator=a,.schemas=schemas,.workspace=workspace,.metadata=m,.source=source,
        .support=support,.registry=get(support,"unit_registry"),.extraction=extraction,.doc=doc,.records=records,.issues=issues,.error=e};
    IqShape *shape=NULL;
    const char *arrays[]={"model_revisions","element_revisions","material_uses","quantities"};
    for(size_t i=0;i<4;i++)if(!yyjson_mut_obj_add_val(doc,records,arrays[i],yyjson_mut_arr(doc)))return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_val *native=get(extraction,"records");size_t count=yyjson_arr_size(native);
    p.entries=bc_alloc(a,(count?count:1)*sizeof(*p.entries));if(!p.entries)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_arr_iter it=yyjson_arr_iter_with(native);yyjson_val *row;size_t ordinal=0;
    while((row=yyjson_arr_iter_next(&it))) {
        if(!equal(row,"kind","ifc_property"))p.entries[p.count++]=(Entry){natural(get(row,"step_id")),ordinal,row};
        ordinal++;
    }
    qsort(p.entries,p.count,sizeof(*p.entries),compare);
    Entry *project=NULL;
    for(size_t i=0;i<p.count;i++)if(equal(p.entries[i].row,"ifc_class","IfcProject")) {
        if(project){status=issue(&p,"IFC_MULTIPLE_PROJECTS_UNRESOLVED","Multiple IfcProject records prevent a unique model/project unit context.");goto done;}
        project=p.entries+i;
    }
    if(!project){status=issue(&p,"IFC_PROJECT_CONTEXT_MISSING","No source IfcProject supplies a model identity or project unit assignment. Source Evidence is retained; no model is invented.");goto done;}
    const char *guid=text(project->row,"global_id");char model_name[256];
    (void)snprintf(model_name,sizeof(model_name),"ifc-model:%s:%s",text(support,"project_id"),*guid?guid:source->artifact.sha256);
    status=bi_uuid(workspace,model_name,p.model_id,e);
    if(status==BC_OK && model_slot_id) {
        if(!bi_id(model_slot_id))status=bi_error(e,BC_INVALID_INPUT,"IFC_MODEL_SLOT_ID");
        else (void)snprintf(p.model_id,sizeof(p.model_id),"%s",model_slot_id);
    }
    if(status==BC_OK)status=identifier(&p,"model-revision",project->id,p.model_revision_id);
    if(status==BC_OK)status=iq_geometry_open(a,bytes,&p.geometry,e);
    if(status==BC_OK)status=quantitative_anchor(&p);
    yyjson_mut_val *model=yyjson_mut_obj(doc),*units=yyjson_mut_arr(doc),*settings=yyjson_mut_obj(doc);
    bool unit_seen=false, unregistered_source_unit=false;
    if(!model || !units || !settings){status=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");goto done;}
    for(size_t i=0;i<p.count && status==BC_OK;i++) {
        Unit unit={0};status=resolve_unit(&p,p.entries[i].row,&unit);
        if(status!=BC_OK && status!=BC_OUT_OF_MEMORY){*e=(BcError){0};status=BC_OK;}
        if(status==BC_OK && unit.resolved && unit.original) {
            bool duplicate=false;size_t n=yyjson_mut_arr_size(units);
            for(size_t j=0;j<n;j++)if(!strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(units,j),"unit_id")),text(unit.original,"unit_id")))duplicate=true;
            if(!duplicate && !yyjson_mut_arr_append(units,unit_ref(&p,unit.original)))status=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
            unit_seen=true;
        }
        if(status==BC_OK && unit.resolved && !unit.original)unregistered_source_unit=true;
        bc_string_free(&unit.scale);
    }
    if(status!=BC_OK)goto done;
    if(unregistered_source_unit) {
        status=issue(&p,"IFC_SOURCE_UNIT_DEFINITION_UNREGISTERED",
            "An original IFC unit has no unique equal-scale definition in the pinned registry. ModelRevision.source_units lists only exact registered source units; complete original unit records remain Evidence. Explicit normalized QTO units are separate; no geometry or coordinate conversion is claimed.");
        if(status!=BC_OK)goto done;
    }
    if(!unit_seen){status=issue(&p,"IFC_SOURCE_UNITS_NOT_IN_PINNED_REGISTRY","No original IFC source unit has an exact definition in the pinned registry. Source Evidence is retained; no ModelRevision with guessed units is created.");goto done;}
    bool ok=common(&p,model,p.model_revision_id) && units && settings && bi_string(doc,model,"model_id",p.model_id) &&
        bi_string(doc,model,"source_artifact_id",source->artifact_id) && bi_string(doc,model,"source_hash",source->artifact.sha256) &&
        bi_copy(doc,model,"schema_id",get(extraction,"schema")) && yyjson_mut_obj_add_val(doc,model,"source_units",units) &&
        bi_string(doc,model,"georeference_state",iq_geometry_georeference_state(p.geometry)) && bi_string(doc,settings,"adapter_revision","carbon.ifc.quantitative-candidates/1.0.0") &&
        bi_string(doc,settings,"geometry_kernel_revision","carbon.ifc.filled-orthogonal-solids/1.0.0") && yyjson_mut_obj_add_true(doc,settings,"opening_subtractions") &&
        bi_string(doc,settings,"length_tolerance_m","0.000001") && bi_string(doc,settings,"coordinate_mode",iq_geometry_coordinate_mode(p.geometry)) &&
        yyjson_mut_obj_add_val(doc,model,"processing_settings",settings);
    status=ok?seal(&p,"model_revisions","ModelRevision",model):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_val *model_array=yyjson_mut_obj_get(records,"model_revisions");
    const char *model_hash=yyjson_mut_get_str(yyjson_mut_obj_get(yyjson_mut_arr_get(model_array,0),"content_hash"));
    shape=status==BC_OK?bc_alloc(a,sizeof(*shape)):NULL;
    if(status==BC_OK && !shape)status=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    for(size_t i=0;i<p.count && status==BC_OK;i++) {
        Entry *entry=p.entries+i;if(!equal(entry->row,"kind","ifc_element"))continue;
        status=iq_geometry_shape(p.geometry,(uint32_t)entry->id,shape,e);
        if(status!=BC_OK)break;
        char element_id[37]={0};status=identifier(&p,"element-revision",entry->id,element_id);
        yyjson_mut_val *element=yyjson_mut_obj(doc),*pin=yyjson_mut_obj(doc);
        ok=common(&p,element,element_id) && pin && bi_string(doc,pin,"id",p.model_revision_id) &&
            bi_string(doc,pin,"content_hash",model_hash?model_hash:"") && yyjson_mut_obj_add_val(doc,element,"model_revision",pin) &&
            bi_copy(doc,element,"global_id",get(entry->row,"global_id")) && bi_copy(doc,element,"ifc_class",get(entry->row,"ifc_class")) &&
            bi_copy(doc,element,"ifc_step_id",get(entry->row,"step_id")) && yyjson_mut_obj_add_val(doc,element,"spatial_path",yyjson_mut_arr(doc)) &&
            yyjson_mut_obj_add_val(doc,element,"viewer_ids",yyjson_mut_arr(doc)) && bi_string(doc,element,"geometry_quality",shape->usable?"usable":"incomplete") &&
            yyjson_mut_obj_add_val(doc,element,"issues",yyjson_mut_arr(doc));
        if(status==BC_OK)status=ok?seal(&p,"element_revisions","ElementRevision",element):bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        it=yyjson_arr_iter_with(native);ordinal=0;size_t first_quantity=yyjson_mut_arr_size(yyjson_mut_obj_get(records,"quantities")),quantity_count=0;
        while(status==BC_OK && (row=yyjson_arr_iter_next(&it))) {
            if(equal(row,"kind","ifc_property") && natural(get(row,"owner_step_id"))==entry->id) {
                char quantity_id[37]={0};status=quantity(&p,row,ordinal,element_id,quantity_id);quantity_count++;
            }
            ordinal++;
        }
        size_t geometric_start=yyjson_mut_arr_size(yyjson_mut_obj_get(records,"quantities"));
        if(status==BC_OK && !equal(entry->row,"ifc_class","IfcOpeningElement"))status=quantitative_candidates(&p,entry,element_id,shape);
        size_t geometric_count=yyjson_mut_arr_size(yyjson_mut_obj_get(records,"quantities"))-geometric_start;
        if(status==BC_OK && !equal(entry->row,"ifc_class","IfcOpeningElement"))status=material_use(&p,entry,element_id,quantity_count?first_quantity:geometric_start,quantity_count?quantity_count:geometric_count?1:0);
        if(status==BC_OK && !equal(entry->row,"ifc_class","IfcOpeningElement"))status=quantitative_proofs(&p,entry,element_id,shape,first_quantity,quantity_count+geometric_count);
        if(status==BC_OK && !equal(entry->row,"ifc_class","IfcOpeningElement"))status=quantitative_material_components(&p,entry,element_id,shape);
    }
    if(status==BC_OK)status=quantitative_assemblies(&p);
    if(status==BC_OK)status=issue(&p,"IFC_CORE_CANDIDATES_REQUIRE_EXACT_REVIEW",
        "Exact QTO and the explicitly supported filled-solid geometry profile produce immutable candidates only. Geometry, source units, openings and each area meaning remain separate and inspectable. Review exact source Evidence and the derivation proof, then explicitly select a compatible quantity; no candidate is approved by import.");
done:
    bc_free(a,shape);iq_geometry_close(p.geometry);bc_free(a,p.entries);return status;
}
