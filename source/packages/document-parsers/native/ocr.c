#define _POSIX_C_SOURCE 200809L
#include "ocr.h"
#include <fcntl.h>
#include <math.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <tesseract/capi.h>
#include <unistd.h>

#ifndef BC_DOCUMENT_OCR_DATA_DIRECTORY
#define BC_DOCUMENT_OCR_DATA_DIRECTORY "/opt/carbon/share/tessdata"
#endif

static bool pinned_data(const char *language, const char *expected) {
    char path[4096];
    int n = snprintf(path, sizeof(path), "%s/%s.traineddata", BC_DOCUMENT_OCR_DATA_DIRECTORY, language);
    if (n < 0 || (size_t)n >= sizeof(path))
        return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat st;
    bool ok = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
              st.st_size <= 16 * 1024 * 1024;
    EVP_MD_CTX *hash = ok ? EVP_MD_CTX_new() : NULL;
    ok = ok && hash && EVP_DigestInit_ex(hash, EVP_sha256(), NULL);
    unsigned char bytes[32768], raw[32];
    ssize_t count = 0;
    while (ok && (count = read(fd, bytes, sizeof(bytes))) > 0)
        ok = EVP_DigestUpdate(hash, bytes, (size_t)count);
    unsigned int length = 0;
    ok = ok && count == 0 && EVP_DigestFinal_ex(hash, raw, &length) && length == 32;
    char actual[65] = {0};
    const char hex[] = "0123456789abcdef";
    for (size_t i = 0; ok && i < 32; i++) {
        actual[i * 2] = hex[raw[i] >> 4];
        actual[i * 2 + 1] = hex[raw[i] & 15];
    }
    EVP_MD_CTX_free(hash);
    if (fd >= 0)
        close(fd);
    return ok && !strcmp(actual, expected);
}

void dn_ocr_release(DpOcrContext *context) {
    if (context->engine) {
        TessBaseAPI *engine = context->engine;
        TessBaseAPIEnd(engine);
        TessBaseAPIClearPersistentCache(engine);
        TessBaseAPIDelete(engine);
        context->engine = NULL;
    }
}

