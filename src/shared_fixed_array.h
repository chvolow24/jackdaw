#ifndef JDAW_SHARED_FIXED_ARRAY_H
#define JDAW_SHARED_FIXED_ARRAY_H

#include "fixed_array.h"
#include "log.h"
#include "shared_value.h"
#include "string.h"

#define SHARED_FIXED_ARRAY_NUM_SLOTS 3

SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble64, shared_double64, double64, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble128, shared_double128, double128, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble256, shared_double256, double256, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble512, shared_double512, double512, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble1024, shared_double1024, double1024, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble2048, shared_double2048, double2048, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble4096, shared_double4096, double4096, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedDouble8192, shared_double8192, double8192, SHARED_FIXED_ARRAY_NUM_SLOTS);

SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat64, shared_float64, float64, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat128, shared_float128, float128, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat256, shared_float256, float256, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat512, shared_float512, float512, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat1024, shared_float1024, float1024, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat2048, shared_float2048, float2048, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat4096, shared_float4096, float4096, SHARED_FIXED_ARRAY_NUM_SLOTS);
SHARED_VALUE_TYPE_DECL_ONLY(SharedFloat8192, shared_float8192, float8192, SHARED_FIXED_ARRAY_NUM_SLOTS);

typedef struct shared_double_max_8192 {
    void *sdptr;
    int32_t len;
} SharedDoubleMax8192;

typedef struct shared_float_max_8192 {
    void *sfptr;
    int32_t len;
} SharedFloatMax8192;

#define shared_double_arr_deinit(shared_double_obj)     \
    free((shared_double_obj).sdptr);
#define shared_float_arr_deinit(shared_float_obj)       \
    free((shared_float_obj).sfptr);


#define shared_double_arr_init(shared_double_obj, _len)                 \
    switch (_len) {                                                    \
    case 64:                                                            \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble64));     \
        shared_double64_init(shared_double_obj.sdptr);                  \
        break;                                                          \
    case 128:                                                           \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble128));    \
        shared_double128_init(shared_double_obj.sdptr);                 \
        break;                                                          \
    case 256:                                                           \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble256));    \
        shared_double256_init(shared_double_obj.sdptr);                 \
        break;                                                          \
    case 512:                                                           \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble512));    \
        shared_double512_init(shared_double_obj.sdptr);                 \
        break;                                                          \
    case 1024:                                                          \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble1024));   \
        shared_double1024_init(shared_double_obj.sdptr);                \
        break;                                                          \
    case 2048:                                                          \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble2048));   \
        shared_double2048_init(shared_double_obj.sdptr);                \
        break;                                                          \
    case 4096:                                                          \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble4096));   \
        shared_double4096_init(shared_double_obj.sdptr);                \
        break;                                                          \
    case 8192:                                                          \
        shared_double_obj.sdptr = calloc(1, sizeof(SharedDouble8192));   \
        shared_double8192_init(shared_double_obj.sdptr);                \
        break;                                                          \
    }                                                                   \
    shared_double_obj.len = _len;


#define shared_double_arr_write(shared_double_ptr, src, _len)         \
    if (_len != (shared_double_ptr)->len) {                                \
        log_tmp(LOG_ERROR, "Attemting write of incorrect length to sd: %d (requested) vs %d (actual)\n", _len, (shared_double_ptr)->len);\
    }                                                                   \
    switch (_len) {                                                      \
    case 64:                                                            \
        shared_double64_write_from((shared_double_ptr)->sdptr, src);      \
        break;                                                          \
    case 128:                                                           \
        shared_double128_write_from((shared_double_ptr)->sdptr, src);     \
        break;                                                          \
    case 256:                                                           \
        shared_double256_write_from((shared_double_ptr)->sdptr, src);     \
        break;                                                          \
    case 512:                                                           \
        shared_double512_write_from((shared_double_ptr)->sdptr, src);     \
        break;                                                          \
    case 1024:                                                          \
        shared_double1024_write_from((shared_double_ptr)->sdptr, src);    \
        break;                                                          \
    case 2048:                                                          \
        shared_double2048_write_from((shared_double_ptr)->sdptr, src);    \
        break;                                                          \
    case 4096:                                                          \
        shared_double4096_write_from((shared_double_ptr)->sdptr, src);    \
        break;                                                          \
    case 8192:                                                          \
        shared_double8192_write_from((shared_double_ptr)->sdptr, src);    \
        break;                                                          \
    }

