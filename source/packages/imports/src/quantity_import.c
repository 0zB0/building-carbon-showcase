#include "bc/quantity_import.h"
#include <csv.h>
#include <inttypes.h>
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const columns[] = {"source_item_id", "scope_category", "description", "value_state",
    "quantity", "unit", "quantity_basis", "product_ref", "evidence_ref", "density_kg_m3", "thickness_m"};

static BcStatus reject(BcError *e, const char *code) {
    return bc_error(e, BC_INVALID_INPUT, code, "", "Quantity import validation failed");
}
static BcStatus memory_error(BcError *e) {
    return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Quantity import allocation failed");
}
static yyjson_val *get(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static const char *text(yyjson_val *v) { return yyjson_is_str(v) ? yyjson_get_str(v) : ""; }
static const char *field(yyjson_val *v, const char *key) { return text(get(v, key)); }
static bool string_is(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) && !memcmp(yyjson_get_str(v), s, strlen(s));
}
static bool same_field(yyjson_val *a, yyjson_val *b, const char *key) {
    return bc_json_equal(get(a, key), get(b, key));
}
static bool nullish(yyjson_val *v) { return !v || yyjson_is_null(v); }
static bool scalar_text(yyjson_val *v) {
    return yyjson_is_str(v) && !memchr(yyjson_get_str(v), 0, yyjson_get_len(v));
}
static bool add(yyjson_mut_doc *d, yyjson_mut_val *o, const char *k, yyjson_val *v) {
    return v && yyjson_mut_obj_add_val(d, o, k, yyjson_val_mut_copy(d, v));
}
static bool str(yyjson_mut_doc *d, yyjson_mut_val *o, const char *k, const char *v) {
    return v && yyjson_mut_obj_add_strcpy(d, o, k, v);
}
static yyjson_mut_doc *document(BcAllocator *a) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    return yyjson_mut_doc_new(&alc);
}
static BcStatus quantity_digest(BcAllocator *,yyjson_val *,const char *,char[65],BcError *);
static BcStatus freeze(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *v, BcJson *out, BcError *e) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    yyjson_mut_doc_set_root(d, v);
    size_t length=0;char *bytes=yyjson_mut_write_opts(d,0,&alc,&length,NULL);
    if(!bytes)return memory_error(e);
    BcJsonLimits limits=bc_json_limits();limits.max_bytes=64u*1024u*1024u;
    limits.max_string_bytes=10u*1024u*1024u;limits.max_nodes=4000000;
    BcStatus status=bc_json_parse(a,bytes,length,&limits,out,e);
    bc_free(a,bytes);return status;
}
static BcStatus mutable_digest(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *v,
    BcCanonicalProfile profile, const char *kind, char hash[65], BcError *e) {
    if(profile==BC_CANONICAL_QUANTITY) {
        yyjson_alc alc={a->allocate,a->resize,a->release,a->context};
        yyjson_mut_doc_set_root(d,v);yyjson_doc *copy=yyjson_mut_doc_imut_copy(d,&alc);
        if(!copy)return memory_error(e);
        BcStatus status=quantity_digest(a,yyjson_doc_get_root(copy),kind,hash,e);
        yyjson_doc_free(copy);return status;
    }
    BcJson copy = {0};
    BcStatus status = freeze(a, d, v, &copy, e);
    if (status == BC_OK) status = bc_canonical_digest(a, profile, yyjson_doc_get_root(copy.doc), kind, hash, e);
    bc_json_free(&copy); return status;
}
static BcStatus sign_record(BcAllocator *a, yyjson_mut_doc *d, yyjson_mut_val *v,
    BcCanonicalProfile profile, const char *member, BcError *e) {
    char hash[65];
    const char *kind = profile == BC_CANONICAL_BASE ? "record" : member;
    BcStatus status = mutable_digest(a, d, v, profile, kind, hash, e);
    if (status == BC_OK && !str(d, v, member, hash)) status = memory_error(e);
    return status;
}
static BcStatus check_hash(BcAllocator *a, yyjson_val *v, BcCanonicalProfile p,
    const char *member, const char *code, BcError *e) {
    char hash[65];
    BcStatus s = p==BC_CANONICAL_QUANTITY?quantity_digest(a,v,member,hash,e):bc_canonical_digest(a,p,v,"record",hash,e);
    return s != BC_OK ? s : string_is(get(v, member), hash) ? BC_OK : reject(e, code);
}
static bool pin_equal(yyjson_val *ref, yyjson_val *record) {
    return ref && record && same_field(ref, record, "id") && same_field(ref, record, "content_hash");
}
static yyjson_mut_val *pin(yyjson_mut_doc *d, yyjson_val *v) {
    yyjson_mut_val *p = yyjson_mut_obj(d);
    return p && add(d,p,"id",get(v,"id")) && add(d,p,"content_hash",get(v,"content_hash")) ? p : NULL;
}
static yyjson_mut_val *mutable_pin(yyjson_mut_doc *d, yyjson_mut_val *v) {
    yyjson_mut_val *p = yyjson_mut_obj(d);
    const char *id = yyjson_mut_get_str(yyjson_mut_obj_get(v,"id"));
    const char *hash = yyjson_mut_get_str(yyjson_mut_obj_get(v,"content_hash"));
    return p && str(d,p,"id",id) && str(d,p,"content_hash",hash) ? p : NULL;
}
static bool utf8(const unsigned char *s, size_t n) {
    for (size_t i=0;i<n;) {
        unsigned c=s[i++];
        if (!c) return false;
        if (c<0x80) continue;
        unsigned need, value, minimum;
        if (c>=0xc2 && c<=0xdf) {need=1;value=c&31u;minimum=0x80;}
        else if(c>=0xe0 && c<=0xef) {need=2;value=c&15u;minimum=0x800;}
        else if(c>=0xf0 && c<=0xf4) {need=3;value=c&7u;minimum=0x10000;}
        else return false;
        if (need>n-i) return false;
        while(need--) {c=s[i++];if((c&0xc0)!=0x80)return false;value=(value<<6)|(c&63u);}
        if(value<minimum || value>0x10ffff || (value>=0xd800 && value<=0xdfff))return false;
    }
    return true;
}
typedef struct {yyjson_val *key,*value;} CanonicalMember;
typedef struct {BcAllocator *a;EVP_MD_CTX *hash;const char *exclude;BcError *error;} QuantityDigest;
static int compare_member(const void *a,const void *b) {
    yyjson_val *x=((const CanonicalMember*)a)->key,*y=((const CanonicalMember*)b)->key;
    size_t nx=yyjson_get_len(x),ny=yyjson_get_len(y),n=nx<ny?nx:ny;
    int c=memcmp(yyjson_get_str(x),yyjson_get_str(y),n);return c?c:(nx>ny)-(nx<ny);
}
static BcStatus hash_bytes(QuantityDigest *d,const void *bytes,size_t length) {
    return EVP_DigestUpdate(d->hash,bytes,length)==1?BC_OK:bc_error(d->error,BC_INTERNAL_ERROR,"HASH_FAILED","","Quantity hash failed");
}
static BcStatus hash_json(QuantityDigest *d,yyjson_val *v,size_t depth) {
    if(depth>64)return bc_error(d->error,BC_RESOURCE_LIMIT,"JSON_COMPLEXITY_LIMIT","","Quantity hash nesting exceeds limit");
    if(yyjson_is_obj(v)) {
        size_t n=yyjson_obj_size(v),bytes;
        if(!bc_size_multiply(n,sizeof(CanonicalMember),&bytes))return reject(d->error,"IMPORT_SIZE_OVERFLOW");
        CanonicalMember *members=bc_alloc(d->a,bytes?bytes:1);if(!members)return memory_error(d->error);
        yyjson_obj_iter iterator=yyjson_obj_iter_with(v);yyjson_val *key;size_t used=0;
        while((key=yyjson_obj_iter_next(&iterator))) {
            if(depth==0 && d->exclude && yyjson_get_len(key)==strlen(d->exclude) && !memcmp(yyjson_get_str(key),d->exclude,strlen(d->exclude)))continue;
            members[used++]=(CanonicalMember){key,yyjson_obj_iter_get_val(key)};
        }
        qsort(members,used,sizeof(*members),compare_member);BcStatus status=hash_bytes(d,"{",1);
        for(size_t i=0;i<used && status==BC_OK;++i) {
            if(i)status=hash_bytes(d,",",1);
            if(status==BC_OK)status=hash_json(d,members[i].key,depth+1);
            if(status==BC_OK)status=hash_bytes(d,":",1);
            if(status==BC_OK)status=hash_json(d,members[i].value,depth+1);
        }
        if(status==BC_OK)status=hash_bytes(d,"}",1);
        bc_free(d->a,members);return status;
    }
    if(yyjson_is_arr(v)) {
        BcStatus status=hash_bytes(d,"[",1);size_t i=0;
        yyjson_arr_iter iterator=yyjson_arr_iter_with(v);yyjson_val *element;
        while(status==BC_OK && (element=yyjson_arr_iter_next(&iterator))) {
            if(i)status=hash_bytes(d,",",1);
            if(status==BC_OK)status=hash_json(d,element,depth+1);
            ++i;
        }
        return status==BC_OK?hash_bytes(d,"]",1):status;
    }
    if(yyjson_is_uint(v) || yyjson_is_sint(v)) {
        char number[32];int n=yyjson_is_uint(v)?snprintf(number,sizeof(number),"%" PRIu64,yyjson_get_uint(v)):
            snprintf(number,sizeof(number),"%" PRId64,yyjson_get_sint(v));
        return n>0 && (size_t)n<sizeof(number)?hash_bytes(d,number,(size_t)n):reject(d->error,"CANONICAL_VALUE");
    }
    if(yyjson_is_str(v)) {
        yyjson_alc alc={d->a->allocate,d->a->resize,d->a->release,d->a->context};
        size_t n=0;char *encoded=yyjson_val_write_opts(v,YYJSON_WRITE_LOWERCASE_HEX,&alc,&n,NULL);
        if(!encoded)return memory_error(d->error);
        BcStatus status=hash_bytes(d,encoded,n);bc_free(d->a,encoded);return status;
    }
    if(yyjson_is_null(v))return hash_bytes(d,"null",4);
    if(yyjson_is_bool(v))return yyjson_get_bool(v)?hash_bytes(d,"true",4):hash_bytes(d,"false",5);
    BcString encoded={0};BcStatus status=bc_canonical_encode(d->a,BC_CANONICAL_JSON,v,"",&encoded,d->error);
    if(status==BC_OK)status=hash_bytes(d,encoded.data,encoded.len);
    bc_string_free(&encoded);return status;
}
/* Large publications are hashed incrementally. This is exactly the frozen QI
 * envelope and array-preserving canonical grammar, not a raised global limit. */
