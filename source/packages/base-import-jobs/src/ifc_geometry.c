#include "ifc_geometry.h"
#include "bc/decimal.h"
#include "internal.h"
#include "../../document-parsers/native/step.h"
#include "../../document-parsers/native/zip.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GEOMETRY_RECORDS 100000u
#define GEOMETRY_DEPTH 64u
typedef struct {
    uint32_t id;
    DpStepView type, raw;
    unsigned hash_state;
    char hash[65];
} StepRecord;
struct BiIfcGeometry {
    BcAllocator *allocator;
    BcStringView source;
    DpZip zip;
    StepRecord *records;
    size_t count, steps;
    uint32_t *voided;
    size_t void_count;
    char length_scale[BI_IFC_COORDINATE_BYTES];
    bool length_resolved, has_map_conversion;
};
static bool space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
static bool literal(DpStepView v,const char *s) {
    return v.data && v.length==strlen(s) && !memcmp(v.data,s,v.length);
}
static BcStatus unsupported(BcError *e,const char *code) { return bi_error(e,BC_INVALID_INPUT,code); }
static DpStepView arg(const StepRecord *r,size_t index) {
    DpStepView v={0};if(r)(void)ds_argument(r->raw,index,&v);return v;
}
static uint32_t reference(DpStepView v) {
    if(v.length<2 || v.data[0]!='#')return 0;
    uint32_t n=0;
    for(size_t i=1;i<v.length;i++) {
        unsigned c=(unsigned char)v.data[i];
        if(c<'0' || c>'9' || n>(UINT32_MAX-(c-'0'))/10u)return 0;
        n=n*10u+(c-'0');
    }
    return n;
}
static int record_order(const void *a,const void *b) {
    uint32_t x=((const StepRecord *)a)->id,y=((const StepRecord *)b)->id;return x<y?-1:x>y?1:0;
}
static int id_order(const void *a,const void *b) {
    uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b;return x<y?-1:x>y?1:0;
}
static StepRecord *find(BiIfcGeometry *g,uint32_t id) {
    StepRecord key={.id=id};return id?bsearch(&key,g->records,g->count,sizeof(*g->records),record_order):NULL;
}
static StepRecord *link(BiIfcGeometry *g,const StepRecord *r,size_t field) {return find(g,reference(arg(r,field)));}
static bool quoted(DpStepView s,size_t *at) {
    char quote=s.data[(*at)++];
    while(*at<s.length)if(s.data[(*at)++]==quote) {
        if(*at<s.length && s.data[*at]==quote){(*at)++;continue;}return true;
    }
    return false;
}
static bool comment(DpStepView s,size_t *at) {
    *at+=2;while(*at+1<s.length && !(s.data[*at]=='*' && s.data[*at+1]=='/'))(*at)++;
    if(*at+1>=s.length)return false;
    *at+=2;return true;
}
static void *zip_allocate(void *a,size_t n) {return bc_alloc(a,n);}
static void zip_release(void *a,void *p) {bc_free(a,p);}
static BcStatus number(BcAllocator *a,DpStepView raw,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    BcString v={0};BcStatus st=bc_decimal_normalize_number(a,(BcStringView){raw.data,raw.length},&v,e);
    if(st==BC_OK && v.len>=BI_IFC_COORDINATE_BYTES)st=unsupported(e,"IFC_GEOMETRY_NUMBER_LIMIT");
    if(st==BC_OK)memcpy(out,v.data,v.len+1);
    bc_string_free(&v);return st;
}
static BcStatus op(BcAllocator *a,BcDecimalOperation operation,const char *left,const char *right,
                    char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    BcString value={0};uint32_t flags=0;
    BcStatus st=bc_decimal_calculate(a,operation,BC_DECIMAL_STRICT_V1,
        (BcStringView){left,strlen(left)},(BcStringView){right,strlen(right)},&value,&flags,e);
    if(st==BC_OK && (flags || value.len>=BI_IFC_COORDINATE_BYTES))st=unsupported(e,"IFC_GEOMETRY_EXACT_PRECISION");
    if(st==BC_OK)memcpy(out,value.data,value.len+1);
    bc_string_free(&value);return st;
}
static int compare(const char *a,const char *b,BcError *e) {
    int n=0;(void)bc_decimal_compare_numbers((BcStringView){a,strlen(a)},(BcStringView){b,strlen(b)},&n,e);return n;
}
static bool ref_list(DpStepView raw,uint32_t *ids,size_t cap,size_t *count) {
    *count=0;if(raw.length<2 || raw.data[0]!='(' || raw.data[raw.length-1]!=')')return false;
    size_t at=1;
    while(at<raw.length-1) {
        while(at<raw.length-1 && space(raw.data[at]))at++;
        size_t start=at;if(at>=raw.length-1 || raw.data[at++]!='#')return false;
        while(at<raw.length-1 && raw.data[at]>='0' && raw.data[at]<='9')at++;
        uint32_t id=reference((DpStepView){raw.data+start,at-start});
        if(!id || *count>=cap)return false;
        ids[(*count)++]=id;
        while(at<raw.length-1 && space(raw.data[at]))at++;
        if(at==raw.length-1)break;
        if(raw.data[at++]!=',')return false;
    }
    return true;
}
static BcStatus tuple(BiIfcGeometry *g,DpStepView raw,size_t minimum,size_t maximum,
                       char values[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    for(size_t i=0;i<3;i++)memcpy(values[i],"0",2);
    if(raw.length<3 || raw.data[0]!='(' || raw.data[raw.length-1]!=')')return unsupported(e,"IFC_GEOMETRY_VECTOR");
    size_t start=1,used=0;
    for(size_t at=1;at<raw.length;at++)if(raw.data[at]==',' || raw.data[at]==')') {
        size_t end=at;while(start<end && space(raw.data[start]))start++;while(end>start && space(raw.data[end-1]))end--;
        if(used>=maximum || used>=3 || end==start)return unsupported(e,"IFC_GEOMETRY_VECTOR");
        BcStatus st=number(g->allocator,(DpStepView){raw.data+start,end-start},values[used++],e);if(st!=BC_OK)return st;
        start=at+1;
    }
    return used>=minimum?BC_OK:unsupported(e,"IFC_GEOMETRY_VECTOR");
}
static BcStatus point(BiIfcGeometry *g,StepRecord *r,size_t dimensions,
                       char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    if(!r || !literal(r->type,"IFCCARTESIANPOINT"))return unsupported(e,"IFC_GEOMETRY_POINT");
    return tuple(g,arg(r,0),dimensions,dimensions,out,e);
}
static BcStatus positive_axis(BiIfcGeometry *g,StepRecord *r,size_t dimension,size_t axis,BcError *e) {
    if(!r || !literal(r->type,"IFCDIRECTION"))return unsupported(e,"IFC_GEOMETRY_DIRECTION");
    char values[3][BI_IFC_COORDINATE_BYTES];BcStatus st=tuple(g,arg(r,0),dimension,dimension,values,e);
    for(size_t i=0;st==BC_OK && i<dimension;i++)
        if(i==axis?compare(values[i],"0",e)<=0:strcmp(values[i],"0"))st=unsupported(e,"IFC_GEOMETRY_ROTATION_UNRESOLVED");
    return st;
}
static BcStatus axis_placement(BiIfcGeometry *g,StepRecord *r,size_t dimension,
                                char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    for(size_t i=0;i<3;i++)memcpy(out[i],"0",2);
    if(!r)return BC_OK;
    if(!literal(r->type,dimension==3?"IFCAXIS2PLACEMENT3D":"IFCAXIS2PLACEMENT2D"))return unsupported(e,"IFC_GEOMETRY_PLACEMENT");
    BcStatus st=point(g,link(g,r,0),dimension,out,e);
    if(st==BC_OK && dimension==3 && !literal(arg(r,1),"$"))st=positive_axis(g,link(g,r,1),3,2,e);
    size_t ref_field=dimension==3?2:1;
    if(st==BC_OK && !literal(arg(r,ref_field),"$"))st=positive_axis(g,link(g,r,ref_field),dimension,0,e);
    return st;
}
static BcStatus local_placement(BiIfcGeometry *g,StepRecord *r,unsigned depth,
                                 char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    for(size_t i=0;i<3;i++)memcpy(out[i],"0",2);
    if(!r)return BC_OK;
    if(depth>=GEOMETRY_DEPTH || !literal(r->type,"IFCLOCALPLACEMENT"))return unsupported(e,"IFC_GEOMETRY_PLACEMENT_UNRESOLVED");
    char parent[3][BI_IFC_COORDINATE_BYTES],relative[3][BI_IFC_COORDINATE_BYTES];
    if(!literal(arg(r,0),"$") && !link(g,r,0))return unsupported(e,"IFC_GEOMETRY_PLACEMENT_UNRESOLVED");
    BcStatus st=local_placement(g,link(g,r,0),depth+1,parent,e);
    if(st==BC_OK && !link(g,r,1))st=unsupported(e,"IFC_GEOMETRY_PLACEMENT_UNRESOLVED");
    if(st==BC_OK)st=axis_placement(g,link(g,r,1),3,relative,e);
    for(size_t i=0;st==BC_OK && i<3;i++)st=op(g->allocator,BC_DECIMAL_ADD,parent[i],relative[i],out[i],e);
    return st;
}
static BcStatus scan(BiIfcGeometry *g,BcError *e) {
    DpStepView s={g->source.data,g->source.len};bool data=false,ended=false;size_t at=0;
    if(s.length<15 || memcmp(s.data,"ISO-10303-21;",13) || memchr(s.data,0,s.length))return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");
    while(at<s.length) {
        char c=s.data[at];
        if(c=='\'' || c=='"'){if(!quoted(s,&at))return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");continue;}
        if(c=='/' && at+1<s.length && s.data[at+1]=='*'){if(!comment(s,&at))return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");continue;}
        if(!data && !ended && at+5<=s.length && !memcmp(s.data+at,"DATA;",5)){data=true;at+=5;continue;}
        if(data && at+7<=s.length && !memcmp(s.data+at,"ENDSEC;",7)){ended=true;data=false;at+=7;continue;}
        if(data && c=='#') {
            size_t end=0;uint32_t id=0;DpStepView type={0};
            if(!ds_record_end(s,at,&end) || !ds_identity((DpStepView){s.data+at,end-at},&id,&type))return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");
            if(g->count>=GEOMETRY_RECORDS)return bi_error(e,BC_RESOURCE_LIMIT,"IFC_GEOMETRY_RECORD_LIMIT");
            g->records[g->count++]=(StepRecord){.id=id,.type=type,.raw={s.data+at,end-at}};at=end;continue;
        }
        if(data && !space(c))return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");
        at++;
    }
    if(!ended || !g->count)return unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");
    qsort(g->records,g->count,sizeof(*g->records),record_order);
    for(size_t i=1;i<g->count;i++)if(g->records[i-1].id==g->records[i].id)return unsupported(e,"IFC_GEOMETRY_DUPLICATE_STEP_ID");
    return BC_OK;
}
static void length_unit(BiIfcGeometry *g) {
    StepRecord *project=NULL;g->length_resolved=false;
    for(size_t i=0;i<g->count;i++) {
        if(literal(g->records[i].type,"IFCPROJECT")){if(project)return;project=&g->records[i];}
        if(literal(g->records[i].type,"IFCMAPCONVERSION") || literal(g->records[i].type,"IFCMAPCONVERSIONSCALED"))g->has_map_conversion=true;
    }
    StepRecord *assignment=link(g,project,8);uint32_t ids[32];size_t n=0;
    if(!assignment || !literal(assignment->type,"IFCUNITASSIGNMENT") || !ref_list(arg(assignment,0),ids,32,&n))return;
    StepRecord *length=NULL;
    for(size_t i=0;i<n;i++) {
        StepRecord *r=find(g,ids[i]);
        if(r && literal(arg(r,1),".LENGTHUNIT.")){if(length)return;length=r;}
    }
    if(!length || !literal(length->type,"IFCSIUNIT") || !literal(arg(length,3),".METRE."))return;
    static const char *prefixes[]={"$",".MILLI.",".CENTI.",".DECI.",".KILO.",".MICRO.",".NANO.",".DECA.",".HECTO."};
    static const char *scales[]={"1","0.001","0.01","0.1","1000","0.000001","0.000000001","10","100"};
    for(size_t i=0;i<sizeof(prefixes)/sizeof(prefixes[0]);i++)if(literal(arg(length,2),prefixes[i])) {
        memcpy(g->length_scale,scales[i],strlen(scales[i])+1);g->length_resolved=true;return;
    }
}
BcStatus bi_ifc_geometry_open(BcAllocator *a,BcStringView bytes,BiIfcGeometry **out,BcError *e) {
    if(out)*out=NULL;
    if(!a || !bytes.data || !bytes.len || bytes.len>BC_BASE_IMPORT_SOURCE_BYTES || !out)return unsupported(e,"IFC_GEOMETRY_ARGUMENT");
    BiIfcGeometry *g=bc_alloc(a,sizeof(*g));if(!g)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    *g=(BiIfcGeometry){.allocator=a,.source=bytes};BcStatus st=BC_OK;
    if(dz_signature(bytes.data,bytes.len)) {
        DpZipAllocator allocator={a,zip_allocate,zip_release};int code=dz_decode(bytes.data,bytes.len,BC_BASE_IMPORT_SOURCE_BYTES,&allocator,&g->zip);
        if(code)st=bi_error(e,code==5?BC_OUT_OF_MEMORY:code==3?BC_RESOURCE_LIMIT:BC_INVALID_INPUT,"IFC_GEOMETRY_IFCZIP_INVALID");
        else g->source=(BcStringView){g->zip.bytes,g->zip.length};
    }
    if(st==BC_OK){g->records=bc_alloc(a,GEOMETRY_RECORDS*sizeof(*g->records));if(!g->records)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");}
    if(st==BC_OK)st=scan(g,e);
    if(st==BC_OK) {
        g->voided=bc_alloc(a,g->count*sizeof(*g->voided));
        if(!g->voided)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
        for(size_t i=0;st==BC_OK && i<g->count;i++)if(literal(g->records[i].type,"IFCRELVOIDSELEMENT")) {
            uint32_t owner=reference(arg(&g->records[i],4));
            if(owner)g->voided[g->void_count++]=owner;
        }
        if(st==BC_OK)qsort(g->voided,g->void_count,sizeof(*g->voided),id_order);
    }
    if(st==BC_OK)length_unit(g);
    if(st!=BC_OK){bi_ifc_geometry_close(g);return st;}*out=g;return BC_OK;
}
void bi_ifc_geometry_close(BiIfcGeometry *g) {
    if(!g)return;
    DpZipAllocator allocator={g->allocator,zip_allocate,zip_release};dz_release(&allocator,&g->zip);
    bc_free(g->allocator,g->voided);bc_free(g->allocator,g->records);bc_free(g->allocator,g);
}
static bool hash_bytes(EVP_MD_CTX *ctx,const void *bytes,size_t n) {
    unsigned char length[8];uint64_t value=n;
    for(size_t i=0;i<8;i++){length[7-i]=(unsigned char)(value&255u);value>>=8;}
    return EVP_DigestUpdate(ctx,length,8)==1 && EVP_DigestUpdate(ctx,bytes,n)==1;
}
static BcStatus fingerprint(BiIfcGeometry *g,StepRecord *r,unsigned depth,BcError *e) {
    if(!r || depth>=GEOMETRY_DEPTH || g->steps++>2000000u)return unsupported(e,"IFC_GEOMETRY_REFERENCE_LIMIT");
    if(r->hash_state==2)return BC_OK;
    if(r->hash_state==1)return unsupported(e,"IFC_GEOMETRY_REFERENCE_CYCLE");
    r->hash_state=1;EVP_MD_CTX *ctx=EVP_MD_CTX_new();if(!ctx)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    bool ok=EVP_DigestInit_ex(ctx,EVP_sha256(),NULL)==1 && hash_bytes(ctx,r->type.data,r->type.length);BcStatus st=BC_OK;
    size_t at=(size_t)(r->type.data-r->raw.data)+r->type.length;
    while(ok && st==BC_OK && at<r->raw.length) {
        char c=r->raw.data[at];if(space(c)){at++;continue;}
        if(c=='/' && at+1<r->raw.length && r->raw.data[at+1]=='*'){if(!comment(r->raw,&at))st=unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");continue;}
        size_t start=at;
        if(c=='\'' || c=='"'){if(!quoted(r->raw,&at))st=unsupported(e,"IFC_GEOMETRY_SOURCE_INVALID");else ok=hash_bytes(ctx,r->raw.data+start,at-start);continue;}
        if(c=='#') {
            at++;while(at<r->raw.length && r->raw.data[at]>='0' && r->raw.data[at]<='9')at++;
            StepRecord *target=find(g,reference((DpStepView){r->raw.data+start,at-start}));st=fingerprint(g,target,depth+1,e);
            if(st==BC_OK)ok=hash_bytes(ctx,"reference",9) && hash_bytes(ctx,target->hash,64);
            continue;
        }
        if((c>='0' && c<='9') || c=='+' || c=='-' || (c=='.' && at+1<r->raw.length && r->raw.data[at+1]>='0' && r->raw.data[at+1]<='9')) {
            at++;while(at<r->raw.length && ((r->raw.data[at]>='0' && r->raw.data[at]<='9') || r->raw.data[at]=='.' || r->raw.data[at]=='e' || r->raw.data[at]=='E' || r->raw.data[at]=='+' || r->raw.data[at]=='-'))at++;
            char normalized[BI_IFC_COORDINATE_BYTES];st=number(g->allocator,(DpStepView){r->raw.data+start,at-start},normalized,e);
            if(st==BC_OK)ok=hash_bytes(ctx,"number",6) && hash_bytes(ctx,normalized,strlen(normalized));
            continue;
        }
        ok=hash_bytes(ctx,&c,1);at++;
    }
    unsigned char digest[32];unsigned n=0;
    if(st==BC_OK && (!ok || EVP_DigestFinal_ex(ctx,digest,&n)!=1 || n!=32))st=bi_error(e,BC_INTERNAL_ERROR,"IFC_GEOMETRY_HASH_FAILURE");
    EVP_MD_CTX_free(ctx);
    if(st==BC_OK){for(size_t i=0;i<32;i++)(void)snprintf(r->hash+i*2,3,"%02x",digest[i]);r->hash_state=2;}
    else r->hash_state=0;
    return st;
}
static BcStatus context_origin(BiIfcGeometry *g,StepRecord *context,unsigned depth,
                               char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    if(!context || depth>=GEOMETRY_DEPTH)return unsupported(e,"IFC_GEOMETRY_CONTEXT_UNRESOLVED");
    if(literal(context->type,"IFCGEOMETRICREPRESENTATIONSUBCONTEXT"))return context_origin(g,link(g,context,6),depth+1,out,e);
    if(!literal(context->type,"IFCGEOMETRICREPRESENTATIONCONTEXT") || !literal(arg(context,2),"3") || !link(g,context,4))
        return unsupported(e,"IFC_GEOMETRY_CONTEXT_UNRESOLVED");
    return axis_placement(g,link(g,context,4),3,out,e);
}
static BcStatus optional_axis(BiIfcGeometry *g,StepRecord *r,size_t field,size_t dimensions,
                              char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    if(!literal(arg(r,field),"$") && !link(g,r,field))return unsupported(e,"IFC_GEOMETRY_PLACEMENT_UNRESOLVED");
    return axis_placement(g,link(g,r,field),dimensions,out,e);
}
static BcStatus shape_solid(BiIfcGeometry *g,StepRecord *element,BiIfcSolid *out,BcError *e) {
    if(!g->length_resolved || g->has_map_conversion)return unsupported(e,"IFC_GEOMETRY_COORDINATE_FRAME_UNRESOLVED");
    if(bsearch(&element->id,g->voided,g->void_count,sizeof(*g->voided),id_order))
        return unsupported(e,"IFC_GEOMETRY_OPENINGS_UNRESOLVED");
    StepRecord *product_shape=link(g,element,6); /* IfcProduct.ObjectPlacement is argument 5. */
    if(!product_shape || !literal(product_shape->type,"IFCPRODUCTDEFINITIONSHAPE"))return unsupported(e,"IFC_GEOMETRY_BODY_UNRESOLVED");
    uint32_t reps[32],items[32];size_t rep_count=0,item_count=0;
    if(!ref_list(arg(product_shape,2),reps,32,&rep_count))return unsupported(e,"IFC_GEOMETRY_BODY_UNRESOLVED");
    StepRecord *solid=NULL,*body_context=NULL;
    for(size_t i=0;i<rep_count;i++) {
        StepRecord *rep=find(g,reps[i]);
        if(!rep || !literal(rep->type,"IFCSHAPEREPRESENTATION") || !literal(arg(rep,1),"'Body'"))continue;
        if(solid || !literal(arg(rep,2),"'SweptSolid'") || !ref_list(arg(rep,3),items,32,&item_count) || item_count!=1)
            return unsupported(e,"IFC_GEOMETRY_BODY_UNRESOLVED");
        solid=find(g,items[0]);
        body_context=link(g,rep,0);
    }
    if(!solid || !literal(solid->type,"IFCEXTRUDEDAREASOLID"))return unsupported(e,"IFC_GEOMETRY_FULL_RECTANGULAR_SOLID_REQUIRED");
    StepRecord *profile=link(g,solid,0);
    if(!profile || !literal(profile->type,"IFCRECTANGLEPROFILEDEF") || !literal(arg(profile,0),".AREA."))return unsupported(e,"IFC_GEOMETRY_FULL_RECTANGULAR_SOLID_REQUIRED");
    char local[3][BI_IFC_COORDINATE_BYTES],world[3][BI_IFC_COORDINATE_BYTES],position[3][BI_IFC_COORDINATE_BYTES],profile_position[3][BI_IFC_COORDINATE_BYTES],sizes[3][BI_IFC_COORDINATE_BYTES];
    if(!literal(arg(element,5),"$") && !link(g,element,5))return unsupported(e,"IFC_GEOMETRY_PLACEMENT_UNRESOLVED");
    BcStatus st=local_placement(g,link(g,element,5),0,local,e);
    if(st==BC_OK)st=context_origin(g,body_context,0,world,e);
    if(st==BC_OK)st=optional_axis(g,solid,1,3,position,e);
    if(st==BC_OK)st=optional_axis(g,profile,2,2,profile_position,e);
    if(st==BC_OK)st=positive_axis(g,link(g,solid,2),3,2,e);
    if(st==BC_OK)st=number(g->allocator,arg(profile,3),sizes[0],e);
    if(st==BC_OK)st=number(g->allocator,arg(profile,4),sizes[1],e);
    if(st==BC_OK)st=number(g->allocator,arg(solid,3),sizes[2],e);
    for(size_t i=0;st==BC_OK && i<3;i++) {
        if(compare(sizes[i],"0",e)<=0){st=unsupported(e,"IFC_GEOMETRY_POSITIVE_SOLID_REQUIRED");break;}
        char origin[BI_IFC_COORDINATE_BYTES],half[BI_IFC_COORDINATE_BYTES],start[BI_IFC_COORDINATE_BYTES],end[BI_IFC_COORDINATE_BYTES];
        st=op(g->allocator,BC_DECIMAL_ADD,local[i],position[i],origin,e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,origin,world[i],origin,e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,origin,profile_position[i],origin,e);
        if(st==BC_OK && i<2)st=op(g->allocator,BC_DECIMAL_DIVIDE,sizes[i],"2",half,e);else memcpy(half,"0",2);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_SUBTRACT,origin,half,start,e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,start,sizes[i],end,e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,start,g->length_scale,out->minimum[i],e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,end,g->length_scale,out->maximum[i],e);
        if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,sizes[i],g->length_scale,sizes[i],e);
    }
    if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,sizes[0],sizes[1],out->volume,e);
    if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,out->volume,sizes[2],out->volume,e);
    return st;
}
BcStatus bi_ifc_geometry_solid(BiIfcGeometry *g,uint32_t id,BiIfcSolid *out,BcError *e) {
    if(out)*out=(BiIfcSolid){0};
    if(!g || !out || !id)return unsupported(e,"IFC_GEOMETRY_ARGUMENT");
    StepRecord *element=find(g,id);if(!element)return unsupported(e,"IFC_GEOMETRY_ELEMENT_NOT_FOUND");
    StepRecord *placement=link(g,element,5),*representation=link(g,element,6);g->steps=0;
    BcStatus st=representation?fingerprint(g,representation,0,e):BC_OK;
    if(st==BC_OK && placement)st=fingerprint(g,placement,0,e);
    if(st==BC_OK) {
        char data[512];int n=snprintf(data,sizeof(data),"ifc-source-geometry-v1:%s:%s:%s",representation?representation->hash:"$",placement?placement->hash:"$",g->length_resolved?g->length_scale:"unresolved-unit");
        if(n<0 || (size_t)n>=sizeof(data))st=bi_error(e,BC_RESOURCE_LIMIT,"IFC_GEOMETRY_HASH_LIMIT");
        else st=bc_sha256(data,(size_t)n,out->geometry_hash,e);
        out->fingerprint_known=st==BC_OK;
    }
    if(st==BC_OUT_OF_MEMORY || st==BC_RESOURCE_LIMIT || st==BC_INTERNAL_ERROR)return st;
    if(st!=BC_OK){(void)snprintf(out->reason,sizeof(out->reason),"%s",e?e->code:"IFC_GEOMETRY_UNRESOLVED");if(e)*e=(BcError){0};return BC_OK;}
    if(!g->length_resolved || g->has_map_conversion || bsearch(&id,g->voided,g->void_count,sizeof(*g->voided),id_order)) {
        out->fingerprint_known=false;out->geometry_hash[0]='\0';
        (void)snprintf(out->reason,sizeof(out->reason),"%s",!g->length_resolved?"IFC_GEOMETRY_LENGTH_UNIT_UNRESOLVED":g->has_map_conversion?"IFC_GEOMETRY_MAP_CONVERSION_UNRESOLVED":"IFC_GEOMETRY_OPENING_CLOSURE_UNRESOLVED");
        return BC_OK;
    }
    st=shape_solid(g,element,out,e);
    if(st==BC_OK){out->solid_verified=true;return BC_OK;}
    if(st==BC_OUT_OF_MEMORY || st==BC_RESOURCE_LIMIT || st==BC_INTERNAL_ERROR)return st;
    (void)snprintf(out->reason,sizeof(out->reason),"%s",e?e->code:"IFC_GEOMETRY_UNRESOLVED");if(e)*e=(BcError){0};return BC_OK;
}
BcStringView bi_ifc_geometry_step_source(const BiIfcGeometry *g) {
    return g?g->source:(BcStringView){0};
}
size_t bi_ifc_geometry_record_count(const BiIfcGeometry *g) {return g?g->count:0;}
uint32_t bi_ifc_geometry_record_id(const BiIfcGeometry *g,size_t index) {return g && index<g->count?g->records[index].id:0;}
BcStringView bi_ifc_geometry_record_type(BiIfcGeometry *g,uint32_t id) {
    StepRecord *r=g?find(g,id):NULL;return r?(BcStringView){r->type.data,r->type.length}:(BcStringView){0};
}
BcStringView bi_ifc_geometry_record_source(BiIfcGeometry *g,uint32_t id) {
    StepRecord *r=g?find(g,id):NULL;return r?(BcStringView){r->raw.data,r->raw.length}:(BcStringView){0};
}
BcStringView bi_ifc_geometry_record_argument(BiIfcGeometry *g,uint32_t id,size_t index) {
    StepRecord *r=g?find(g,id):NULL;DpStepView v=arg(r,index);return (BcStringView){v.data,v.length};
}
BcStatus bi_ifc_geometry_name(BiIfcGeometry *g,uint32_t id,BcString *out,BcError *e) {
    if(out)*out=(BcString){0};
    if(!g || !out)return unsupported(e,"IFC_GEOMETRY_ARGUMENT");
    StepRecord *element=find(g,id);DpStepView name=arg(element,2);
    if(name.length<2 || name.data[0]!='\'')return BC_OK;
    char *text=bc_alloc(g->allocator,name.length);
    if(!text)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    size_t n=0;
    for(size_t i=1;i+1<name.length;i++) {
        text[n++]=name.data[i];
        if(name.data[i]=='\'' && i+2<name.length && name.data[i+1]=='\'')i++;
    }
    text[n]='\0';*out=(BcString){text,n,g->allocator};return BC_OK;
}
BcStatus bi_ifc_geometry_partition(BcAllocator *a,const BiIfcSolid *whole,const BiIfcSolid *pieces,size_t n,BcError *e) {
    if(!a || !whole || !pieces || n<2 || n>256)return unsupported(e,"IFC_PARTITION_ARGUMENT");
    if(!whole->solid_verified)return unsupported(e,"IFC_PARTITION_FULL_SOLID_REQUIRED");
    char total[BI_IFC_COORDINATE_BYTES]="0";BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<n;i++) {
        if(!pieces[i].solid_verified)return unsupported(e,"IFC_PARTITION_FULL_SOLID_REQUIRED");
        for(size_t axis=0;axis<3;axis++)
            if(compare(pieces[i].minimum[axis],whole->minimum[axis],e)<0 || compare(pieces[i].maximum[axis],whole->maximum[axis],e)>0)
                return unsupported(e,"IFC_PARTITION_OUTSIDE_SOURCE_SCOPE");
        for(size_t j=0;j<i;j++) {
            bool overlap=true;
            for(size_t axis=0;axis<3;axis++)if(compare(pieces[i].minimum[axis],pieces[j].maximum[axis],e)>=0 || compare(pieces[j].minimum[axis],pieces[i].maximum[axis],e)>=0)overlap=false;
            if(overlap)return unsupported(e,"IFC_PARTITION_OVERLAPPING_INTERIORS");
        }
        st=op(a,BC_DECIMAL_ADD,total,pieces[i].volume,total,e);
    }
    if(st==BC_OK && compare(total,whole->volume,e))st=unsupported(e,"IFC_PARTITION_INCOMPLETE_SOURCE_SCOPE");
    return st;
}
