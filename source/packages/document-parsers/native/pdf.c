#include "native.h"
#include "ocr.h"
#include <fpdf_edit.h>
#include <fpdf_text.h>
#include <fpdf_transformpage.h>
#include <fpdfview.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static size_t utf8(unsigned long c, char out[4]) {
    if (c == 0 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
        return 0;
    if (c <= 0x7f) {
        out[0] = (char)c;
        return 1;
    }
    if (c <= 0x7ff) {
        out[0] = (char)(0xc0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 63));
        return 2;
    }
    if (c <= 0xffff) {
        out[0] = (char)(0xe0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 63));
        out[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    out[0] = (char)(0xf0 | (c >> 18));
    out[1] = (char)(0x80 | ((c >> 12) & 63));
    out[2] = (char)(0x80 | ((c >> 6) & 63));
    out[3] = (char)(0x80 | (c & 63));
    return 4;
}
int main(int argc, char **argv) {
    DpNative p;
    if (!dn_init(&p, argc, argv, "pdf", "pdfium", "158.0.8125.0"))
        return dn_end(&p, 2);
    if (p.length < 8 || memcmp(p.bytes, "%PDF-", 5))
        return dn_end(&p, 2);
    FPDF_LIBRARY_CONFIG config = {0};
    config.version = 2;
    FPDF_InitLibraryWithConfig(&config);
    FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(p.bytes, p.length, NULL);
    int result = 0;
    DpOcrContext ocr_context = {0};
    if (!doc)
        result = 2;
    if (!result && FPDF_GetSecurityHandlerRevision(doc) >= 0 && !(FPDF_GetDocPermissions(doc) & 16))
        result = 2;
    int pages = doc ? FPDF_GetPageCount(doc) : 0;
    if (!result && (pages < 1 || (size_t)pages > p.max_pages))
        result = 3;
    bool blank = false, unmapped = false, inherited_box = false, outside_box = false;
    for (int i = 0; !result && i < pages; i++) {
        FPDF_PAGE page = FPDF_LoadPage(doc, i);
        FPDF_TEXTPAGE textpage = page ? FPDFText_LoadPage(page) : NULL;
        if (!page || !textpage) {
            if (textpage)
                FPDFText_ClosePage(textpage);
            if (page)
                FPDF_ClosePage(page);
            result = 2;
            break;
        }
        int chars = FPDFText_CountChars(textpage), rotation = FPDFPage_GetRotation(page);
        float left = 0, bottom = 0, right = 0, top = 0;
        bool box = FPDFPage_GetMediaBox(page, &left, &bottom, &right, &top);
        const char *box_type = "media_box";
        if (!box) {
            /* The direct MediaBox API does not resolve inherited attributes.
             * PDFium's effective bounding box resolves them and intersects the
             * crop box. Preserve that distinction in the frozen locator. */
            FS_RECTF bounds;
            box = FPDF_GetPageBoundingBox(page, &bounds);
            if (box) {
                left = bounds.left;
                bottom = bounds.bottom;
                right = bounds.right;
                top = bounds.top;
                box_type = "crop_box";
                inherited_box = true;
            }
        }
        double width = (double)right - (double)left, height = (double)top - (double)bottom;
        if (!box || !isfinite(width) || !isfinite(height) || width <= 0 || height <= 0 || width > 1000000 ||
            height > 1000000 || rotation < 0 || rotation > 3 || chars < 0 || (size_t)chars > p.max_text) {
            result = 3;
        }
        char *text = result ? NULL : malloc(65537);
        yyjson_mut_val *ocr_provenance = NULL;
        size_t used = 0;
        if (!result && !text)
            result = 3;
        for (int c = 0; !result && c < chars; c++) {
            unsigned long cp = FPDFText_GetUnicode(textpage, c);
            if (cp > 32 && cp != 127) {
                double char_left = 0, char_right = 0, char_bottom = 0, char_top = 0;
                if (!FPDFText_GetCharBox(textpage, c, &char_left, &char_right, &char_bottom, &char_top) ||
                    !isfinite(char_left) || !isfinite(char_right) || !isfinite(char_bottom) ||
                    !isfinite(char_top)) {
                    unmapped = true;
                    continue;
                }
                if (char_right <= (double)left || char_left >= (double)right ||
                    char_top <= (double)bottom || char_bottom >= (double)top) {
                    outside_box = true;
                    continue;
                }
            }
            char encoded[4];
            size_t n = utf8(cp, encoded);
            if (!n) {
                unmapped = true;
                continue;
            }
            if ((cp < 32 && cp != 9 && cp != 10 && cp != 13) || cp == 127) {
                unmapped = true;
                continue;
            }
            if (n > 65536 - used || n > p.max_text - p.text_bytes) {
                result = 3;
                break;
            }
            memcpy(text + used, encoded, n);
            used += n;
            p.text_bytes += n;
        }
        if (!result && !used) {
            DpOcrPage recognized = {0};
            result = dn_ocr_page(&p, &ocr_context, page, (size_t)i, &recognized);
            if (!result) {
                free(text);
                text = recognized.text;
                used = recognized.length;
                width = recognized.page_width;
                height = recognized.page_height;
                box_type = "crop_box";
                ocr_provenance = recognized.provenance;
            }
        }
        if (!result && used) {
            text[used] = 0;
            yyjson_mut_doc *d = p.doc;
            yyjson_mut_val *v = yyjson_mut_obj(d), *rect = yyjson_mut_obj(d), *rects = yyjson_mut_arr(d);
            bool ok = yyjson_mut_arr_size(p.records) < p.max_records && v && rect && rects &&
                      dn_string(d, v, "kind", ocr_provenance ? "pdf_ocr_text" : "pdf_text") &&
                      dn_number(d, v, "page_index", (size_t)i) &&
                      dn_decimal(d, v, "page_width", width) && dn_decimal(d, v, "page_height", height) &&
                      dn_number(d, v, "rotation_degrees", (size_t)rotation * 90) &&
                      dn_string(d, v, "coordinate_origin", "bottom_left") &&
                      dn_string(d, v, "box_type", box_type) && dn_decimal(d, rect, "x", 0) &&
                      dn_decimal(d, rect, "y", 0) && dn_decimal(d, rect, "width", width) &&
                      dn_decimal(d, rect, "height", height) && yyjson_mut_arr_append(rects, rect) &&
                      yyjson_mut_obj_add_val(d, v, "rectangles", rects) &&
                      dn_stringn(d, v, "text", text, used) &&
                      (!ocr_provenance || yyjson_mut_obj_add_val(d, v, "ocr", ocr_provenance)) &&
                      yyjson_mut_arr_append(p.records, v);
            if (!ok)
                result = 3;
        } else if (!result)
            blank = true;
        free(text);
        FPDFText_ClosePage(textpage);
        FPDF_ClosePage(page);
    }
    if (!result) {
        bool ok = dn_number(p.doc, p.root, "page_count", (size_t)pages) &&
                  yyjson_mut_obj_add_null(p.doc, p.root, "schema") &&
                  dn_issue(&p, "PDF_TEXT_REVIEW_REQUIRED", "warning",
                           "PDFium native text and explicitly marked local OCR use full-page declared-box "
                           "locator. Text order does not establish table cells, units, methods, modules or "
                           "accepted factors. Review the original page before authoring numeric candidates.");
        if (blank)
            ok = ok && dn_issue(&p, "PDF_PAGE_WITHOUT_TEXT", "warning",
                                "At least one page has no extractable Unicode text. A scanned page or figure "
                                "needs a separately reviewed OCR/manual path; no zero or empty numeric "
                                "observation was inferred.");
        if (unmapped)
            ok =
                ok && dn_issue(&p, "PDF_UNMAPPED_CHARACTERS", "warning",
                               "At least one PDF character has no valid Unicode mapping or is a non-text "
                               "control. It was omitted from the extracted text; inspect the original page.");
        if (inherited_box)
            ok = ok && dn_issue(&p, "PDF_INHERITED_BOX_EFFECTIVE_CROP", "warning",
                                "A page has no direct MediaBox. PDFium resolved its inherited page bounds "
                                "and intersected its crop box; that locator is explicitly crop_box. Text "
                                "outside the chosen page box is omitted. Review the original page.");
        if (outside_box)
            ok = ok && dn_issue(&p, "PDF_TEXT_OUTSIDE_PAGE_BOX", "warning",
                                "At least one text character lies outside the chosen page box and was "
                                "omitted. Whitespace and native text order do not establish table structure.");
        if (ocr_context.pages)
            ok = ok && dn_issue(&p, "PDF_OCR_EFFECTIVE_CROP_BOX", "warning",
                                "Local OCR uses the full effective crop box with PDFium-applied page "
                                "rotation. Pixel bounds describe the actual raster canvas; the PDF locator "
                                "is coarse and does not assert character or table-cell coordinates.");
        if (!ok)
            result = 3;
    }
    dn_ocr_release(&ocr_context);
    if (doc)
        FPDF_CloseDocument(doc);
    FPDF_DestroyLibrary();
    return dn_end(&p, result);
}