static BcStatus quantity_digest(BcAllocator *a,yyjson_val *value,const char *member,char out[65],BcError *e) {
    out[0]=0;if(!yyjson_is_obj(value))return reject(e,"HASH_OBJECT_REQUIRED");
    EVP_MD_CTX *hash=EVP_MD_CTX_new();if(!hash)return memory_error(e);
    QuantityDigest d={a,hash,!strcmp(member,"none")?NULL:member,e};
    BcStatus status=EVP_DigestInit_ex(hash,EVP_sha256(),NULL)==1?BC_OK:bc_error(e,BC_CAPABILITY_UNAVAILABLE,"HASH_UNAVAILABLE","","SHA256 is unavailable");
    const char prefix[]="{\"canonicalization_version\":\"quantity-import-canonical-v2\",\"value\":";
    if(status==BC_OK)status=hash_bytes(&d,prefix,sizeof(prefix)-1);
    if(status==BC_OK)status=hash_json(&d,value,0);
    if(status==BC_OK)status=hash_bytes(&d,"}",1);
    unsigned char digest[32];unsigned n=0;
    if(status==BC_OK && (EVP_DigestFinal_ex(hash,digest,&n)!=1 || n!=32))status=bc_error(e,BC_INTERNAL_ERROR,"HASH_FAILED","","Quantity hash failed");
    EVP_MD_CTX_free(hash);
    if(status==BC_OK) {static const char hex[]="0123456789abcdef";for(size_t i=0;i<32;++i){out[2*i]=hex[digest[i]>>4];out[2*i+1]=hex[digest[i]&15u];}out[64]=0;}
    return status;
}
BcStatus bc_quantity_hash(BcAllocator *a,yyjson_val *value,const char *member,char out[65],BcError *e) {
    if(out)out[0]=0;
    if(!a || !value || !out)return reject(e,"HASH_ARGUMENT");
    return quantity_digest(a,value,member?member:"none",out,e);
}
BcQuantityLimits bc_quantity_limits(void) { return (BcQuantityLimits){10u*1024u*1024u,10000,65536}; }

/* Validate byte grammar before libcsv can allocate a large field. libcsv remains
 * the field decoder; no trimming, locale, Unicode or newline normalization. */
static BcStatus lexical_csv(BcStringView source, size_t cell_limit, BcError *e) {
    if (!utf8((const unsigned char *)source.data, source.len)) return reject(e,"CSV_UTF8");
    unsigned state=0; size_t width=0, cell=0; bool any=false;
    for(size_t i=0;i<source.len;++i) {
        unsigned char c=(unsigned char)source.data[i];
        if(state==2) {
            if(c=='"')state=3;
            else {++cell;if(c=='\r' && (i+1==source.len || source.data[i+1]!='\n'))return reject(e,"CSV_NEWLINE");}
        } else if(state==3 && c=='"') {state=2;++cell;}
        else if(c==',' || c=='\r' || c=='\n') {
            if(c==',') {++width;any=true;}
            else {
                if(!any && !width && !cell && state==0)return reject(e,"CSV_ROW_WIDTH");
                if(c=='\r') {if(i+1==source.len || source.data[i+1]!='\n')return reject(e,"CSV_NEWLINE");++i;}
                width=0;any=false;
            }
            state=0;cell=0;
        } else if(state==3 || (state==1 && c=='"')) return reject(e,"CSV_SYNTAX");
        else if(state==0 && c=='"') {state=2;any=true;}
        else {state=1;any=true;++cell;}
        if(cell>cell_limit)return bc_error(e,BC_RESOURCE_LIMIT,"CSV_CELL_LIMIT","","CSV field exceeds byte limit");
    }
    return state==2 ? reject(e,"CSV_SYNTAX") : BC_OK;
}
static bool decimal_cell(const char *s,size_t n,char out[101]) {
    if(!n)return false;
    size_t dot=n;
    for(size_t i=0;i<n;++i) {
        if(s[i]=='.' && dot==n) {dot=i;if(!i || i+1==n)return false;}
        else if(s[i]<'0' || s[i]>'9')return false;
    }
    size_t begin=0,end=n;
    while(begin+1<dot && s[begin]=='0')++begin;
    if(dot<n) {while(end>dot+1 && s[end-1]=='0')--end;if(end==dot+1)end=dot;}
    size_t length=end-begin;
    if(!length || length>100)return false;
    memcpy(out,s+begin,length);out[length]=0;return true;
}
typedef struct {
    BcAllocator *a; yyjson_mut_doc *doc; yyjson_mut_val *rows,*raw,*normalized;
    size_t field_count, record_count; BcQuantityLimits limits; BcStatus status; BcError *error;
} Csv;
static int no_space(unsigned char c) {(void)c;return 0;}
static void csv_field(void *data,size_t n,void *context) {
    Csv *p=context; if(p->status!=BC_OK)return;
    size_t column=p->field_count++;
    if(column>=11){p->status=reject(p->error,"CSV_ROW_WIDTH");return;}
    const char *s=data;
    if(!p->record_count) {
        if(n!=strlen(columns[column]) || memcmp(s,columns[column],n))p->status=reject(p->error,"CSV_HEADERS");
        return;
    }
    if(!p->raw){p->raw=yyjson_mut_obj(p->doc);p->normalized=yyjson_mut_obj(p->doc);}
    yyjson_mut_val *raw=yyjson_mut_strncpy(p->doc,s?s:"",n),*value=NULL;
    if(!n)value=yyjson_mut_null(p->doc);
    else if(column==4 || column==9 || column==10) {
        char normalized[101];
        if(!decimal_cell(s,n,normalized)){p->status=reject(p->error,"CSV_DECIMAL_SYNTAX");return;}
        value=yyjson_mut_strcpy(p->doc,normalized);
    } else value=yyjson_mut_strncpy(p->doc,s,n);
    if(!p->raw || !p->normalized || !raw || !value ||
        !yyjson_mut_obj_add_val(p->doc,p->raw,columns[column],raw) ||
        !yyjson_mut_obj_add_val(p->doc,p->normalized,columns[column],value))p->status=memory_error(p->error);
}
static void csv_record(int terminator,void *context) {
    (void)terminator; Csv *p=context;if(p->status!=BC_OK)return;
    if(p->field_count!=11){p->status=reject(p->error,p->record_count?"CSV_ROW_WIDTH":"CSV_HEADERS");return;}
    if(p->record_count) {
        if(p->record_count>p->limits.max_rows){p->status=bc_error(p->error,BC_RESOURCE_LIMIT,"CSV_ROW_LIMIT","","CSV row count exceeds limit");return;}
        yyjson_mut_val *row=yyjson_mut_obj(p->doc);
        if(!row || !yyjson_mut_obj_add_uint(p->doc,row,"logical_record_index",p->record_count+1) ||
            !yyjson_mut_obj_add_val(p->doc,row,"raw_cells",p->raw) ||
            !yyjson_mut_obj_add_val(p->doc,row,"source_row",p->normalized) || !yyjson_mut_arr_append(p->rows,row)) {
            p->status=memory_error(p->error);return;
        }
        p->raw=NULL;p->normalized=NULL;
    }
    ++p->record_count;p->field_count=0;
}
typedef struct {const char *key;yyjson_val *value;} Indexed;
typedef struct {Indexed *items;size_t count;BcAllocator *a;} Index;
typedef struct {BcJson json;yyjson_val **rows;size_t count;} ParsedCsv;
static int compare_index(const void *x,const void *y) {return strcmp(((const Indexed*)x)->key,((const Indexed*)y)->key);}
static void index_free(Index *i){bc_free(i->a,i->items);memset(i,0,sizeof(*i));}
static BcStatus index_new(BcAllocator *a,yyjson_val *rows,const char *key,Index *out,BcError *e) {
    memset(out,0,sizeof(*out));out->a=a;
    if(!yyjson_is_arr(rows))return reject(e,"IMPORT_ARRAY_REQUIRED");
    out->count=yyjson_arr_size(rows);size_t bytes;
    if(!bc_size_multiply(out->count,sizeof(Indexed),&bytes))return reject(e,"IMPORT_SIZE_OVERFLOW");
    out->items=bc_alloc(a,bytes?bytes:1);if(!out->items)return memory_error(e);
    yyjson_arr_iter iterator=yyjson_arr_iter_with(rows);yyjson_val *v;size_t j=0;
    while((v=yyjson_arr_iter_next(&iterator))) {
        yyjson_val *k=get(v,key);
        if(!scalar_text(k)){index_free(out);return reject(e,"IMPORT_ID_TEXT");}
        out->items[j++]=(Indexed){text(k),v};
    }
    qsort(out->items,out->count,sizeof(Indexed),compare_index);
    for(size_t k=1;k<out->count;++k)if(!strcmp(out->items[k-1].key,out->items[k].key)) {
        index_free(out);return reject(e,"DUPLICATE_ROW_ID");
    }
    return BC_OK;
}
static Indexed *lookup_index(const Index *index,const char *key) {
    if(!index || !key || !index->items)return NULL;
    Indexed sought={key,NULL};Indexed *found=bsearch(&sought,index->items,index->count,sizeof(Indexed),compare_index);
    return found;
}
static yyjson_val *lookup(const Index *index,const char *key) {
    Indexed *found=lookup_index(index,key);return found?found->value:NULL;
}
BcStatus bc_quantity_csv_parse(BcAllocator *a,BcSchemaRegistry *schemas,BcStringView source,
    const BcQuantityLimits *requested,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    BcQuantityLimits limits=requested?*requested:bc_quantity_limits();
    if(!out || !a || !schemas || !source.data || !limits.max_source_bytes || limits.max_source_bytes>10u*1024u*1024u ||
        !limits.max_rows || limits.max_rows>50000 || !limits.max_cell_bytes || limits.max_cell_bytes>65536)
        return reject(e,"IMPORT_CONFIGURATION");
    if(!source.len || source.len>limits.max_source_bytes)return bc_error(e,BC_RESOURCE_LIMIT,"CSV_BYTE_LIMIT","","CSV input exceeds byte limit or is empty");
    if(source.len>=3 && !memcmp(source.data,"\xef\xbb\xbf",3)){source.data+=3;source.len-=3;}
    BcStatus status=lexical_csv(source,limits.max_cell_bytes,e);if(status!=BC_OK)return status;
    Csv p={.a=a,.limits=limits,.error=e};p.doc=document(a);if(!p.doc)return memory_error(e);
    p.rows=yyjson_mut_arr(p.doc);if(!p.rows){yyjson_mut_doc_free(p.doc);return memory_error(e);}
    struct csv_parser parser;
    if(csv_init(&parser,CSV_STRICT|CSV_STRICT_FINI)!=0){yyjson_mut_doc_free(p.doc);return memory_error(e);}
    csv_set_space_func(&parser,no_space);
    /* Small feeds bound third-party work after a callback reports a failure. */
    for(size_t offset=0;offset<source.len && p.status==BC_OK;) {
        size_t n=source.len-offset;if(n>1024)n=1024;
        if(csv_parse(&parser,source.data+offset,n,csv_field,csv_record,&p)!=n)
            p.status=csv_error(&parser)==CSV_ENOMEM?memory_error(e):reject(e,"CSV_SYNTAX");
        offset+=n;
    }
    if(p.status==BC_OK && csv_fini(&parser,csv_field,csv_record,&p)!=0)p.status=reject(e,"CSV_SYNTAX");
    csv_free(&parser);
    if(p.status==BC_OK && !p.record_count)p.status=reject(e,"CSV_HEADERS");
    if(p.status==BC_OK)p.status=freeze(a,p.doc,p.rows,out,e);
    yyjson_mut_doc_free(p.doc);
    if(p.status==BC_OK) {
        yyjson_val *rows=yyjson_doc_get_root(out->doc);
        yyjson_arr_iter iterator=yyjson_arr_iter_with(rows);yyjson_val *row;
        while(p.status==BC_OK && (row=yyjson_arr_iter_next(&iterator)))
            p.status=bc_schema_validate(schemas,"quantity","NormalizedRow",get(row,"source_row"),e);
        Index unique={0};
        if(p.status==BC_OK) {
            /* Index wrappers by their normalized source item without changing order. */
            size_t count=yyjson_arr_size(rows),bytes;
            if(!bc_size_multiply(count,sizeof(Indexed),&bytes))p.status=reject(e,"IMPORT_SIZE_OVERFLOW");
            else if(!(unique.items=bc_alloc(a,bytes?bytes:1)))p.status=memory_error(e);
            else {
                unique.a=a;unique.count=count;
                iterator=yyjson_arr_iter_with(rows);size_t position=0;
                while((row=yyjson_arr_iter_next(&iterator))){unique.items[position++]=(Indexed){field(get(row,"source_row"),"source_item_id"),row};}
                qsort(unique.items,count,sizeof(Indexed),compare_index);
                for(size_t i=1;i<count;++i)if(!strcmp(unique.items[i-1].key,unique.items[i].key)){p.status=reject(e,"DUPLICATE_ROW_ID");break;}
            }
        }
        index_free(&unique);
    }
    if(p.status!=BC_OK)bc_json_free(out);
    return p.status;
}