#define shared_double_arr_read(shared_double_ptr, dst, _len)         \
    if (_len != (shared_double_ptr)->len) {                                \
        log_tmp(LOG_ERROR, "Attemting read of incorrect length from sd: %d (requested) vs %d (actual)\n", _len, (shared_double_ptr)->len);\
    }                                                                   \
    switch (_len) {                                                      \
    case 64:                                                            \
        shared_double64_read_to((shared_double_ptr)->sdptr, dst);       \
        break;                                                          \
    case 128:                                                           \
        shared_double128_read_to((shared_double_ptr)->sdptr, dst);     \
        break;                                                          \
    case 256:                                                           \
        shared_double256_read_to((shared_double_ptr)->sdptr, dst);     \
        break;                                                          \
    case 512:                                                           \
        shared_double512_read_to((shared_double_ptr)->sdptr, dst);     \
        break;                                                          \
    case 1024:                                                          \
        shared_double1024_read_to((shared_double_ptr)->sdptr, dst);    \
        break;                                                          \
    case 2048:                                                          \
        shared_double2048_read_to((shared_double_ptr)->sdptr, dst);    \
        break;                                                          \
    case 4096:                                                          \
        shared_double4096_read_to((shared_double_ptr)->sdptr, dst);    \
        break;                                                          \
    case 8192:                                                          \
        shared_double8192_read_to((shared_double_ptr)->sdptr, dst);    \
        break;                                                          \
    }


#define shared_float_arr_init(shared_float_obj, _len)                 \
    switch (_len) {                                                    \
    case 64:                                                            \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat64));     \
        shared_float64_init((shared_float_obj).sfptr);                  \
        break;                                                          \
    case 128:                                                           \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat128));    \
        shared_float128_init((shared_float_obj).sfptr);                 \
        break;                                                          \
    case 256:                                                           \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat256));    \
        shared_float256_init((shared_float_obj).sfptr);                 \
        break;                                                          \
    case 512:                                                           \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat512));    \
        shared_float512_init((shared_float_obj).sfptr);                 \
        break;                                                          \
    case 1024:                                                          \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat1024));   \
        shared_float1024_init((shared_float_obj).sfptr);                \
        break;                                                          \
    case 2048:                                                          \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat2048));   \
        shared_float2048_init((shared_float_obj).sfptr);                \
        break;                                                          \
    case 4096:                                                          \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat4096));   \
        shared_float4096_init((shared_float_obj).sfptr);                \
        break;                                                          \
    case 8192:                                                          \
        (shared_float_obj).sfptr = calloc(1, sizeof(SharedFloat8192));   \
        shared_float8192_init((shared_float_obj).sfptr);                \
        break;                                                          \
    }                                                                   \
    (shared_float_obj).len = _len;


#define shared_float_arr_write(shared_float_ptr, src, _len)         \
    if (_len != (shared_float_ptr)->len) {                                \
        log_tmp(LOG_ERROR, "Attemting write of incorrect length to sd: %d (requested) vs %d (actual)\n", _len, (shared_float_ptr)->len);\
    }                                                                   \
    switch (_len) {                                                      \
    case 64:                                                            \
        shared_float64_write_from((shared_float_ptr)->sfptr, src);      \
        break;                                                          \
    case 128:                                                           \
        shared_float128_write_from((shared_float_ptr)->sfptr, src);     \
        break;                                                          \
    case 256:                                                           \
        shared_float256_write_from((shared_float_ptr)->sfptr, src);     \
        break;                                                          \
    case 512:                                                           \
        shared_float512_write_from((shared_float_ptr)->sfptr, src);     \
        break;                                                          \
    case 1024:                                                          \
        shared_float1024_write_from((shared_float_ptr)->sfptr, src);    \
        break;                                                          \
    case 2048:                                                          \
        shared_float2048_write_from((shared_float_ptr)->sfptr, src);    \
        break;                                                          \
    case 4096:                                                          \
        shared_float4096_write_from((shared_float_ptr)->sfptr, src);    \
        break;                                                          \
    case 8192:                                                          \
        shared_float8192_write_from((shared_float_ptr)->sfptr, src);    \
        break;                                                          \
    }

#define shared_float_arr_read(shared_float_ptr, dst, _len)         \
    if (_len != (shared_float_ptr)->len) {                                \
        log_tmp(LOG_ERROR, "Attemting read of incorrect length from sd: %d (requested) vs %d (actual)\n", _len, (shared_float_ptr)->len);\
    }                                                                   \
    switch (_len) {                                                      \
    case 64:                                                            \
        shared_float64_read_to((shared_float_ptr)->sfptr, dst);       \
        break;                                                          \
    case 128:                                                           \
        shared_float128_read_to((shared_float_ptr)->sfptr, dst);     \
        break;                                                          \
    case 256:                                                           \
        shared_float256_read_to((shared_float_ptr)->sfptr, dst);     \
        break;                                                          \
    case 512:                                                           \
        shared_float512_read_to((shared_float_ptr)->sfptr, dst);     \
        break;                                                          \
    case 1024:                                                          \
        shared_float1024_read_to((shared_float_ptr)->sfptr, dst);    \
        break;                                                          \
    case 2048:                                                          \
        shared_float2048_read_to((shared_float_ptr)->sfptr, dst);    \
        break;                                                          \
    case 4096:                                                          \
        shared_float4096_read_to((shared_float_ptr)->sfptr, dst);    \
        break;                                                          \
    case 8192:                                                          \
        shared_float8192_read_to((shared_float_ptr)->sfptr, dst);    \
        break;                                                          \
    }


#endif
