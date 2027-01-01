#ifndef SANDBOX3D_EDITOR_NUMERIC_FIELDS_H
#define SANDBOX3D_EDITOR_NUMERIC_FIELDS_H

#include <stdbool.h>
#include <stddef.h>

/* Editor numeric entry contracts. Failed parsing preserves the output. */
bool sandbox3d_parse_loop_cut_factor(
    const char* text,
    float* out_factor);
bool sandbox3d_parse_loop_cut_count(
    const char* text,
    size_t* out_count);
bool sandbox3d_parse_edge_slide_factor(
    const char* text,
    float* out_factor);
bool sandbox3d_parse_edge_split_factor(
    const char* text,
    float* out_factor);
bool sandbox3d_parse_vertex_smooth_factor(
    const char* text,
    float* out_factor);
bool sandbox3d_parse_finite_float(
    const char* text,
    float* out_value);

#endif