BcStatus bc_quantity_support_validate(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *s,BcError *e) {
    if(!a || !schemas || !s)return reject(e,"IMPORT_ARGUMENT");
    BcStatus status=bc_schema_validate(schemas,"quantity","SupportContext",s,e);
    if(status!=BC_OK)return status;
    status=check_hash(a,s,BC_CANONICAL_QUANTITY,"content_hash","SUPPORT_CONTEXT_HASH",e);
    yyjson_val *project=get(s,"project_revision"),*profile=get(s,"methodology_profile"),
        *registry=get(s,"unit_registry"),*resource=get(s,"application_requirements_resource");
    yyjson_val *records[]={project,profile,registry,resource};
    for(size_t i=0;i<4 && status==BC_OK;++i) {
        status=check_hash(a,records[i],BC_CANONICAL_BASE,"content_hash","SUPPORT_CORE_HASH",e);
        if(status==BC_OK && !same_field(s,records[i],"workspace_id"))status=reject(e,"SUPPORT_SCOPE");
    }
    yyjson_val *payload=get(resource,"payload");
    yyjson_arr_iter iterator=yyjson_arr_iter_with(payload);yyjson_val *record;
    while(status==BC_OK && (record=yyjson_arr_iter_next(&iterator))) {
        status=check_hash(a,record,BC_CANONICAL_BASE,"content_hash","SUPPORT_CORE_HASH",e);
        if(status==BC_OK && !same_field(s,record,"workspace_id"))status=reject(e,"SUPPORT_SCOPE");
    }
    if(status==BC_OK && (!same_field(s,project,"project_id") || !same_field(s,resource,"project_id") ||
        !string_is(get(resource,"resource_type"),"application_requirements")))status=reject(e,"SUPPORT_SCOPE");
    if(status==BC_OK && (!bc_json_equal(get(project,"methodology_profile_revision_id"),get(profile,"id")) ||
        !bc_json_equal(registry,get(profile,"module_registry")) ||
        !bc_json_equal(get(get(get(project,"reference_period"),"unit"),"registry_revision_id"),get(registry,"id"))))
        status=reject(e,"SUPPORT_PROFILE_REGISTRY_PIN");
    Index units={0};
    if(status==BC_OK) {status=index_new(a,get(registry,"units"),"unit_id",&units,e);if(status==BC_INVALID_INPUT)status=reject(e,"UNIT_REGISTRY_DUPLICATE");}
    index_free(&units);return status;
}