int dn_ocr_page(DpNative *p, DpOcrContext *context, FPDF_PAGE page, size_t index, DpOcrPage *out) {
    *out = (DpOcrPage){0};
    if (context->pages >= DP_OCR_MAX_PAGES)
        return 3;
    context->pages++;
    FS_RECTF box;
    double display_width = FPDF_GetPageWidthF(page), display_height = FPDF_GetPageHeightF(page);
    if (!FPDF_GetPageBoundingBox(page, &box) || !isfinite(display_width) || !isfinite(display_height) ||
        display_width <= 0 || display_height <= 0 || display_width > 1000000 || display_height > 1000000)
        return 3;
    out->page_width = (double)box.right - (double)box.left;
    out->page_height = (double)box.top - (double)box.bottom;
    if (!isfinite(out->page_width) || !isfinite(out->page_height) || out->page_width <= 0 ||
        out->page_height <= 0 || out->page_width > 1000000 || out->page_height > 1000000)
        return 3;
    double scale = (double)DP_OCR_TARGET_DPI / 72.;
    scale = fmin(scale, (double)DP_OCR_MAX_DIMENSION / display_width);
    scale = fmin(scale, (double)DP_OCR_MAX_DIMENSION / display_height);
    scale = fmin(scale, sqrt((double)DP_OCR_MAX_PIXELS / (display_width * display_height)));
    size_t width = (size_t)fmax(1., floor(display_width * scale));
    size_t height = (size_t)fmax(1., floor(display_height * scale));
    if (width > DP_OCR_MAX_DIMENSION || height > DP_OCR_MAX_DIMENSION ||
        width * height > DP_OCR_MAX_PIXELS)
        return 3;
    if (!context->engine) {
        if (!TessVersion() || strcmp(TessVersion(), DP_OCR_VERSION) ||
            !pinned_data("eng", DP_OCR_ENGLISH_SHA256) || !pinned_data("slv", DP_OCR_SLOVENIAN_SHA256))
            return 4;
        context->engine = TessBaseAPICreate();
        if (!context->engine || TessBaseAPIInit2(context->engine, BC_DOCUMENT_OCR_DATA_DIRECTORY,
                                                 DP_OCR_LANGUAGES, OEM_LSTM_ONLY))
            return 4;
        TessBaseAPISetPageSegMode(context->engine, PSM_AUTO);
        if (!TessBaseAPISetVariable(context->engine, "debug_file", "/dev/null"))
            return 4;
    }
    size_t pixels = width * height;
    unsigned char *bgra = malloc(pixels * 4), *gray = malloc(pixels);
    FPDF_BITMAP bitmap = bgra ? FPDFBitmap_CreateEx((int)width, (int)height, FPDFBitmap_BGRA,
                                                   bgra, (int)(width * 4)) : NULL;
    int result = !bgra || !gray || !bitmap ? 3 : 0;
    if (!result) {
        (void)FPDFBitmap_FillRect(bitmap, 0, 0, (int)width, (int)height, 0xffffffffu);
        FPDF_RenderPageBitmap(bitmap, page, 0, 0, (int)width, (int)height, 0, 0);
        for (size_t i = 0; i < pixels; i++)
            gray[i] = (unsigned char)((77u * bgra[i * 4 + 2] + 150u * bgra[i * 4 + 1] +
                                      29u * bgra[i * 4]) >> 8);
        TessBaseAPI *engine = context->engine;
        TessBaseAPISetImage(engine, gray, (int)width, (int)height, 1, (int)width);
        int resolution = (int)fmax(1., fmin((double)DP_OCR_TARGET_DPI, floor(72. * (double)width / display_width)));
        TessBaseAPISetSourceResolution(engine, resolution);
        if (TessBaseAPIRecognize(engine, NULL))
            result = 4;
        char *recognized = result ? NULL : TessBaseAPIGetUTF8Text(engine);
        int confidence = result ? 0 : TessBaseAPIMeanTextConf(engine);
        size_t length = recognized ? strnlen(recognized, 65537) : 0;
        if (!result && (!recognized || confidence < 0 || confidence > 100))
            result = 4;
        if (!result && (length > 65536 || length > p->max_text - p->text_bytes))
            result = 3;
        if (!result && length) {
            out->text = malloc(length + 1);
            if (!out->text)
                result = 3;
            else {
                memcpy(out->text, recognized, length + 1);
                out->length = length;
                p->text_bytes += length;
            }
        }
        TessDeleteText(recognized);
        if (!result) {
            yyjson_mut_doc *d = p->doc;
            yyjson_mut_val *v = yyjson_mut_obj(d), *data = yyjson_mut_obj(d), *bounds = yyjson_mut_obj(d);
            bool ok = v && data && bounds && dn_string(d, v, "engine", "tesseract") &&
                      dn_string(d, v, "version", DP_OCR_VERSION) &&
                      dn_string(d, v, "languages", DP_OCR_LANGUAGES) &&
                      dn_string(d, data, "eng", DP_OCR_ENGLISH_SHA256) &&
                      dn_string(d, data, "slv", DP_OCR_SLOVENIAN_SHA256) &&
                      yyjson_mut_obj_add_val(d, v, "trained_data_sha256", data) &&
                      dn_number(d, v, "mean_confidence", (size_t)confidence) &&
                      dn_number(d, v, "canvas_width", width) && dn_number(d, v, "canvas_height", height) &&
                      dn_number(d, bounds, "x", 0) && dn_number(d, bounds, "y", 0) &&
                      dn_number(d, bounds, "width", width) && dn_number(d, bounds, "height", height) &&
                      yyjson_mut_obj_add_val(d, v, "pixel_bounds", bounds) &&
                      dn_number(d, v, "target_dpi", DP_OCR_TARGET_DPI) &&
                      dn_number(d, v, "resolution_hint", (size_t)resolution) &&
                      dn_string(d, v, "raster_profile", DP_OCR_RASTER_PROFILE);
            if (!ok)
                result = 3;
            else
                out->provenance = v;
            char warning[512];
            int n = snprintf(warning, sizeof(warning),
                             "Page %zu was rasterized to %zux%zu pixels and recognized locally by "
                             "Tesseract %s (%s), engine mean confidence %d/100. This confidence is not "
                             "reviewed accuracy. OCR text, units, columns and numeric values require "
                             "review of the original source page; no numeric observation is accepted.",
                             index, width, height, DP_OCR_VERSION, DP_OCR_LANGUAGES, confidence);
            if (n < 0 || (size_t)n >= sizeof(warning) ||
                !dn_issue(p, "PDF_OCR_REVIEW_REQUIRED", "warning", warning))
                result = 3;
        }
        TessBaseAPIClear(engine);
    }
    if (bitmap)
        FPDFBitmap_Destroy(bitmap);
    free(bgra);
    free(gray);
    if (result) {
        free(out->text);
        *out = (DpOcrPage){0};
    }
    return result;
}
