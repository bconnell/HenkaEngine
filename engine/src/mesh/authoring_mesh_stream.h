#ifndef HENKA_AUTHORING_MESH_STREAM_H
#define HENKA_AUTHORING_MESH_STREAM_H

#include <henka/authoring_mesh.h>
#include <stdio.h>

/* Internal HAMS composition. Caller owns the stream and transaction.
 * Embedded reads stop at the validated mesh; standalone reads require EOF.
 * The output must be empty on entry. */
henka_result henka_authoring_mesh_write_stream(const henka_authoring_mesh* mesh, FILE* file);
henka_result henka_authoring_mesh_read_stream_new(FILE* file, bool require_eof,
    henka_authoring_mesh** out_mesh);

#endif
