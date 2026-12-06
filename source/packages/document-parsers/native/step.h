#ifndef BC_DOCUMENT_STEP_H
#define BC_DOCUMENT_STEP_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const char *data;
    size_t length;
} DpStepView;
bool ds_record_end(DpStepView, size_t start, size_t *end);
bool ds_identity(DpStepView, uint32_t *id, DpStepView *type);
bool ds_argument(DpStepView, size_t index, DpStepView *value);
#ifdef __cplusplus
}
#endif
#endif
