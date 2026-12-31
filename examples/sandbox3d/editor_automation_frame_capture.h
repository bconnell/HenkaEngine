#ifndef SANDBOX3D_EDITOR_AUTOMATION_FRAME_CAPTURE_H
#define SANDBOX3D_EDITOR_AUTOMATION_FRAME_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <henka/engine.h>
#include <henka/result.h>

typedef struct sandbox3d_automation_frame_capture
    sandbox3d_automation_frame_capture;

#define SANDBOX3D_AUTOMATION_CAPTURE_LABEL_BYTES 48U

static inline bool sandbox3d_automation_frame_capture_label_is_valid(const char* label)
{
    size_t length;
    size_t index;

    if (label == NULL)
    {
        return false;
    }
    length = strlen(label);
    if (length == 0U || length > SANDBOX3D_AUTOMATION_CAPTURE_LABEL_BYTES)
    {
        return false;
    }
    for (index = 0U; index < length; ++index)
    {
        const char character = label[index];
        if (!((character >= 'A' && character <= 'Z') ||
              (character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9') ||
              character == '_' || character == '-'))
        {
            return false;
        }
    }
    return true;
}
bool sandbox3d_automation_frame_capture_format_path(
    char* out_path,
    size_t out_path_capacity,
    const char* output_directory,
    uint32_t sequence,
    const char* label);

henka_result sandbox3d_automation_frame_capture_create(
    sandbox3d_automation_frame_capture** out_capture);
void sandbox3d_automation_frame_capture_destroy(
    sandbox3d_automation_frame_capture* capture);
/* Both capture transports share the existing per-launch output root and
 * sequence. The caller supplies a bounded label, never a filesystem path. */
henka_result sandbox3d_automation_frame_capture_request_new(
    sandbox3d_automation_frame_capture* capture, henka_engine* engine,
    const char* label, char* out_filename, size_t filename_capacity,
    uint64_t* out_ticket);
henka_result sandbox3d_automation_frame_capture_get_receipt(
    const sandbox3d_automation_frame_capture* capture, const henka_engine* engine,
    uint64_t ticket, henka_frame_capture_receipt* out_receipt);
void sandbox3d_automation_frame_capture_update(
    sandbox3d_automation_frame_capture* capture,
    henka_engine* engine);

#endif
