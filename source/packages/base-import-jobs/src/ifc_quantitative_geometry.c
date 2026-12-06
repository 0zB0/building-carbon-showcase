#include "ifc_quantitative_geometry.h"
#include "internal.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct IqGeometry {
    BcAllocator *allocator;
    BiIfcGeometry *step;
    char length_scale[BI_IFC_COORDINATE_BYTES];
    bool units_known, map_known, georeferenced;
    uint32_t map_context;
};
static BcStatus invalid(BcError *e,const char *code) {return bi_error(e,BC_INVALID_INPUT,code);}
static bool fatal(BcStatus st) {return st==BC_OUT_OF_MEMORY || st==BC_RESOURCE_LIMIT || st==BC_INTERNAL_ERROR;}
static bool eq(BcStringView s,const char *v) {return s.data && s.len==strlen(v) && !memcmp(s.data,v,s.len);}
static BcStringView arg(IqGeometry *g,uint32_t id,size_t i) {return bi_ifc_geometry_record_argument(g->step,id,i);}
static bool type(IqGeometry *g,uint32_t id,const char *name) {return eq(bi_ifc_geometry_record_type(g->step,id),name);}
static bool ws(char c) {return c==' ' || c=='\r' || c=='\n' || c=='\t';}
static uint32_t ref(BcStringView s) {
    if(!s.data || s.len<2 || *s.data!='#')return 0;
    uint32_t n=0;
    for(size_t i=1;i<s.len;i++) {unsigned c=(unsigned char)s.data[i];if(c<'0' || c>'9' || n>(UINT32_MAX-(c-'0'))/10u)return 0;n=n*10u+c-'0';}
    return n;
}
static bool ids(BcStringView s,uint32_t *out,size_t limit,size_t *count) {
    *count=0;if(!s.data || s.len<2 || s.data[0]!='(' || s.data[s.len-1]!=')')return false;
    size_t at=1;
    while(at<s.len-1) {
        while(at<s.len-1 && ws(s.data[at]))at++;
        size_t start=at;if(at>=s.len-1 || s.data[at++]!='#')return false;
        while(at<s.len-1 && s.data[at]>='0' && s.data[at]<='9')at++;
        uint32_t id=ref((BcStringView){s.data+start,at-start});if(!id || *count==limit)return false;out[(*count)++]=id;
        while(at<s.len-1 && ws(s.data[at]))at++;
        if(at==s.len-1)break;
        if(s.data[at++]!=',')return false;
    }
    return true;
}
static BcStatus number(BcAllocator *a,BcStringView raw,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    BcString v={0};BcStatus st=bc_decimal_normalize_number(a,raw,&v,e);
    if(st==BC_OK && v.len>=BI_IFC_COORDINATE_BYTES)st=invalid(e,"IFC_QUANTITATIVE_NUMBER_LIMIT");
    if(st==BC_OK)memcpy(out,v.data,v.len+1);
    bc_string_free(&v);return st;
}
static BcStatus op(BcAllocator *a,BcDecimalOperation operation,const char *left,const char *right,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    BcString result={0};uint32_t flags=0;
    BcStatus st=bc_decimal_calculate(a,operation,BC_DECIMAL_STRICT_V1,(BcStringView){left,strlen(left)},(BcStringView){right,strlen(right)},&result,&flags,e);
    if(st==BC_OK && (flags || result.len>=BI_IFC_COORDINATE_BYTES))st=invalid(e,"IFC_QUANTITATIVE_EXACT_PRECISION");
    if(st==BC_OK)memcpy(out,result.data,result.len+1);
    bc_string_free(&result);return st;
}
static int cmp(const char *a,const char *b) {int n=0;(void)bc_decimal_compare_numbers((BcStringView){a,strlen(a)},(BcStringView){b,strlen(b)},&n,NULL);return n;}
static BcStatus tuple(IqGeometry *g,BcStringView raw,size_t dimensions,char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    for(size_t i=0;i<3;i++)memcpy(out[i],"0",2);
    if(!raw.data || raw.len<3 || raw.data[0]!='(' || raw.data[raw.len-1]!=')')return invalid(e,"IFC_QUANTITATIVE_VECTOR");
    size_t start=1,n=0;BcStatus st=BC_OK;
    for(size_t i=1;st==BC_OK && i<raw.len;i++)if(raw.data[i]==',' || raw.data[i]==')') {
        size_t end=i;while(start<end && ws(raw.data[start]))start++;while(end>start && ws(raw.data[end-1]))end--;
        if(n>=dimensions || start==end)return invalid(e,"IFC_QUANTITATIVE_VECTOR");
        st=number(g->allocator,(BcStringView){raw.data+start,end-start},out[n++],e);start=i+1;
    }
    return st==BC_OK && n!=dimensions?invalid(e,"IFC_QUANTITATIVE_VECTOR"):st;
}
static void identity(IqTransform *t) {
    memset(t,0,sizeof(*t));for(size_t i=0;i<3;i++){t->axis[i][i]=1;memcpy(t->offset[i],"0",2);}
}
static BcStatus direction(IqGeometry *g,uint32_t id,size_t dimensions,int out[3],BcError *e) {
    if(!type(g,id,"IFCDIRECTION"))return invalid(e,"IFC_QUANTITATIVE_DIRECTION");
    char values[3][BI_IFC_COORDINATE_BYTES];BcStatus st=tuple(g,arg(g,id,0),dimensions,values,e);size_t nonzero=0;
    for(size_t i=0;st==BC_OK && i<3;i++){out[i]=cmp(values[i],"0");if(out[i])nonzero++;}
    if(st==BC_OK && nonzero!=1)st=invalid(e,"IFC_QUANTITATIVE_ROTATION_OUTSIDE_ORTHOGONAL_PROFILE");
    return st;
}
static BcStatus placement(IqGeometry *g,uint32_t id,size_t dimensions,IqTransform *out,BcError *e) {
    identity(out);if(!id)return BC_OK;
    if(!type(g,id,dimensions==3?"IFCAXIS2PLACEMENT3D":"IFCAXIS2PLACEMENT2D"))return invalid(e,"IFC_QUANTITATIVE_AXIS_PLACEMENT");
    uint32_t point=ref(arg(g,id,0));if(!type(g,point,"IFCCARTESIANPOINT"))return invalid(e,"IFC_QUANTITATIVE_POINT");
    BcStatus st=tuple(g,arg(g,point,0),dimensions,out->offset,e);int x[3]={1,0,0},z[3]={0,0,1};
    if(st==BC_OK && dimensions==3 && !eq(arg(g,id,1),"$"))st=direction(g,ref(arg(g,id,1)),3,z,e);
    if(st==BC_OK && !eq(arg(g,id,dimensions==3?2:1),"$"))st=direction(g,ref(arg(g,id,dimensions==3?2:1)),dimensions,x,e);
    if(st==BC_OK && x[0]*z[0]+x[1]*z[1]+x[2]*z[2])st=invalid(e,"IFC_QUANTITATIVE_NONORTHOGONAL_PLACEMENT");
    int y[3]={z[1]*x[2]-z[2]*x[1],z[2]*x[0]-z[0]*x[2],z[0]*x[1]-z[1]*x[0]};
    for(size_t i=0;i<3;i++){out->axis[i][0]=x[i];out->axis[i][1]=y[i];out->axis[i][2]=z[i];}
    return st;
}
static BcStatus transform_point(IqGeometry *g,const IqTransform *t,const char in[3][BI_IFC_COORDINATE_BYTES],char out[3][BI_IFC_COORDINATE_BYTES],BcError *e) {
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<3;i++) {
        memcpy(out[i],t->offset[i],strlen(t->offset[i])+1);
        for(size_t j=0;st==BC_OK && j<3;j++)if(t->axis[i][j])st=op(g->allocator,t->axis[i][j]>0?BC_DECIMAL_ADD:BC_DECIMAL_SUBTRACT,out[i],in[j],out[i],e);
    }
    return st;
}
static BcStatus compose(IqGeometry *g,const IqTransform *a,const IqTransform *b,IqTransform *out,BcError *e) {
    IqTransform result;identity(&result);
    for(size_t i=0;i<3;i++)for(size_t j=0;j<3;j++){result.axis[i][j]=0;for(size_t k=0;k<3;k++)result.axis[i][j]+=a->axis[i][k]*b->axis[k][j];}
    BcStatus st=transform_point(g,a,b->offset,result.offset,e);if(st==BC_OK)*out=result;return st;
}
static BcStatus local(IqGeometry *g,uint32_t id,unsigned depth,IqTransform *out,BcError *e) {
    identity(out);if(!id)return BC_OK;
    if(depth>=64 || !type(g,id,"IFCLOCALPLACEMENT"))return invalid(e,"IFC_QUANTITATIVE_LOCAL_PLACEMENT");
    IqTransform parent,relative;BcStatus st=local(g,ref(arg(g,id,0)),depth+1,&parent,e);
    if(st==BC_OK && !ref(arg(g,id,1)))st=invalid(e,"IFC_QUANTITATIVE_RELATIVE_PLACEMENT_REQUIRED");
    if(st==BC_OK)st=placement(g,ref(arg(g,id,1)),3,&relative,e);
    return st==BC_OK?compose(g,&parent,&relative,out,e):st;
}
static BcStatus context(IqGeometry *g,uint32_t id,unsigned depth,IqTransform *out,BcError *e) {
    if(depth>=64)return invalid(e,"IFC_QUANTITATIVE_CONTEXT_CYCLE");
    if(type(g,id,"IFCGEOMETRICREPRESENTATIONSUBCONTEXT"))return context(g,ref(arg(g,id,6)),depth+1,out,e);
    if(!type(g,id,"IFCGEOMETRICREPRESENTATIONCONTEXT"))return invalid(e,"IFC_QUANTITATIVE_CONTEXT");
    if(g->georeferenced && id!=g->map_context)return invalid(e,"IFC_QUANTITATIVE_MAP_CONTEXT_MISMATCH");
    return placement(g,ref(arg(g,id,4)),3,out,e);
}
static BcStatus box_transform(IqGeometry *g,const IqTransform *t,const IqBox *box,IqBox *out,BcError *e) {
    char a[3][BI_IFC_COORDINATE_BYTES],b[3][BI_IFC_COORDINATE_BYTES];BcStatus st=transform_point(g,t,box->minimum,a,e);
    if(st==BC_OK)st=transform_point(g,t,box->maximum,b,e);
    if(st==BC_OK)for(size_t i=0;i<3;i++) {const char *lo=cmp(a[i],b[i])<0?a[i]:b[i],*hi=cmp(a[i],b[i])<0?b[i]:a[i];memcpy(out->minimum[i],lo,strlen(lo)+1);memcpy(out->maximum[i],hi,strlen(hi)+1);}
    out->item_id=box->item_id;return st;
}
static BcStatus prefix_scale(IqGeometry *g,uint32_t id,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    if(!type(g,id,"IFCSIUNIT") || !eq(arg(g,id,1),".LENGTHUNIT.") || !eq(arg(g,id,3),".METRE."))return invalid(e,"IFC_QUANTITATIVE_LENGTH_UNIT");
    static const char *prefixes[]={".ATTO.",".FEMTO.",".PICO.",".NANO.",".MICRO.",".MILLI.",".CENTI.",".DECI.","$",".DECA.",".HECTO.",".KILO.",".MEGA.",".GIGA.",".TERA.",".PETA.",".EXA."};
    static const int exponents[]={-18,-15,-12,-9,-6,-3,-2,-1,0,1,2,3,6,9,12,15,18};
    for(size_t i=0;i<sizeof(prefixes)/sizeof(prefixes[0]);i++)if(eq(arg(g,id,2),prefixes[i])) {char raw[32];int n=snprintf(raw,sizeof(raw),"1e%d",exponents[i]);return number(g->allocator,(BcStringView){raw,(size_t)n},out,e);}
    return invalid(e,"IFC_QUANTITATIVE_LENGTH_PREFIX");
}
static BcStatus units(IqGeometry *g,BcError *e) {
    uint32_t project=0;size_t n=bi_ifc_geometry_record_count(g->step);
    for(size_t i=0;i<n;i++){uint32_t id=bi_ifc_geometry_record_id(g->step,i);if(type(g,id,"IFCPROJECT")){if(project)return invalid(e,"IFC_QUANTITATIVE_PROJECT_UNITS_AMBIGUOUS");project=id;}}
    uint32_t assignment=ref(arg(g,project,8)),list[128];size_t count=0,found=0;
    if(!type(g,assignment,"IFCUNITASSIGNMENT") || !ids(arg(g,assignment,0),list,128,&count))return invalid(e,"IFC_QUANTITATIVE_UNIT_ASSIGNMENT");
    BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<count;i++)if(eq(arg(g,list[i],1),".LENGTHUNIT.")){found++;st=prefix_scale(g,list[i],g->length_scale,e);}
    if(st==BC_OK && found!=1)st=invalid(e,"IFC_QUANTITATIVE_PROJECT_LENGTH_UNIT_AMBIGUOUS");
    g->units_known=st==BC_OK;return st;
}
static BcStatus map(IqGeometry *g,BcError *e) {
    uint32_t conversion=0;size_t n=bi_ifc_geometry_record_count(g->step);g->map_known=false;
    for(size_t i=0;i<n;i++){uint32_t id=bi_ifc_geometry_record_id(g->step,i);if(type(g,id,"IFCMAPCONVERSION")){if(conversion)return invalid(e,"IFC_QUANTITATIVE_MULTIPLE_MAP_CONVERSIONS");conversion=id;}}
    if(!conversion){g->map_known=true;return BC_OK;}
    g->georeferenced=true;g->map_context=ref(arg(g,conversion,0));uint32_t target=ref(arg(g,conversion,1));
    if(!type(g,g->map_context,"IFCGEOMETRICREPRESENTATIONCONTEXT") || !type(g,target,"IFCPROJECTEDCRS"))return invalid(e,"IFC_QUANTITATIVE_MAP_CRS");
    char target_scale[BI_IFC_COORDINATE_BYTES],scale[BI_IFC_COORDINATE_BYTES],combined[BI_IFC_COORDINATE_BYTES],coordinates[BI_IFC_COORDINATE_BYTES];
    BcStatus st=prefix_scale(g,ref(arg(g,target,6)),target_scale,e);
    for(size_t i=2;st==BC_OK && i<=4;i++)st=number(g->allocator,arg(g,conversion,i),coordinates,e);
    if(st==BC_OK) {if(eq(arg(g,conversion,7),"$"))memcpy(scale,"1",2);else st=number(g->allocator,arg(g,conversion,7),scale,e);}
    if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,scale,target_scale,combined,e);
    if(st==BC_OK && strcmp(combined,g->length_scale))st=invalid(e,"IFC_QUANTITATIVE_MAP_PHYSICAL_SCALE_MISMATCH");
    char x[BI_IFC_COORDINATE_BYTES],y[BI_IFC_COORDINATE_BYTES];
    if(st==BC_OK) {if(eq(arg(g,conversion,5),"$"))memcpy(x,"1",2);else st=number(g->allocator,arg(g,conversion,5),x,e);}
    if(st==BC_OK) {if(eq(arg(g,conversion,6),"$"))memcpy(y,"0",2);else st=number(g->allocator,arg(g,conversion,6),y,e);}
    if(st==BC_OK && (!strcmp(x,"0")==!strcmp(y,"0")))st=invalid(e,"IFC_QUANTITATIVE_MAP_ROTATION_OUTSIDE_ORTHOGONAL_PROFILE");
    g->map_known=st==BC_OK;return st;
}
BcStatus iq_geometry_open(BcAllocator *a,BcStringView bytes,IqGeometry **out,BcError *e) {
    if(out)*out=NULL;
    if(!a || !out)return invalid(e,"IFC_QUANTITATIVE_ARGUMENT");
    IqGeometry *g=bc_alloc(a,sizeof(*g));if(!g)return bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    memset(g,0,sizeof(*g));g->allocator=a;BcStatus st=bi_ifc_geometry_open(a,bytes,&g->step,e);
    if(st==BC_OK){st=units(g,e);if(!fatal(st)){if(e)*e=(BcError){0};st=BC_OK;}}
    if(st==BC_OK && g->units_known){st=map(g,e);if(!fatal(st)){if(e)*e=(BcError){0};st=BC_OK;}}
    if(st!=BC_OK){iq_geometry_close(g);return st;}*out=g;return BC_OK;
}
void iq_geometry_close(IqGeometry *g) {if(g){BcAllocator *a=g->allocator;bi_ifc_geometry_close(g->step);bc_free(a,g);}}
BiIfcGeometry *iq_geometry_step(IqGeometry *g) {return g?g->step:NULL;}
const char *iq_geometry_georeference_state(const IqGeometry *g) {return !g || !g->map_known?"unknown":g->georeferenced?"georeferenced":"local";}
const char *iq_geometry_coordinate_mode(const IqGeometry *g) {return g && g->georeferenced?"recentered":"local";}
BcStatus iq_geometry_scale_length(IqGeometry *g,BcStringView raw,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    if(!g || !g->units_known)return invalid(e,"IFC_QUANTITATIVE_LENGTH_UNIT_UNRESOLVED");
    char value[BI_IFC_COORDINATE_BYTES];BcStatus st=number(g->allocator,raw,value,e);return st==BC_OK?op(g->allocator,BC_DECIMAL_MULTIPLY,value,g->length_scale,out,e):st;
}
BcStatus iq_geometry_box_volume(BcAllocator *a,const IqBox *box,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    memcpy(out,"1",2);BcStatus st=BC_OK;char side[BI_IFC_COORDINATE_BYTES];
    for(size_t i=0;st==BC_OK && i<3;i++){st=op(a,BC_DECIMAL_SUBTRACT,box->maximum[i],box->minimum[i],side,e);if(st==BC_OK && cmp(side,"0")<=0)st=invalid(e,"IFC_QUANTITATIVE_POSITIVE_FILLED_SOLID_REQUIRED");if(st==BC_OK)st=op(a,BC_DECIMAL_MULTIPLY,out,side,out,e);}return st;
}
BcStatus iq_geometry_intersection(BcAllocator *a,const IqBox *left,const IqBox *right,IqBox *out,bool *intersects,BcError *e) {
    (void)a;(void)e;*intersects=true;*out=*left;
    for(size_t i=0;i<3;i++){const char *lo=cmp(left->minimum[i],right->minimum[i])>0?left->minimum[i]:right->minimum[i],*hi=cmp(left->maximum[i],right->maximum[i])<0?left->maximum[i]:right->maximum[i];memcpy(out->minimum[i],lo,strlen(lo)+1);memcpy(out->maximum[i],hi,strlen(hi)+1);if(cmp(lo,hi)>=0)*intersects=false;}return BC_OK;
}
static BcStatus solid(IqGeometry *g,uint32_t id,const IqTransform *product,IqBox *out,BcError *e) {
    if(!type(g,id,"IFCEXTRUDEDAREASOLID"))return invalid(e,"IFC_QUANTITATIVE_FILLED_RECTANGULAR_SOLID_REQUIRED");
    uint32_t profile=ref(arg(g,id,0));if(!type(g,profile,"IFCRECTANGLEPROFILEDEF") || !eq(arg(g,profile,0),".AREA."))return invalid(e,"IFC_QUANTITATIVE_FILLED_RECTANGULAR_PROFILE_REQUIRED");
    char sizes[3][BI_IFC_COORDINATE_BYTES];BcStatus st=number(g->allocator,arg(g,profile,3),sizes[0],e);
    if(st==BC_OK)st=number(g->allocator,arg(g,profile,4),sizes[1],e);
    if(st==BC_OK)st=number(g->allocator,arg(g,id,3),sizes[2],e);
    for(size_t i=0;st==BC_OK && i<3;i++)if(cmp(sizes[i],"0")<=0)st=invalid(e,"IFC_QUANTITATIVE_POSITIVE_SOLID_DIMENSIONS");
    int extrusion[3]={0};if(st==BC_OK)st=direction(g,ref(arg(g,id,2)),3,extrusion,e);
    if(st==BC_OK && (extrusion[0] || extrusion[1] || !extrusion[2]))st=invalid(e,"IFC_QUANTITATIVE_OBLIQUE_EXTRUSION_UNSUPPORTED");
    IqTransform placement3,placement2,body;identity(&placement3);identity(&placement2);identity(&body);
    if(st==BC_OK)st=placement(g,ref(arg(g,id,1)),3,&placement3,e);
    if(st==BC_OK)st=placement(g,ref(arg(g,profile,2)),2,&placement2,e);
    if(st==BC_OK)st=compose(g,&placement3,&placement2,&body,e);
    if(st==BC_OK)st=compose(g,product,&body,&body,e);
    IqBox local_box={.item_id=id};char half[BI_IFC_COORDINATE_BYTES];
    for(size_t i=0;st==BC_OK && i<3;i++)if(i<2){st=op(g->allocator,BC_DECIMAL_DIVIDE,sizes[i],"2",half,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_SUBTRACT,"0",half,local_box.minimum[i],e);if(st==BC_OK)memcpy(local_box.maximum[i],half,strlen(half)+1);}else if(extrusion[2]>0){memcpy(local_box.minimum[i],"0",2);memcpy(local_box.maximum[i],sizes[i],strlen(sizes[i])+1);}else{st=op(g->allocator,BC_DECIMAL_SUBTRACT,"0",sizes[i],local_box.minimum[i],e);memcpy(local_box.maximum[i],"0",2);}
    if(st==BC_OK)st=box_transform(g,&body,&local_box,out,e);
    for(size_t i=0;st==BC_OK && i<3;i++){st=op(g->allocator,BC_DECIMAL_MULTIPLY,out->minimum[i],g->length_scale,out->minimum[i],e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,out->maximum[i],g->length_scale,out->maximum[i],e);}return st;
}
static BcStatus body(IqGeometry *g,uint32_t product,IqBox *boxes,size_t *count,IqTransform *frame,BcError *e) {
    uint32_t shape=ref(arg(g,product,6)),reps[IQ_SOLIDS];size_t nr=0;*count=0;
    if(!type(g,shape,"IFCPRODUCTDEFINITIONSHAPE") || !ids(arg(g,shape,2),reps,IQ_SOLIDS,&nr))return invalid(e,"IFC_QUANTITATIVE_PRODUCT_BODY_MISSING");
    uint32_t chosen=0;for(size_t i=0;i<nr;i++)if(eq(arg(g,reps[i],1),"'Body'")){if(chosen)return invalid(e,"IFC_QUANTITATIVE_BODY_AMBIGUOUS");chosen=reps[i];}
    if(!chosen || !type(g,chosen,"IFCSHAPEREPRESENTATION"))return invalid(e,"IFC_QUANTITATIVE_BODY_MISSING");
    IqTransform placement_value,world;BcStatus st=local(g,ref(arg(g,product,5)),0,&placement_value,e);if(st==BC_OK)st=context(g,ref(arg(g,chosen,0)),0,&world,e);if(st==BC_OK)st=compose(g,&world,&placement_value,frame,e);
    uint32_t items[IQ_SOLIDS];size_t ni=0;if(st==BC_OK && !ids(arg(g,chosen,3),items,IQ_SOLIDS,&ni))st=invalid(e,"IFC_QUANTITATIVE_BODY_ITEM_LIMIT");
    for(size_t i=0;st==BC_OK && i<ni;i++){st=solid(g,items[i],frame,boxes+i,e);if(st==BC_OK)(*count)++;}
    for(size_t i=0;st==BC_OK && i<*count;i++)for(size_t j=0;st==BC_OK && j<i;j++){IqBox overlap;bool inside=false;st=iq_geometry_intersection(g->allocator,boxes+i,boxes+j,&overlap,&inside,e);if(st==BC_OK && inside)st=invalid(e,"IFC_QUANTITATIVE_SOLID_INTERIORS_OVERLAP");}
    if(st==BC_OK && !*count)st=invalid(e,"IFC_QUANTITATIVE_EMPTY_SOLID");
    return st;
}
static BcStatus subtract(IqGeometry *g,const IqBox *original,const IqBox *cut,IqBox *out,size_t *count,BcError *e) {
    IqBox intersection;bool inside=false;BcStatus st=iq_geometry_intersection(g->allocator,original,cut,&intersection,&inside,e);if(st!=BC_OK)return st;
    if(!inside){if(*count==IQ_SOLIDS)return invalid(e,"IFC_QUANTITATIVE_VOID_PARTITION_LIMIT");out[(*count)++]=*original;return BC_OK;}
    IqBox remainder=*original;
    for(size_t axis=0;axis<3;axis++) {
        if(cmp(remainder.minimum[axis],intersection.minimum[axis])<0){if(*count==IQ_SOLIDS)return invalid(e,"IFC_QUANTITATIVE_VOID_PARTITION_LIMIT");IqBox piece=remainder;memcpy(piece.maximum[axis],intersection.minimum[axis],strlen(intersection.minimum[axis])+1);out[(*count)++]=piece;memcpy(remainder.minimum[axis],intersection.minimum[axis],strlen(intersection.minimum[axis])+1);}
        if(cmp(remainder.maximum[axis],intersection.maximum[axis])>0){if(*count==IQ_SOLIDS)return invalid(e,"IFC_QUANTITATIVE_VOID_PARTITION_LIMIT");IqBox piece=remainder;memcpy(piece.minimum[axis],intersection.maximum[axis],strlen(intersection.maximum[axis])+1);out[(*count)++]=piece;memcpy(remainder.maximum[axis],intersection.maximum[axis],strlen(intersection.maximum[axis])+1);}
    }
    return BC_OK;
}
static BcStatus inverse_frame(IqGeometry *g,const IqTransform *source,IqTransform *out,BcError *e) {
    identity(out);char negative[3][BI_IFC_COORDINATE_BYTES];BcStatus st=BC_OK;
    for(size_t i=0;st==BC_OK && i<3;i++)st=op(g->allocator,BC_DECIMAL_MULTIPLY,source->offset[i],g->length_scale,negative[i],e);
    for(size_t i=0;i<3;i++)for(size_t j=0;j<3;j++)out->axis[i][j]=source->axis[j][i];
    for(size_t i=0;st==BC_OK && i<3;i++)for(size_t j=0;st==BC_OK && j<3;j++)if(out->axis[i][j])st=op(g->allocator,out->axis[i][j]>0?BC_DECIMAL_SUBTRACT:BC_DECIMAL_ADD,"0",negative[j],out->offset[i],e);
    return st;
}
BcStatus iq_geometry_local_boxes(IqGeometry *g,const IqShape *shape,bool net,IqBox out[IQ_SOLIDS],size_t *count,BcError *e) {
    *count=net?shape->net_count:shape->gross_count;const IqBox *in=net?shape->net:shape->gross;IqTransform inverse;BcStatus st=inverse_frame(g,&shape->product_transform,&inverse,e);
    for(size_t i=0;st==BC_OK && i<*count;i++)st=box_transform(g,&inverse,in+i,out+i,e);
    return st;
}
static int decimal_order(const void *a,const void *b) {return cmp(*(const char *const *)a,*(const char *const *)b);}
static BcStatus projection_area(IqGeometry *g,const IqBox *boxes,size_t count,size_t x,size_t y,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    const char *edges[2*IQ_SOLIDS];size_t n=0;for(size_t i=0;i<count;i++){edges[n++]=boxes[i].minimum[x];edges[n++]=boxes[i].maximum[x];}qsort(edges,n,sizeof(*edges),decimal_order);memcpy(out,"0",2);BcStatus st=BC_OK;
    for(size_t i=1;st==BC_OK && i<n;i++)if(cmp(edges[i-1],edges[i])<0) {
        const char *ys[2*IQ_SOLIDS];size_t yn=0;for(size_t j=0;j<count;j++)if(cmp(boxes[j].minimum[x],edges[i-1])<=0 && cmp(boxes[j].maximum[x],edges[i])>=0){ys[yn++]=boxes[j].minimum[y];ys[yn++]=boxes[j].maximum[y];}qsort(ys,yn,sizeof(*ys),decimal_order);
        char width[BI_IFC_COORDINATE_BYTES],height[BI_IFC_COORDINATE_BYTES],area[BI_IFC_COORDINATE_BYTES];st=op(g->allocator,BC_DECIMAL_SUBTRACT,edges[i],edges[i-1],width,e);
        for(size_t k=1;st==BC_OK && k<yn;k++)if(cmp(ys[k-1],ys[k])<0) {
            bool covered=false;for(size_t j=0;!covered && j<count;j++)covered=cmp(boxes[j].minimum[x],edges[i-1])<=0 && cmp(boxes[j].maximum[x],edges[i])>=0 && cmp(boxes[j].minimum[y],ys[k-1])<=0 && cmp(boxes[j].maximum[y],ys[k])>=0;
            if(covered){st=op(g->allocator,BC_DECIMAL_SUBTRACT,ys[k],ys[k-1],height,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,width,height,area,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,out,area,out,e);}
        }
    }
    return st;
}
static BcStatus surface_area(IqGeometry *g,const IqBox *boxes,size_t n,char out[BI_IFC_COORDINATE_BYTES],BcError *e) {
    memcpy(out,"0",2);BcStatus st=BC_OK;char lengths[3][BI_IFC_COORDINATE_BYTES],area[BI_IFC_COORDINATE_BYTES],twice[BI_IFC_COORDINATE_BYTES];
    for(size_t i=0;st==BC_OK && i<n;i++) {
        for(size_t j=0;st==BC_OK && j<3;j++)st=op(g->allocator,BC_DECIMAL_SUBTRACT,boxes[i].maximum[j],boxes[i].minimum[j],lengths[j],e);
        for(size_t axis=0;st==BC_OK && axis<3;axis++){st=op(g->allocator,BC_DECIMAL_MULTIPLY,lengths[(axis+1)%3],lengths[(axis+2)%3],area,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,area,"2",twice,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,out,twice,out,e);}
        for(size_t j=0;st==BC_OK && j<i;j++)for(size_t axis=0;st==BC_OK && axis<3;axis++)if(!cmp(boxes[i].minimum[axis],boxes[j].maximum[axis]) || !cmp(boxes[i].maximum[axis],boxes[j].minimum[axis])) {
            bool overlap=true;memcpy(area,"1",2);
            for(size_t a=0;st==BC_OK && a<3;a++)if(a!=axis){const char *lo=cmp(boxes[i].minimum[a],boxes[j].minimum[a])>0?boxes[i].minimum[a]:boxes[j].minimum[a],*hi=cmp(boxes[i].maximum[a],boxes[j].maximum[a])<0?boxes[i].maximum[a]:boxes[j].maximum[a];if(cmp(lo,hi)>=0){overlap=false;break;}st=op(g->allocator,BC_DECIMAL_SUBTRACT,hi,lo,lengths[a],e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_MULTIPLY,area,lengths[a],area,e);}
            if(st==BC_OK && overlap){st=op(g->allocator,BC_DECIMAL_MULTIPLY,area,"2",twice,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_SUBTRACT,out,twice,out,e);}
        }
    }
    return st;
}
static BcStatus totals(IqGeometry *g,IqShape *shape,BcError *e) {
    memcpy(shape->gross_volume,"0",2);memcpy(shape->net_volume,"0",2);BcStatus st=BC_OK;char v[BI_IFC_COORDINATE_BYTES];
    for(size_t i=0;st==BC_OK && i<shape->gross_count;i++){st=iq_geometry_box_volume(g->allocator,shape->gross+i,v,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,shape->gross_volume,v,shape->gross_volume,e);}
    for(size_t i=0;st==BC_OK && i<shape->net_count;i++){st=iq_geometry_box_volume(g->allocator,shape->net+i,v,e);if(st==BC_OK)st=op(g->allocator,BC_DECIMAL_ADD,shape->net_volume,v,shape->net_volume,e);}
    IqBox *local_boxes=bc_alloc(g->allocator,sizeof(IqBox)*IQ_SOLIDS);if(!local_boxes && st==BC_OK)st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");size_t count=0;
    if(st==BC_OK)st=iq_geometry_local_boxes(g,shape,false,local_boxes,&count,e);
    if(st==BC_OK)st=projection_area(g,local_boxes,count,0,2,shape->gross_side_area,e);
    if(st==BC_OK)st=projection_area(g,local_boxes,count,0,1,shape->gross_footprint_area,e);
    if(st==BC_OK)st=iq_geometry_local_boxes(g,shape,true,local_boxes,&count,e);
    if(st==BC_OK)st=projection_area(g,local_boxes,count,0,2,shape->net_side_area,e);
    if(st==BC_OK)st=projection_area(g,local_boxes,count,0,1,shape->net_footprint_area,e);
    if(st==BC_OK)st=surface_area(g,shape->net,shape->net_count,shape->total_surface_area,e);
    bc_free(g->allocator,local_boxes);return st;
}
BcStatus iq_geometry_shape(IqGeometry *g,uint32_t product,IqShape *out,BcError *e) {
    if(!g || !out || !product)return invalid(e,"IFC_QUANTITATIVE_ARGUMENT");
    memset(out,0,sizeof(*out));out->georeferenced=g->georeferenced;
    BcStatus st=!g->units_known?invalid(e,"IFC_QUANTITATIVE_PROJECT_LENGTH_UNIT_UNRESOLVED"):!g->map_known?invalid(e,"IFC_QUANTITATIVE_GEOREFERENCE_UNRESOLVED"):body(g,product,out->gross,&out->gross_count,&out->product_transform,e);
    if(st==BC_OK){out->net_count=out->gross_count;memcpy(out->net,out->gross,out->gross_count*sizeof(*out->gross));}
    IqBox *void_boxes=NULL,*next=NULL;size_t record_count=bi_ifc_geometry_record_count(g->step);
    for(size_t i=0;st==BC_OK && i<record_count;i++) {
        uint32_t relation=bi_ifc_geometry_record_id(g->step,i);if(!type(g,relation,"IFCRELVOIDSELEMENT") || ref(arg(g,relation,4))!=product)continue;
        uint32_t opening=ref(arg(g,relation,5));bool seen=false;for(size_t j=0;j<out->opening_count;j++)if(out->opening_ids[j]==opening)seen=true;if(seen)continue;
        if(!type(g,opening,"IFCOPENINGELEMENT") || out->opening_count==IQ_OPENINGS){st=invalid(e,"IFC_QUANTITATIVE_OPENING_LIMIT_OR_TYPE");break;}
        if(!void_boxes)void_boxes=bc_alloc(g->allocator,sizeof(IqBox)*IQ_SOLIDS);
        if(!next)next=bc_alloc(g->allocator,sizeof(IqBox)*IQ_SOLIDS);
        if(!void_boxes || !next){st=bi_error(e,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");break;}
        size_t void_count=0;IqTransform void_frame;st=body(g,opening,void_boxes,&void_count,&void_frame,e);
        for(size_t j=0;st==BC_OK && j<void_count;j++){size_t count=0;for(size_t k=0;st==BC_OK && k<out->net_count;k++)st=subtract(g,out->net+k,void_boxes+j,next,&count,e);if(st==BC_OK){out->net_count=count;memcpy(out->net,next,count*sizeof(*next));}}
        if(st==BC_OK)out->opening_ids[out->opening_count++]=opening;
    }
    if(st==BC_OK)st=totals(g,out,e);
    bc_free(g->allocator,void_boxes);bc_free(g->allocator,next);
    if(st==BC_OK){out->usable=true;return BC_OK;}if(fatal(st))return st;(void)snprintf(out->reason,sizeof(out->reason),"%s",e?e->code:"IFC_QUANTITATIVE_GEOMETRY_UNRESOLVED");if(e)*e=(BcError){0};return BC_OK;
}
