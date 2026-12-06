#ifndef BC_DOCUMENT_OCR_H
#define BC_DOCUMENT_OCR_H
#include "native.h"
#include "ocr_profile.h"
#include <fpdfview.h>
typedef struct {
    void *engine;
    size_t pages;
} DpOcrContext;
typedef struct {
    char *text;
    size_t length;
    double page_width, page_height;
    yyjson_mut_val *provenance;
} DpOcrPage;
int dn_ocr_page(DpNative *, DpOcrContext *, FPDF_PAGE, size_t, DpOcrPage *);
void dn_ocr_release(DpOcrContext *);
#endif