static bool ordered(yyjson_val *array,const Index *index) {
    yyjson_arr_iter iterator=yyjson_arr_iter_with(array);yyjson_val *value;size_t i=0;
    while((value=yyjson_arr_iter_next(&iterator)))if(value!=index->items[i++].value)return false;
    return true;
}
static BcStatus natural(yyjson_val *v,size_t *out,const char *code,BcError *e) {
    if(yyjson_is_uint(v)) {
        uint64_t n=yyjson_get_uint(v);if(n>SIZE_MAX)return reject(e,code);*out=(size_t)n;return BC_OK;
    }
    if(!yyjson_is_raw(v))return reject(e,code);
    const char *s=yyjson_get_raw(v);size_t n=yyjson_get_len(v),number=0;
    if(!n)return reject(e,code);
    for(size_t i=0;i<n;++i) {
        if(s[i]<'0'||s[i]>'9'||number>(SIZE_MAX-(size_t)(s[i]-'0'))/10)return reject(e,code);
        number=number*10+(size_t)(s[i]-'0');
    }
    *out=number;return BC_OK;
}
static BcStatus plain_json(BcAllocator *a,yyjson_val *v,BcString *out,BcError *e) {
    return bc_canonical_encode(a,BC_CANONICAL_JSON,v,"",out,e);
}
static BcStatus section_check(BcAllocator *a,yyjson_val *sections,const char *kind,const Index *records,BcError *e) {
    yyjson_val *section=NULL;size_t matches=0;
    for(size_t i=0;i<yyjson_arr_size(sections);++i) {
        yyjson_val *s=yyjson_arr_get(sections,i);
        if(string_is(get(s,"kind"),kind)){section=s;++matches;}
    }
    if(matches!=1 || yyjson_arr_size(get(section,"record_refs"))!=records->count)return reject(e,"DATASET_SECTIONS");
    yyjson_mut_doc *d=document(a);if(!d)return memory_error(e);
    yyjson_mut_val *root=yyjson_mut_obj(d),*refs=yyjson_mut_arr(d);BcStatus status=BC_OK;
    bool ok=root && refs && yyjson_mut_obj_add_val(d,root,"records",refs);
    yyjson_arr_iter refs_iterator=yyjson_arr_iter_with(get(section,"record_refs"));
    for(size_t i=0;i<records->count && ok;++i) {
        if(!pin_equal(yyjson_arr_iter_next(&refs_iterator),records->items[i].value)) {status=reject(e,"DATASET_SECTIONS");break;}
        ok=yyjson_mut_arr_append(refs,pin(d,records->items[i].value));
    }
    if(status==BC_OK && !ok)status=memory_error(e);
    char hash[65];
    if(status==BC_OK)status=mutable_digest(a,d,root,BC_CANONICAL_BASE,"record",hash,e);
    if(status==BC_OK && !string_is(get(section,"section_hash"),hash))status=reject(e,"DATASET_SECTIONS");
    if(status==BC_OK) {
        size_t count=0;status=natural(get(section,"record_count"),&count,"DATASET_SECTIONS",e);
        if(status==BC_OK && count!=records->count)status=reject(e,"DATASET_SECTIONS");
    }
    yyjson_mut_doc_free(d);return status;
}
static BcStatus semantics(yyjson_val *row,const Index *units,char out[96],const char **net,BcError *e) {
    const char *basis=field(row,"quantity_basis"),*prefix=NULL;
    if(!strcmp(basis,"net_installed")){prefix="installed_net";*net="net";}
    else if(!strcmp(basis,"gross_element")){prefix="gross_element";*net="gross";}
    else if(!strcmp(basis,"delivered")){prefix="delivered";*net="not_applicable";}
    else if(!strcmp(basis,"purchased")){prefix="purchased";*net="not_applicable";}
    else if(!strcmp(basis,"unknown")){prefix="unknown";*net="unknown";}
    else return reject(e,"QUANTITY_SEMANTICS");
    yyjson_val *unit=lookup(units,field(row,"unit"));
    const char *dimension=unit?field(unit,"dimension"):"unknown";
    if(snprintf(out,96,"%s_%s",prefix,dimension)>=96)return reject(e,"QUANTITY_SEMANTICS");
    return BC_OK;
}
static BcStatus locator_reason(BcAllocator *a,const char *item,size_t record,BcString *out,BcError *e) {
    yyjson_mut_doc *d=document(a);if(!d)return memory_error(e);
    yyjson_mut_val *v=yyjson_mut_obj(d);BcJson copy={0};BcString json={0};
    BcStatus s=v && str(d,v,"column","quantity") && str(d,v,"source_item_id",item) &&
        yyjson_mut_obj_add_uint(d,v,"logical_record_index",record)?freeze(a,d,v,&copy,e):memory_error(e);
    if(s==BC_OK)s=plain_json(a,yyjson_doc_get_root(copy.doc),&json,e);
    if(s==BC_OK) {
        const char prefix[]="quantity-import-csv-v2:";size_t n=sizeof(prefix)-1+json.len;
        char *p=bc_alloc(a,n+1);
        if(!p)s=memory_error(e);
        else {memcpy(p,prefix,sizeof(prefix)-1);memcpy(p+sizeof(prefix)-1,json.data,json.len);p[n]=0;*out=(BcString){p,n,a};}
    }
    bc_string_free(&json);bc_json_free(&copy);yyjson_mut_doc_free(d);return s;
}
static BcStatus path_string(BcAllocator *a,const char *inventory,const char *item,size_t record,
    const char *artifact,BcString *out,BcError *e) {
    size_t n=strlen(inventory)+strlen(item)+strlen(artifact)+120;
    char *p=bc_alloc(a,n);if(!p)return memory_error(e);
    int written=snprintf(p,n,"quantity-inventory:%s/source-item:%s/artifact:%s/record:%zu/quantity",inventory,item,artifact,record);
    if(written<0 || (size_t)written>=n){bc_free(a,p);return reject(e,"QUANTITY_SOURCE_PATH");}
    *out=(BcString){p,(size_t)written,a};return BC_OK;
}
static BcStatus basic_publication(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *p,yyjson_val *inventory,BcError *e) {
    BcStatus status=bc_schema_validate(schemas,"quantity","InventoryRevision",inventory,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","CorePublication",p,e);
    if(status==BC_OK)status=check_hash(a,inventory,BC_CANONICAL_QUANTITY,"content_hash","REVISION_HASH",e);
    yyjson_val *manifest=get(p,"dataset_manifest");
    if(status==BC_OK && (!pin_equal(get(inventory,"dataset_revision_ref"),manifest) ||
        !same_field(inventory,manifest,"dataset_id")))status=reject(e,"PUBLICATION_DATASET_PIN");
    const char *groups[]={"material_uses","quantities","evidence"};
    if(status==BC_OK)status=check_hash(a,manifest,BC_CANONICAL_BASE,"content_hash","CORE_RECORD_HASH",e);
    if(status==BC_OK && !same_field(inventory,manifest,"workspace_id"))status=reject(e,"PUBLICATION_SCOPE");
    for(size_t g=0;g<3 && status==BC_OK;++g) {
        yyjson_val *records=get(p,groups[g]);
        yyjson_arr_iter iterator=yyjson_arr_iter_with(records);yyjson_val *record;
        while(status==BC_OK && (record=yyjson_arr_iter_next(&iterator))) {
            status=check_hash(a,record,BC_CANONICAL_BASE,"content_hash","CORE_RECORD_HASH",e);
            if(status==BC_OK && !same_field(inventory,record,"workspace_id"))status=reject(e,"PUBLICATION_SCOPE");
        }
    }
    if(status==BC_OK && (yyjson_arr_size(get(p,"model_revisions")) || !string_is(get(manifest,"state"),"accepted")))
        status=reject(e,"CSV_FAKE_IFC");
    return status;
}
static BcStatus logical_index(yyjson_val *v,size_t *out,BcError *e) {
    BcStatus s=natural(v,out,"ROW_SOURCE_LOCATOR",e);
    return s==BC_OK && *out>50001?reject(e,"ROW_SOURCE_LOCATOR"):s;
}
BcStatus bc_quantity_publication_validate(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *p,
    yyjson_val *inventory,yyjson_val *support,yyjson_val *previous_publication,yyjson_val *previous_inventory,BcError *e) {
    if(!a || !schemas || !p || !inventory || !support)return reject(e,"IMPORT_ARGUMENT");
    BcStatus status=bc_quantity_support_validate(a,schemas,support,e);
    if(status==BC_OK)status=basic_publication(a,schemas,p,inventory,e);
    if(status!=BC_OK)return status;
    if(!same_field(inventory,support,"workspace_id") || !same_field(inventory,support,"project_id"))return reject(e,"SCOPE_MISMATCH");
    if(!pin_equal(get(inventory,"support_context_ref"),support) || !pin_equal(get(p,"support_context_ref"),support))return reject(e,"SUPPORT_CONTEXT_PIN");
    if(nullish(previous_inventory)!=nullish(previous_publication))return reject(e,"PREVIOUS_PUBLICATION_PIN");
    if(!nullish(previous_inventory)) {
        status=basic_publication(a,schemas,previous_publication,previous_inventory,e);
        if(status!=BC_OK)return status;
        if(!same_field(inventory,previous_inventory,"workspace_id") || !same_field(inventory,previous_inventory,"project_id") ||
            !same_field(inventory,previous_inventory,"source_inventory_id") || !same_field(inventory,previous_inventory,"dataset_id") ||
            !pin_equal(get(inventory,"previous_inventory_revision_ref"),previous_inventory) ||
            !bc_json_equal(get(inventory,"previous_dataset_revision_ref"),get(previous_inventory,"dataset_revision_ref")))
            return reject(e,"PREVIOUS_PIN");
    }
    enum{ENTRIES,REGISTRY,MUS,QS,EVS,BINDINGS,ARTIFACTS,MANIFEST_ARTIFACTS,UNITS,OLD_ENTRIES,OLD_REGISTRY,OLD_MUS,OLD_QS,OLD_EVS,OLD_BINDINGS,OLD_ARTIFACTS,COUNT};
    Index idx[COUNT]={0};ParsedCsv *parsed=NULL;size_t parsed_count=0;
    const char *keys[]={"source_item_id","source_item_id","id","id","id","source_item_id","id","artifact_id","unit_id",
        "source_item_id","source_item_id","id","id","id","source_item_id","id"};
    yyjson_val *manifest=get(p,"dataset_manifest"),*unit_registry=get(support,"unit_registry");
    yyjson_val *arrays[]={get(inventory,"entries"),get(inventory,"identity_registry"),get(p,"material_uses"),get(p,"quantities"),get(p,"evidence"),
        get(p,"row_bindings"),get(p,"source_artifacts"),get(manifest,"artifacts"),get(unit_registry,"units"),
        get(previous_inventory,"entries"),get(previous_inventory,"identity_registry"),get(previous_publication,"material_uses"),
        get(previous_publication,"quantities"),get(previous_publication,"evidence"),get(previous_publication,"row_bindings"),get(previous_publication,"source_artifacts")};
    size_t index_count=nullish(previous_inventory)?OLD_ENTRIES:COUNT;
    for(size_t i=0;i<index_count && status==BC_OK;++i)status=index_new(a,arrays[i],keys[i],idx+i,e);
    if(status!=BC_OK)goto done;
    if(!ordered(arrays[ENTRIES],idx+ENTRIES) || !ordered(arrays[REGISTRY],idx+REGISTRY) || !ordered(arrays[BINDINGS],idx+BINDINGS)) {status=reject(e,"CANONICAL_ROW_ORDER");goto done;}
    for(size_t i=MUS;i<=EVS;++i)if(!ordered(arrays[i],idx+i)){status=reject(e,"CANONICAL_RECORD_ORDER");goto done;}
    if(!ordered(arrays[ARTIFACTS],idx+ARTIFACTS)){status=reject(e,"CANONICAL_RECORD_ORDER");goto done;}
    if(idx[ENTRIES].count!=idx[MUS].count || idx[ENTRIES].count!=idx[QS].count || idx[ENTRIES].count!=idx[BINDINGS].count) {status=reject(e,"PUBLICATION_ROW_COUNT");goto done;}
    if(yyjson_arr_size(get(manifest,"sections"))!=3){status=reject(e,"DATASET_SECTIONS");goto done;}
    const char *kinds[]={"material_use","quantity","evidence"};
    for(size_t i=0;i<3 && status==BC_OK;++i)status=section_check(a,get(manifest,"sections"),kinds[i],idx+MUS+i,e);
    if(status!=BC_OK)goto done;
    parsed_count=idx[ARTIFACTS].count;size_t bytes;
    if(!bc_size_multiply(parsed_count,sizeof(ParsedCsv),&bytes)){status=reject(e,"IMPORT_SIZE_OVERFLOW");goto done;}
    parsed=bc_alloc(a,bytes?bytes:1);if(!parsed){status=memory_error(e);goto done;}memset(parsed,0,bytes);
    if(parsed_count!=idx[MANIFEST_ARTIFACTS].count){status=reject(e,"SOURCE_ARTIFACT_MANIFEST");goto done;}
    yyjson_val *uploaded=NULL;size_t uploaded_index=0;
    for(size_t i=0;i<parsed_count && status==BC_OK;++i) {
        yyjson_val *artifact=idx[ARTIFACTS].items[i].value,*ref=lookup(idx+MANIFEST_ARTIFACTS,field(artifact,"id"));
        if(!same_field(artifact,inventory,"workspace_id") || !same_field(artifact,inventory,"project_id")){status=reject(e,"SOURCE_ARTIFACT_SCOPE");break;}
        char hash[65];BcStringView source=bc_json_string(get(artifact,"source_text"));
        if(source.len>10u*1024u*1024u){status=bc_error(e,BC_RESOURCE_LIMIT,"CSV_BYTE_LIMIT","","CSV input exceeds byte limit");break;}
        status=bc_sha256(source.data,source.len,hash,e);
        if(status==BC_OK && !string_is(get(artifact,"content_hash"),hash))status=reject(e,"SOURCE_ARTIFACT_BYTES");
        char url[96];(void)snprintf(url,sizeof(url),"/api/v1/artifacts/%s/content",field(artifact,"id"));
        if(status==BC_OK && (!ref || !same_field(ref,artifact,"content_hash") || !same_field(ref,artifact,"media_type") || !string_is(get(ref,"content_url"),url)))status=reject(e,"SOURCE_ARTIFACT_MANIFEST");
        BcQuantityLimits l=bc_quantity_limits();l.max_rows=50000;
        if(status==BC_OK)status=bc_quantity_csv_parse(a,schemas,source,&l,&parsed[i].json,e);
        if(status==BC_OK) {
            yyjson_val *rows=yyjson_doc_get_root(parsed[i].json.doc);parsed[i].count=yyjson_arr_size(rows);size_t row_bytes;
            if(!bc_size_multiply(parsed[i].count,sizeof(yyjson_val*),&row_bytes))status=reject(e,"IMPORT_SIZE_OVERFLOW");
            else if(!(parsed[i].rows=bc_alloc(a,row_bytes?row_bytes:1)))status=memory_error(e);
            else {
                yyjson_arr_iter iterator=yyjson_arr_iter_with(rows);yyjson_val *r;size_t j=0;
                while((r=yyjson_arr_iter_next(&iterator)))parsed[i].rows[j++]=r;
            }
        }
        if(pin_equal(get(p,"uploaded_source_artifact_ref"),artifact)){uploaded=artifact;uploaded_index=i;}
    }
    if(status!=BC_OK)goto done;
    if(!uploaded || yyjson_arr_size(get(get(manifest,"import_provenance"),"source_hashes"))!=1 ||
        !bc_json_equal(yyjson_arr_get(get(get(manifest,"import_provenance"),"source_hashes"),0),get(uploaded,"content_hash"))) {
        status=reject(e,"UPLOADED_SOURCE_BINDING");goto done;
    }
    yyjson_val *uploaded_rows=yyjson_doc_get_root(parsed[uploaded_index].json.doc);
    Index supplied={0};
    /* A compact independent index of source-row keys. */
    size_t supplied_bytes;
    if(!bc_size_multiply(yyjson_arr_size(uploaded_rows),sizeof(Indexed),&supplied_bytes)){status=reject(e,"IMPORT_SIZE_OVERFLOW");goto done;}
    supplied.items=bc_alloc(a,supplied_bytes?supplied_bytes:1);supplied.a=a;
    if(!supplied.items){status=memory_error(e);goto done;}
    supplied.count=yyjson_arr_size(uploaded_rows);
    yyjson_arr_iter supplied_iterator=yyjson_arr_iter_with(uploaded_rows);yyjson_val *supplied_row_value;size_t supplied_position=0;
    while((supplied_row_value=yyjson_arr_iter_next(&supplied_iterator))) {
        supplied.items[supplied_position++]=(Indexed){field(get(supplied_row_value,"source_row"),"source_item_id"),supplied_row_value};
    }
    qsort(supplied.items,supplied.count,sizeof(Indexed),compare_index);
    for(size_t i=0;i<idx[REGISTRY].count && status==BC_OK;++i) {
        yyjson_val *r=idx[REGISTRY].items[i].value;char physical[37];
        status=bc_quantity_physical_id(a,bc_json_string(get(inventory,"workspace_id")),bc_json_string(get(inventory,"project_id")),
            bc_json_string(get(inventory,"source_inventory_id")),bc_json_string(get(r,"source_item_id")),physical,e);
        if(status==BC_OK && !string_is(get(r,"physical_item_id"),physical))status=reject(e,"ROW_IDENTITY");
    }
    for(size_t i=0;i<idx[OLD_REGISTRY].count && status==BC_OK;++i) {
        yyjson_val *old=idx[OLD_REGISTRY].items[i].value;
        if(!bc_json_equal(old,lookup(idx+REGISTRY,field(old,"source_item_id"))))status=reject(e,"IDENTITY_REGISTRY_LOSS");
    }
    for(size_t i=0;i<idx[ENTRIES].count && status==BC_OK;++i) {
        yyjson_val *entry=idx[ENTRIES].items[i].value;const char *item=field(entry,"source_item_id");
        yyjson_val *identity=lookup(idx+REGISTRY,item),*binding=lookup(idx+BINDINGS,item),
            *mu=lookup(idx+MUS,field(get(entry,"material_use_revision_ref"),"id")),
            *q=lookup(idx+QS,field(get(entry,"quantity_observation_ref"),"id")),*row=get(entry,"source_row");
        if(!identity || !same_field(identity,entry,"physical_item_id")){status=reject(e,"ROW_IDENTITY");break;}
        if(!binding || !mu || !q || !pin_equal(get(entry,"material_use_revision_ref"),mu) || !pin_equal(get(entry,"quantity_observation_ref"),q) ||
            !bc_json_equal(get(mu,"quantity_observation_id"),get(q,"id")) || !bc_json_equal(get(q,"subject_id"),get(mu,"id")) ||
            !bc_json_equal(get(mu,"physical_scope_id"),get(entry,"physical_item_id")) || get(mu,"element_revision_id")) {status=reject(e,"PUBLICATION_REFS");break;}
        char row_hash[65];status=bc_canonical_digest(a,BC_CANONICAL_QUANTITY,row,"none",row_hash,e);
        if(status!=BC_OK)break;
        if(!string_is(get(entry,"row_hash"),row_hash) || !string_is(get(binding,"normalized_row_hash"),row_hash)){status=reject(e,"ROW_HASH");break;}
        Indexed *artifact_index=lookup_index(idx+ARTIFACTS,field(get(binding,"source_artifact_ref"),"id"));
        yyjson_val *artifact=artifact_index?artifact_index->value:NULL;
        size_t record=0;status=logical_index(get(binding,"logical_record_index"),&record,e);if(status!=BC_OK)break;
        size_t source_index=artifact_index?(size_t)(artifact_index-idx[ARTIFACTS].items):parsed_count;
        if(!artifact || !pin_equal(get(binding,"source_artifact_ref"),artifact) || record<2 || source_index==parsed_count ||
            record-2>=parsed[source_index].count) {status=reject(e,"ROW_SOURCE_LOCATOR");break;}
        yyjson_val *parsed_row=parsed[source_index].rows[record-2],*raw=get(parsed_row,"raw_cells");
        if(!bc_json_equal(get(binding,"raw_cells"),raw) || !string_is(get(raw,"source_item_id"),item)){status=reject(e,"ROW_RAW_CELLS");break;}
        if(!bc_json_equal(row,get(parsed_row,"source_row"))){status=reject(e,"ROW_NORMALIZATION");break;}
        if(!pin_equal(get(binding,"quantity_observation_ref"),q)){status=reject(e,"ROW_QUANTITY_PIN");break;}
        if(!string_is(get(q,"raw_value"),*field(raw,"quantity")?field(raw,"quantity"):"__EMPTY_CSV_CELL__") ||
            !string_is(get(q,"raw_unit"),*field(raw,"unit")?field(raw,"unit"):"__EMPTY_CSV_CELL__")){status=reject(e,"QUANTITY_RAW_BINDING");break;}
        BcString path={0};status=path_string(a,field(inventory,"source_inventory_id"),item,record,field(artifact,"id"),&path,e);
        if(status==BC_OK && !string_is(get(q,"source_path"),path.data))status=reject(e,"QUANTITY_SOURCE_PATH");
        bc_string_free(&path);if(status!=BC_OK)break;
        char semantic[96];const char *net=NULL;status=semantics(row,idx+UNITS,semantic,&net,e);if(status!=BC_OK)break;
        if(!string_is(get(q,"quantity_semantics"),semantic) || !string_is(get(q,"net_gross"),net)){status=reject(e,"QUANTITY_SEMANTICS");break;}
        if(!same_field(q,row,"value_state")){status=reject(e,"QUANTITY_BRIDGE");break;}
        if(string_is(get(row,"value_state"),"known")) {
            yyjson_val *definition=lookup(idx+UNITS,field(row,"unit")),*unit=get(q,"unit");
            if(!definition){status=reject(e,"UNIT_NOT_IN_PINNED_REGISTRY");break;}
            if(!bc_json_equal(get(unit,"registry_revision_id"),get(unit_registry,"id")) || !same_field(unit,definition,"unit_id") || !same_field(unit,definition,"dimension")){status=reject(e,"QUANTITY_UNIT_REF");break;}
            if(!bc_json_equal(get(q,"value"),get(row,"quantity"))){status=reject(e,"QUANTITY_BRIDGE");break;}
            if(string_is(get(row,"quantity"),"0") && string_is(get(mu,"inclusion"),"included")){status=reject(e,"ZERO_ACTIVE_ROW");break;}
        }
        yyjson_val *ev=lookup(idx+EVS,field(get(binding,"evidence_ref"),"id"));
        if(!ev || !pin_equal(get(binding,"evidence_ref"),ev) || yyjson_arr_size(get(q,"evidence_ids"))!=1 ||
            !bc_json_equal(yyjson_arr_get(get(q,"evidence_ids"),0),get(ev,"id"))){status=reject(e,"ROW_EVIDENCE_PIN");break;}
        if(!bc_json_equal(get(ev,"source_document_id"),get(artifact,"id")) || !bc_json_equal(get(ev,"source_content_hash"),get(artifact,"content_hash"))) {status=reject(e,"EVIDENCE_SOURCE_BINDING");break;}
        BcString reason={0},cells={0};status=locator_reason(a,item,record,&reason,e);
        if(status==BC_OK)status=plain_json(a,raw,&cells,e);
        yyjson_val *locator=get(ev,"locator");
        if(status==BC_OK && (!string_is(get(locator,"kind"),"manual") || !string_is(get(locator,"reason"),reason.data) ||
            !bc_json_equal(get(locator,"author"),get(ev,"created_by")) || !string_is(get(ev,"source_text"),cells.data)))status=reject(e,"EVIDENCE_SOURCE_LOCATOR");
        bc_string_free(&reason);bc_string_free(&cells);if(status!=BC_OK)break;
        yyjson_val *supplied_row=lookup(&supplied,item);
        if(supplied_row) {
            if(artifact!=uploaded || !bc_json_equal(row,get(supplied_row,"source_row"))){status=reject(e,"NEW_ROW_OLD_SOURCE");break;}
        } else {
            if(!string_is(get(inventory,"import_mode"),"merge") || nullish(previous_inventory) ||
                !bc_json_equal(entry,lookup(idx+OLD_ENTRIES,item)) || !bc_json_equal(binding,lookup(idx+OLD_BINDINGS,item)) ||
                !bc_json_equal(mu,lookup(idx+OLD_MUS,field(mu,"id"))) || !bc_json_equal(q,lookup(idx+OLD_QS,field(q,"id"))) ||
                !bc_json_equal(ev,lookup(idx+OLD_EVS,field(ev,"id"))) || !bc_json_equal(artifact,lookup(idx+OLD_ARTIFACTS,field(artifact,"id")))) {status=reject(e,"RETAINED_SOURCE_CHANGED");break;}
        }
    }
    if(status==BC_OK)for(size_t i=0;i<supplied.count;++i)if(!lookup(idx+ENTRIES,supplied.items[i].key)){status=reject(e,"MERGE_REPLACE_SEMANTICS");break;}
    if(status==BC_OK && string_is(get(inventory,"import_mode"),"merge"))for(size_t i=0;i<idx[OLD_ENTRIES].count;++i)
        if(!lookup(idx+ENTRIES,idx[OLD_ENTRIES].items[i].key)){status=reject(e,"MERGE_REPLACE_SEMANTICS");break;}
    index_free(&supplied);
done:
    if(parsed)for(size_t i=0;i<parsed_count;++i){bc_json_free(&parsed[i].json);bc_free(a,parsed[i].rows);}
    bc_free(a,parsed);for(size_t i=0;i<COUNT;++i)index_free(idx+i);return status;
}

static bool valid_id(const char *id) {
    if(!id || strlen(id)!=36)return false;
    for(size_t i=0;i<36;++i) {
        if(i==8 || i==13 || i==18 || i==23) {if(id[i]!='-')return false;}
        else if(!((id[i]>='0'&&id[i]<='9') || (id[i]>='a'&&id[i]<='f') || (id[i]>='A'&&id[i]<='F')))return false;
    }
    return true;
}
static bool metadata_valid(const BcQuantityMetadata *m) {
    const char *ids[]={m->import_id,m->job_id,m->inventory_revision_id,m->dataset_revision_id,m->source_artifact_id};
    for(size_t i=0;i<5;++i) {
        if(!valid_id(ids[i]))return false;
        for(size_t j=0;j<i;++j)if(!strcmp(ids[i],ids[j]))return false;
    }
    const char *strings[]={m->created_at,m->created_by,m->expires_at,m->source_role,m->supported_claim};
    for(size_t i=0;i<5;++i)if(!strings[i] || !*strings[i] || strlen(strings[i])>4096 || !utf8((const unsigned char*)strings[i],strlen(strings[i])))return false;
    bool redistribution=!m->source_redistribution || !strcmp(m->source_redistribution,"unknown") ||
        !strcmp(m->source_redistribution,"allowed") || !strcmp(m->source_redistribution,"reference_only");
    return redistribution && m->row_ids && (!strcmp(m->source_role,"real_product") || !strcmp(m->source_role,"project_assumption") || !strcmp(m->source_role,"synthetic_numeric"));
}
typedef struct {const char *key;yyjson_mut_val *value;} MutableIndex;
static int mutable_compare(const void *a,const void *b) {return strcmp(((const MutableIndex*)a)->key,((const MutableIndex*)b)->key);}
static BcStatus sort_array(BcAllocator *a,yyjson_mut_doc *d,yyjson_mut_val **array,const char *key,BcError *e) {
    size_t n=yyjson_mut_arr_size(*array),bytes;
    if(!bc_size_multiply(n,sizeof(MutableIndex),&bytes))return reject(e,"IMPORT_SIZE_OVERFLOW");
    MutableIndex *items=bc_alloc(a,bytes?bytes:1);if(!items)return memory_error(e);
    yyjson_mut_arr_iter iterator=yyjson_mut_arr_iter_with(*array);yyjson_mut_val *v;size_t i=0;
    while((v=yyjson_mut_arr_iter_next(&iterator))) {
        const char *name=yyjson_mut_get_str(yyjson_mut_obj_get(v,key));
        if(!name){bc_free(a,items);return reject(e,"IMPORT_ID_TEXT");}
        items[i++]=(MutableIndex){name,v};
    }
    qsort(items,n,sizeof(*items),mutable_compare);BcStatus status=BC_OK;
    yyjson_mut_val *sorted=yyjson_mut_arr(d);if(!sorted)status=memory_error(e);
    for(i=0;i<n && status==BC_OK;++i) {
        if(i && !strcmp(items[i-1].key,items[i].key)){status=reject(e,"DUPLICATE_ROW_ID");break;}
        if(!yyjson_mut_arr_append(sorted,items[i].value))status=memory_error(e);
    }
    bc_free(a,items);if(status==BC_OK)*array=sorted;return status;
}
static yyjson_mut_val *record_metadata(yyjson_mut_doc *d,const char *id,const char *workspace,const BcQuantityMetadata *m) {
    yyjson_mut_val *v=yyjson_mut_obj(d);
    return v && str(d,v,"id",id) && str(d,v,"workspace_id",workspace) && str(d,v,"created_at",m->created_at) && str(d,v,"created_by",m->created_by)?v:NULL;
}
static BcStatus preconditions(BcAllocator *a,BcSchemaRegistry *schemas,const BcQuantityPrepareInput *in,BcError *e) {
    if(!in || !in->options || !in->inventory_slot || !in->support_context || !in->source.data || !in->dependency_diagnostics || !metadata_valid(&in->metadata))return reject(e,"IMPORT_ARGUMENT");
    BcStatus status=bc_schema_validate(schemas,"quantity","PrepareOptions",in->options,e);
    if(status==BC_OK)status=bc_schema_validate(schemas,"quantity","InventorySlot",in->inventory_slot,e);
    if(status==BC_OK)status=bc_quantity_support_validate(a,schemas,in->support_context,e);
    if(status!=BC_OK)return status;
    yyjson_val *options=in->options,*slot=in->inventory_slot,*support=in->support_context,*project=get(support,"project_revision");
    if(!same_field(slot,support,"workspace_id") || !same_field(slot,support,"project_id"))return reject(e,"SCOPE_MISMATCH");
    if(!same_field(options,slot,"source_inventory_id"))return reject(e,"INVENTORY_TARGET");
    if(!pin_equal(get(options,"support_context_ref"),support))return reject(e,"SUPPORT_CONTEXT_PIN");
    if(!pin_equal(get(options,"expected_project_revision_ref"),project))return reject(e,"PROJECT_PIN");
    if(!bc_json_equal(get(options,"expected_inventory_slot_etag"),get(slot,"slot_etag")))return reject(e,"INVENTORY_PIN");
    status=check_hash(a,slot,BC_CANONICAL_QUANTITY,"slot_etag","SLOT_HASH",e);if(status!=BC_OK)return status;
    char hash[65];status=bc_sha256(in->source.data,in->source.len,hash,e);if(status!=BC_OK)return status;
    if(!string_is(get(options,"source_hash"),hash))return reject(e,"SOURCE_HASH");
    bool requirement_found=false;yyjson_val *requirements=get(get(support,"application_requirements_resource"),"payload");
    yyjson_arr_iter iterator=yyjson_arr_iter_with(requirements);yyjson_val *value;
    while((value=yyjson_arr_iter_next(&iterator)))if(pin_equal(get(options,"application_requirements_revision_ref"),value))requirement_found=true;
    if(!requirement_found)return reject(e,"APPLICATION_REQUIREMENTS_PIN");
    if(!yyjson_is_true(get(options,"acknowledged_scope_disjoint")))return reject(e,"SCOPE_OVERLAP_NOT_REVIEWED");
    if(nullish(in->previous_inventory)!=nullish(in->previous_publication))return reject(e,"PREVIOUS_PUBLICATION_PIN");
    if(nullish(in->previous_inventory)) {
        if(!string_is(get(options,"import_mode"),"create_new") || !nullish(get(options,"previous_inventory_revision_ref")) ||
            !nullish(get(options,"previous_dataset_revision_ref")) || !nullish(get(slot,"current_inventory_revision_ref")) ||
            !nullish(get(slot,"current_dataset_revision_ref")))return reject(e,"CREATE_PRECONDITION");
    } else {
        yyjson_val *previous=in->previous_inventory;
        status=basic_publication(a,schemas,in->previous_publication,previous,e);if(status!=BC_OK)return status;
        if(!same_field(slot,previous,"workspace_id") || !same_field(slot,previous,"project_id"))return reject(e,"SCOPE_MISMATCH");
        if(string_is(get(options,"import_mode"),"create_new"))return reject(e,"CREATE_PRECONDITION");
        if(!same_field(previous,slot,"source_inventory_id") || !same_field(previous,slot,"dataset_id") ||
            !pin_equal(get(options,"previous_inventory_revision_ref"),previous) || !pin_equal(get(slot,"current_inventory_revision_ref"),previous) ||
            !bc_json_equal(get(options,"previous_dataset_revision_ref"),get(previous,"dataset_revision_ref")) ||
            !bc_json_equal(get(slot,"current_dataset_revision_ref"),get(previous,"dataset_revision_ref")))return reject(e,"PREVIOUS_PIN");
        yyjson_val *active=get(project,"active_dataset_revision_refs");size_t matches=0;
        iterator=yyjson_arr_iter_with(active);
        while((value=yyjson_arr_iter_next(&iterator)))if(bc_json_equal(value,get(previous,"dataset_revision_ref")))++matches;
        if(matches!=1)return reject(e,"PREVIOUS_DATASET_NOT_ACTIVE");
    }
    if(!yyjson_is_arr(in->dependency_diagnostics))return reject(e,"DEPENDENCY_DIAGNOSTICS_REQUIRED");
    iterator=yyjson_arr_iter_with(in->dependency_diagnostics);
    while((value=yyjson_arr_iter_next(&iterator))) {
        status=bc_schema_validate(schemas,"quantity","DependencyDiagnostic",value,e);
        if(status!=BC_OK)return status;
    }
    return BC_OK;
}
static BcStatus build_row(BcAllocator *a,yyjson_mut_doc *d,const BcQuantityPrepareInput *in,yyjson_val *parsed,
    const Index *units,const Index *old_records,yyjson_mut_val *artifact,yyjson_mut_val *entries,yyjson_mut_val *mus,yyjson_mut_val *qs,
    yyjson_mut_val *evs,yyjson_mut_val *bindings,yyjson_mut_val *registry,bool new_identity,BcError *e) {
    yyjson_val *row=get(parsed,"source_row"),*raw=get(parsed,"raw_cells");const char *item=field(row,"source_item_id");
    BcQuantityRowIds ids={0};BcStatus status=in->metadata.row_ids(in->metadata.row_ids_context,bc_json_string(get(row,"source_item_id")),&ids,e);
    if(status!=BC_OK)return status;
    if(!valid_id(ids.material_use_id) || !valid_id(ids.quantity_id) || !valid_id(ids.evidence_id) ||
        !strcmp(ids.material_use_id,ids.quantity_id) || !strcmp(ids.material_use_id,ids.evidence_id) || !strcmp(ids.quantity_id,ids.evidence_id))return reject(e,"ROW_METADATA_INVALID");
    const char *new_ids[]={ids.material_use_id,ids.quantity_id,ids.evidence_id};
    const char *fixed_ids[]={in->metadata.import_id,in->metadata.job_id,in->metadata.inventory_revision_id,in->metadata.dataset_revision_id,in->metadata.source_artifact_id};
    for(size_t i=0;i<3;++i) {
        for(size_t j=0;j<3;++j)if(lookup(old_records+j,new_ids[i]))return reject(e,"ROW_METADATA_COLLISION");
        for(size_t j=0;j<5;++j)if(!strcmp(new_ids[i],fixed_ids[j]))return reject(e,"ROW_METADATA_COLLISION");
    }
    const char *workspace=field(in->inventory_slot,"workspace_id"),*inventory=field(in->inventory_slot,"source_inventory_id");
    char physical[37];status=bc_quantity_physical_id(a,bc_json_string(get(in->inventory_slot,"workspace_id")),bc_json_string(get(in->inventory_slot,"project_id")),
        bc_json_string(get(in->inventory_slot,"source_inventory_id")),bc_json_string(get(row,"source_item_id")),physical,e);if(status!=BC_OK)return status;
    size_t record=0;status=logical_index(get(parsed,"logical_record_index"),&record,e);if(status!=BC_OK)return status;
    yyjson_mut_val *ev=record_metadata(d,ids.evidence_id,workspace,&in->metadata),*locator=yyjson_mut_obj(d);
    BcString reason={0},cells={0},source_path={0};
    status=locator_reason(a,item,record,&reason,e);
    if(status==BC_OK)status=plain_json(a,raw,&cells,e);
    if(status==BC_OK)status=path_string(a,inventory,item,record,in->metadata.source_artifact_id,&source_path,e);
    if(status!=BC_OK)goto done;
    bool ok=ev && locator && str(d,ev,"source_document_id",in->metadata.source_artifact_id) && add(d,ev,"source_content_hash",get(in->options,"source_hash")) &&
        str(d,locator,"kind","manual") && str(d,locator,"reason",reason.data) && str(d,locator,"author",in->metadata.created_by) &&
        yyjson_mut_obj_add_val(d,ev,"locator",locator) && str(d,ev,"source_text",cells.data) && str(d,ev,"supported_claim",in->metadata.supported_claim);
    if(!ok){status=memory_error(e);goto done;}
    status=sign_record(a,d,ev,BC_CANONICAL_BASE,"content_hash",e);if(status!=BC_OK)goto done;
    yyjson_mut_val *q=record_metadata(d,ids.quantity_id,workspace,&in->metadata),*evidence_ids=yyjson_mut_arr(d),*state=yyjson_mut_obj(d);
    char semantic[96];const char *net=NULL;status=semantics(row,units,semantic,&net,e);if(status!=BC_OK)goto done;
    ok=q && evidence_ids && state && str(d,q,"subject_id",ids.material_use_id) && str(d,q,"raw_value",*field(raw,"quantity")?field(raw,"quantity"):"__EMPTY_CSV_CELL__") &&
        str(d,q,"raw_unit",*field(raw,"unit")?field(raw,"unit"):"__EMPTY_CSV_CELL__") && add(d,q,"value_state",get(row,"value_state")) &&
        str(d,q,"quantity_semantics",semantic) && str(d,q,"net_gross",net) && str(d,q,"measurement_basis","Explicit quantity_basis from named CSV inventory; not inferred from units") &&
        str(d,q,"method","csv_import") && str(d,q,"source_path",source_path.data) && yyjson_mut_arr_add_strcpy(d,evidence_ids,ids.evidence_id) &&
        yyjson_mut_obj_add_val(d,q,"evidence_ids",evidence_ids) && str(d,q,"geometry_quality","not_applicable") &&
        str(d,q,"algorithm_revision","material_schedule_csv_v1/1.0.0") && str(d,state,"acquisition","structured_import") && str(d,state,"review","candidate") &&
        str(d,state,"representativeness","generic") && yyjson_mut_obj_add_val(d,q,"status",state);
    if(string_is(get(row,"value_state"),"known")) {
        yyjson_val *definition=lookup(units,field(row,"unit"));
        if(!definition){status=reject(e,"UNIT_NOT_IN_PINNED_REGISTRY");goto done;}
        yyjson_mut_val *unit=yyjson_mut_obj(d);
        ok=ok && unit && add(d,unit,"registry_revision_id",get(get(in->support_context,"unit_registry"),"id")) && add(d,unit,"unit_id",get(definition,"unit_id")) &&
            add(d,unit,"dimension",get(definition,"dimension")) && add(d,q,"value",get(row,"quantity")) && yyjson_mut_obj_add_val(d,q,"unit",unit);
    }
    if(!ok){status=memory_error(e);goto done;}
    status=sign_record(a,d,q,BC_CANONICAL_BASE,"content_hash",e);if(status!=BC_OK)goto done;
    yyjson_mut_val *mu=record_metadata(d,ids.material_use_id,workspace,&in->metadata);
    ok=mu && str(d,mu,"physical_scope_id",physical) && yyjson_mut_obj_add_arr(d,mu,"assembly_path") && str(d,mu,"quantity_observation_id",ids.quantity_id) &&
        add(d,mu,"application_requirements_revision_id",get(get(in->options,"application_requirements_revision_ref"),"id")) &&
        str(d,mu,"inclusion",!string_is(get(row,"value_state"),"known") || string_is(get(row,"quantity"),"0")?"unresolved":"included");
    if(!ok){status=memory_error(e);goto done;}
    status=sign_record(a,d,mu,BC_CANONICAL_BASE,"content_hash",e);if(status!=BC_OK)goto done;
    char row_hash[65];status=bc_canonical_digest(a,BC_CANONICAL_QUANTITY,row,"none",row_hash,e);if(status!=BC_OK)goto done;
    yyjson_mut_val *entry=yyjson_mut_obj(d),*binding=yyjson_mut_obj(d);
    ok=entry && binding && str(d,entry,"source_item_id",item) && str(d,entry,"physical_item_id",physical) && str(d,entry,"row_hash",row_hash) &&
        add(d,entry,"source_row",row) && yyjson_mut_obj_add_val(d,entry,"material_use_revision_ref",mutable_pin(d,mu)) && yyjson_mut_obj_add_val(d,entry,"quantity_observation_ref",mutable_pin(d,q)) &&
        str(d,binding,"source_item_id",item) && yyjson_mut_obj_add_val(d,binding,"source_artifact_ref",mutable_pin(d,artifact)) &&
        yyjson_mut_obj_add_uint(d,binding,"logical_record_index",record) && add(d,binding,"raw_cells",raw) && str(d,binding,"normalization_rule","decimal-dot-canonical-v1") &&
        str(d,binding,"normalized_row_hash",row_hash) && yyjson_mut_obj_add_val(d,binding,"quantity_observation_ref",mutable_pin(d,q)) &&
        yyjson_mut_obj_add_val(d,binding,"evidence_ref",mutable_pin(d,ev)) && yyjson_mut_arr_append(entries,entry) && yyjson_mut_arr_append(mus,mu) &&
        yyjson_mut_arr_append(qs,q) && yyjson_mut_arr_append(evs,ev) && yyjson_mut_arr_append(bindings,binding);
    if(new_identity) {
        yyjson_mut_val *identity=yyjson_mut_obj(d);
        ok=ok && identity && str(d,identity,"source_item_id",item) && str(d,identity,"physical_item_id",physical) && yyjson_mut_arr_append(registry,identity);
    }
    if(!ok)status=memory_error(e);
done:
    bc_string_free(&reason);bc_string_free(&cells);bc_string_free(&source_path);return status;
}
BcStatus bc_quantity_prepare(BcAllocator *a,BcSchemaRegistry *schemas,const BcQuantityPrepareInput *in,
    const BcQuantityLimits *limits,BcJson *out,BcError *e) {
    if(out)*out=(BcJson){0};
    if(!a || !schemas || !out)return reject(e,"IMPORT_ARGUMENT");
    BcQuantityLimits effective=limits?*limits:bc_quantity_limits();
    if(!in || !in->source.data || !effective.max_source_bytes || effective.max_source_bytes>10u*1024u*1024u ||
        !effective.max_rows || effective.max_rows>50000 || !effective.max_cell_bytes || effective.max_cell_bytes>65536)return reject(e,"IMPORT_CONFIGURATION");
    if(!in->source.len || in->source.len>effective.max_source_bytes)return bc_error(e,BC_RESOURCE_LIMIT,"CSV_BYTE_LIMIT","","CSV input exceeds byte limit or is empty");
    BcStatus status=preconditions(a,schemas,in,e);if(status!=BC_OK)return status;
    BcJson csv={0};status=bc_quantity_csv_parse(a,schemas,in->source,limits,&csv,e);if(status!=BC_OK)return status;
    yyjson_val *parsed=yyjson_doc_get_root(csv.doc);size_t row_count=yyjson_arr_size(parsed);
    enum{OLD_ENTRIES,OLD_REGISTRY,OLD_MUS,OLD_QS,OLD_EVS,OLD_BINDINGS,UNITS,SUPPLIED,INDEX_COUNT};Index indexes[INDEX_COUNT]={0};
    const char *keys[]={"source_item_id","source_item_id","id","id","id","source_item_id","unit_id"};
    yyjson_val *arrays[]={get(in->previous_inventory,"entries"),get(in->previous_inventory,"identity_registry"),get(in->previous_publication,"material_uses"),
        get(in->previous_publication,"quantities"),get(in->previous_publication,"evidence"),get(in->previous_publication,"row_bindings"),get(get(in->support_context,"unit_registry"),"units")};
    yyjson_mut_doc *d=NULL;
    for(size_t i=0;i<7 && status==BC_OK;++i)if(i==UNITS || !nullish(in->previous_inventory))status=index_new(a,arrays[i],keys[i],indexes+i,e);
    if(status!=BC_OK)goto cleanup;
    size_t bytes;if(!bc_size_multiply(row_count,sizeof(Indexed),&bytes)){status=reject(e,"IMPORT_SIZE_OVERFLOW");goto cleanup;}
    indexes[SUPPLIED].items=bc_alloc(a,bytes?bytes:1);indexes[SUPPLIED].a=a;indexes[SUPPLIED].count=row_count;
    if(!indexes[SUPPLIED].items){status=memory_error(e);goto cleanup;}
    yyjson_arr_iter parsed_iterator=yyjson_arr_iter_with(parsed);yyjson_val *parsed_value;size_t parsed_position=0;
    while((parsed_value=yyjson_arr_iter_next(&parsed_iterator))){indexes[SUPPLIED].items[parsed_position++]=(Indexed){field(get(parsed_value,"source_row"),"source_item_id"),parsed_value};}
    qsort(indexes[SUPPLIED].items,row_count,sizeof(Indexed),compare_index);
    d=document(a);if(!d){status=memory_error(e);goto cleanup;}
    yyjson_mut_val *root=yyjson_mut_obj(d),*uploaded_rows=yyjson_mut_arr(d),*entries=yyjson_mut_arr(d),*registry=yyjson_mut_arr(d),
        *mus=yyjson_mut_arr(d),*qs=yyjson_mut_arr(d),*evs=yyjson_mut_arr(d),*bindings=yyjson_mut_arr(d),*sources=yyjson_mut_arr(d),
        *artifact_refs=yyjson_mut_arr(d),*sections=yyjson_mut_arr(d),*removed=yyjson_mut_arr(d);
    bool ok=root && uploaded_rows && entries && registry && mus && qs && evs && bindings && sources && artifact_refs && sections && removed;
    const char *workspace=field(in->inventory_slot,"workspace_id"),*project=field(in->inventory_slot,"project_id");
    yyjson_mut_val *artifact=yyjson_mut_obj(d);
    ok=ok && artifact && str(d,artifact,"id",in->metadata.source_artifact_id) && str(d,artifact,"workspace_id",workspace) && str(d,artifact,"project_id",project) &&
        add(d,artifact,"content_hash",get(in->options,"source_hash")) && str(d,artifact,"media_type","text/csv") &&
        yyjson_mut_obj_add_strncpy(d,artifact,"source_text",in->source.data,in->source.len) && yyjson_mut_arr_append(sources,artifact);
    yyjson_mut_val *artifact_ref=yyjson_mut_obj(d);char url[96];(void)snprintf(url,sizeof(url),"/api/v1/artifacts/%s/content",in->metadata.source_artifact_id);
    ok=ok && artifact_ref && str(d,artifact_ref,"artifact_id",in->metadata.source_artifact_id) && add(d,artifact_ref,"content_hash",get(in->options,"source_hash")) &&
        str(d,artifact_ref,"media_type","text/csv") && str(d,artifact_ref,"role","quantity_source") && str(d,artifact_ref,"content_url",url) &&
        str(d,artifact_ref,"redistribution",in->metadata.source_redistribution?in->metadata.source_redistribution:"unknown") && yyjson_mut_arr_append(artifact_refs,artifact_ref);
    if(!ok){status=memory_error(e);goto cleanup;}
    for(size_t i=0;i<indexes[OLD_REGISTRY].count;++i)if(!yyjson_mut_arr_append(registry,yyjson_val_mut_copy(d,indexes[OLD_REGISTRY].items[i].value))){status=memory_error(e);goto cleanup;}
    parsed_iterator=yyjson_arr_iter_with(parsed);
    while((parsed_value=yyjson_arr_iter_next(&parsed_iterator))) {
        yyjson_val *r=parsed_value;
        if(!yyjson_mut_arr_append(uploaded_rows,yyjson_val_mut_copy(d,get(r,"source_row")))){status=memory_error(e);goto cleanup;}
        status=build_row(a,d,in,r,indexes+UNITS,indexes+OLD_MUS,artifact,entries,mus,qs,evs,bindings,registry,
            !lookup(indexes+OLD_REGISTRY,field(get(r,"source_row"),"source_item_id")),e);
        if(status!=BC_OK)goto cleanup;
    }
    size_t retained=0;
    for(size_t i=0;i<indexes[OLD_ENTRIES].count;++i) {
        yyjson_val *entry=indexes[OLD_ENTRIES].items[i].value;const char *item=field(entry,"source_item_id");
        if(lookup(indexes+SUPPLIED,item))continue;
        if(string_is(get(in->options,"import_mode"),"merge")) {
            yyjson_val *mu=lookup(indexes+OLD_MUS,field(get(entry,"material_use_revision_ref"),"id")),
                *q=lookup(indexes+OLD_QS,field(get(entry,"quantity_observation_ref"),"id")),*binding=lookup(indexes+OLD_BINDINGS,item);
            if(!mu || !q || !binding){status=reject(e,"PREVIOUS_PUBLICATION_PIN");goto cleanup;}
            ok=yyjson_mut_arr_append(entries,yyjson_val_mut_copy(d,entry)) && yyjson_mut_arr_append(mus,yyjson_val_mut_copy(d,mu)) &&
                yyjson_mut_arr_append(qs,yyjson_val_mut_copy(d,q)) && yyjson_mut_arr_append(bindings,yyjson_val_mut_copy(d,binding));
            yyjson_val *refs=get(q,"evidence_ids");
            for(size_t j=0;j<yyjson_arr_size(refs) && ok;++j) {
                yyjson_val *ev=lookup(indexes+OLD_EVS,text(yyjson_arr_get(refs,j)));
                if(!ev){status=reject(e,"PREVIOUS_PUBLICATION_PIN");goto cleanup;}
                ok=yyjson_mut_arr_append(evs,yyjson_val_mut_copy(d,ev));
            }
            if(!ok){status=memory_error(e);goto cleanup;}++retained;
        } else if(!yyjson_mut_arr_add_strcpy(d,removed,item)){status=memory_error(e);goto cleanup;}
    }
    if(retained) {
        const char *names[]={"source_artifacts","artifacts"};yyjson_val *parents[]={in->previous_publication,get(in->previous_publication,"dataset_manifest")};
        yyjson_mut_val *targets[]={sources,artifact_refs};
        for(size_t k=0;k<2;++k) {
            yyjson_val *old=get(parents[k],names[k]);
            yyjson_arr_iter iterator=yyjson_arr_iter_with(old);yyjson_val *old_value;
            while((old_value=yyjson_arr_iter_next(&iterator)))if(!yyjson_mut_arr_append(targets[k],yyjson_val_mut_copy(d,old_value))){status=memory_error(e);goto cleanup;}
        }
    }
    yyjson_mut_val **sort_targets[]={&entries,&registry,&mus,&qs,&evs,&bindings,&sources};
    const char *sort_keys[]={"source_item_id","source_item_id","id","id","id","source_item_id","id"};
    for(size_t i=0;i<7 && status==BC_OK;++i)status=sort_array(a,d,sort_targets[i],sort_keys[i],e);
    if(status!=BC_OK)goto cleanup;
    bool committable=true;
    yyjson_arr_iter diagnostics_iterator=yyjson_arr_iter_with(in->dependency_diagnostics);yyjson_val *diagnostic;
    while((diagnostic=yyjson_arr_iter_next(&diagnostics_iterator))) {
        const char *item=field(diagnostic,"source_item_id");
        if(!string_is(get(in->options,"import_mode"),"replace") || !lookup(indexes+OLD_ENTRIES,item) || lookup(indexes+SUPPLIED,item)){status=reject(e,"DEPENDENCY_DIAGNOSTICS_CHANGED");goto cleanup;}
        if(string_is(get(diagnostic,"resolution"),"unresolved"))committable=false;
    }
    const char *kinds[]={"material_use","quantity","evidence"};yyjson_mut_val *groups[]={mus,qs,evs};
    for(size_t i=0;i<3;++i) {
        yyjson_mut_val *section=yyjson_mut_obj(d),*refs=yyjson_mut_arr(d),*preimage=yyjson_mut_obj(d);char hash[65];
        if(!section || !refs || !preimage){status=memory_error(e);goto cleanup;}
        yyjson_mut_arr_iter it=yyjson_mut_arr_iter_with(groups[i]);yyjson_mut_val *record;
        while((record=yyjson_mut_arr_iter_next(&it)))if(!yyjson_mut_arr_append(refs,mutable_pin(d,record))){status=memory_error(e);goto cleanup;}
        if(!yyjson_mut_obj_add_val(d,preimage,"records",refs)){status=memory_error(e);goto cleanup;}
        status=mutable_digest(a,d,preimage,BC_CANONICAL_BASE,"record",hash,e);if(status!=BC_OK)goto cleanup;
        if(!str(d,section,"kind",kinds[i]) || !yyjson_mut_obj_add_uint(d,section,"record_count",yyjson_mut_arr_size(groups[i])) ||
            !yyjson_mut_obj_add_val(d,section,"record_refs",refs) || !str(d,section,"section_hash",hash) || !yyjson_mut_arr_append(sections,section)){status=memory_error(e);goto cleanup;}
    }
    size_t version=0;if(!nullish(in->previous_inventory)) {status=natural(get(in->previous_inventory,"version"),&version,"REVISION_SEQUENCE",e);if(status!=BC_OK || version==SIZE_MAX){if(status==BC_OK)status=reject(e,"REVISION_SEQUENCE");goto cleanup;}}
    ++version;char version_text[32];(void)snprintf(version_text,sizeof(version_text),"%zu",version);
    yyjson_mut_val *manifest=record_metadata(d,in->metadata.dataset_revision_id,workspace,&in->metadata),*provenance=yyjson_mut_obj(d),*source_hashes=yyjson_mut_arr(d);
    ok=manifest && provenance && source_hashes && add(d,manifest,"dataset_id",get(in->inventory_slot,"dataset_id")) && str(d,manifest,"version",version_text) &&
        yyjson_mut_obj_add_bool(d,manifest,"immutable",true) && str(d,manifest,"state","accepted") && str(d,provenance,"import_id",in->metadata.import_id) &&
        str(d,provenance,"job_id",in->metadata.job_id) && yyjson_mut_arr_append(source_hashes,yyjson_val_mut_copy(d,get(in->options,"source_hash"))) &&
        yyjson_mut_obj_add_val(d,provenance,"source_hashes",source_hashes) && str(d,provenance,"adapter_id","material_schedule_csv_v1") && str(d,provenance,"adapter_revision","1.0.0") &&
        str(d,provenance,"prepared_at",in->metadata.created_at) && str(d,provenance,"source_role",in->metadata.source_role) && yyjson_mut_obj_add_val(d,manifest,"import_provenance",provenance) &&
        yyjson_mut_obj_add_val(d,manifest,"sections",sections) && yyjson_mut_obj_add_val(d,manifest,"artifacts",artifact_refs) && yyjson_mut_obj_add_arr(d,manifest,"issues");
    if(!ok){status=memory_error(e);goto cleanup;}
    status=sign_record(a,d,manifest,BC_CANONICAL_BASE,"content_hash",e);if(status!=BC_OK)goto cleanup;
    yyjson_mut_val *publication=yyjson_mut_obj(d);
    ok=publication && yyjson_mut_obj_add_val(d,publication,"dataset_manifest",manifest) && yyjson_mut_obj_add_val(d,publication,"material_uses",mus) &&
        yyjson_mut_obj_add_val(d,publication,"quantities",qs) && yyjson_mut_obj_add_val(d,publication,"evidence",evs) && yyjson_mut_obj_add_arr(d,publication,"model_revisions") &&
        yyjson_mut_obj_add_val(d,publication,"support_context_ref",pin(d,in->support_context)) && yyjson_mut_obj_add_val(d,publication,"source_artifacts",sources) &&
        yyjson_mut_obj_add_val(d,publication,"uploaded_source_artifact_ref",mutable_pin(d,artifact)) && yyjson_mut_obj_add_val(d,publication,"row_bindings",bindings);
    yyjson_mut_val *candidate=yyjson_mut_obj(d);
    ok=ok && candidate && str(d,candidate,"id",in->metadata.inventory_revision_id) && str(d,candidate,"workspace_id",workspace) && str(d,candidate,"project_id",project) &&
        add(d,candidate,"source_inventory_id",get(in->inventory_slot,"source_inventory_id")) && add(d,candidate,"dataset_id",get(in->inventory_slot,"dataset_id")) &&
        yyjson_mut_obj_add_uint(d,candidate,"version",version) && yyjson_mut_obj_add_bool(d,candidate,"immutable",true) &&
        add(d,candidate,"previous_inventory_revision_ref",get(in->options,"previous_inventory_revision_ref")) && add(d,candidate,"previous_dataset_revision_ref",get(in->options,"previous_dataset_revision_ref")) &&
        add(d,candidate,"import_mode",get(in->options,"import_mode")) && yyjson_mut_obj_add_val(d,candidate,"dataset_revision_ref",mutable_pin(d,manifest)) &&
        yyjson_mut_obj_add_val(d,candidate,"identity_registry",registry) && yyjson_mut_obj_add_val(d,candidate,"entries",entries) && str(d,candidate,"created_at",in->metadata.created_at) &&
        str(d,candidate,"created_by",in->metadata.created_by) && yyjson_mut_obj_add_val(d,candidate,"support_context_ref",pin(d,in->support_context));
    if(!ok){status=memory_error(e);goto cleanup;}
    status=sign_record(a,d,candidate,BC_CANONICAL_QUANTITY,"content_hash",e);if(status!=BC_OK)goto cleanup;
    char options_hash[65],publication_hash[65];status=bc_canonical_digest(a,BC_CANONICAL_QUANTITY,in->options,"none",options_hash,e);
    if(status==BC_OK)status=mutable_digest(a,d,publication,BC_CANONICAL_QUANTITY,"none",publication_hash,e);
    if(status!=BC_OK)goto cleanup;
    yyjson_mut_val *preview=yyjson_mut_obj(d);
    ok=preview && str(d,preview,"id",in->metadata.import_id) && str(d,preview,"workspace_id",workspace) && str(d,preview,"project_id",project) && str(d,preview,"import_id",in->metadata.import_id) &&
        yyjson_mut_obj_add_bool(d,preview,"immutable",true) && add(d,preview,"options",in->options) && str(d,preview,"options_hash",options_hash) &&
        yyjson_mut_obj_add_val(d,preview,"candidate_inventory",candidate) && str(d,preview,"candidate_publication_hash",publication_hash) &&
        yyjson_mut_obj_add_val(d,preview,"removed_source_item_ids",removed) && add(d,preview,"dependency_diagnostics",in->dependency_diagnostics) &&
        yyjson_mut_obj_add_arr(d,preview,"issues") && yyjson_mut_obj_add_bool(d,preview,"committable",committable) && str(d,preview,"expires_at",in->metadata.expires_at);
    if(!ok){status=memory_error(e);goto cleanup;}
    status=sign_record(a,d,preview,BC_CANONICAL_QUANTITY,"preview_hash",e);if(status!=BC_OK)goto cleanup;
    if(!yyjson_mut_obj_add_val(d,root,"uploaded_rows",uploaded_rows) || !yyjson_mut_obj_add_val(d,root,"publication",publication) || !yyjson_mut_obj_add_val(d,root,"preview",preview)){status=memory_error(e);goto cleanup;}
    status=freeze(a,d,root,out,e);
    if(status==BC_OK) {
        yyjson_val *result=yyjson_doc_get_root(out->doc),*p=get(result,"publication"),*preview_value=get(result,"preview");
        status=bc_schema_validate(schemas,"quantity","ImportPreview",preview_value,e);
        if(status==BC_OK)status=bc_quantity_publication_validate(a,schemas,p,get(preview_value,"candidate_inventory"),in->support_context,in->previous_publication,in->previous_inventory,e);
    }
cleanup:
    yyjson_mut_doc_free(d);for(size_t i=0;i<INDEX_COUNT;++i)index_free(indexes+i);bc_json_free(&csv);
    if(status!=BC_OK)bc_json_free(out);
    return status;
}
