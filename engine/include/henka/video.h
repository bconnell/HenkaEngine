#ifndef HENKA_VIDEO_H
#define HENKA_VIDEO_H
#include <stddef.h>
#include <stdint.h>
#include <henka/result.h>
#include <henka/texture.h>

typedef struct henka_video_clip henka_video_clip;
typedef struct henka_video_info
{
    int width,height;
    uint32_t frame_count;
    uint32_t rate,scale; /* exact frames per second = rate / scale */
    size_t rgba8_frame_bytes;
} henka_video_info;

/* Bounded seekable, single-video-stream MJPEG AVI (standard RIFF).
 * Audio and additional streams, OpenDML and non-MJPEG are explicitly
 * unsupported. A separate authored audio stream can be synchronized later.
 * The clip owns one confined regular-file handle and an actual frame index;
 * caller must serialize access and keep the project root trusted. */
henka_result henka_video_open_mjpeg_avi(const char* project_root,const char* relative_path,
    henka_video_clip** out_clip);
void henka_video_close(henka_video_clip* clip);
henka_result henka_video_get_info(const henka_video_clip* clip,henka_video_info* out_info);
/* Decode exactly one frame into caller-owned tight top-down RGBA8. Exact
 * destination length is required. Rejected data leaves destination intact. */
henka_result henka_video_read_rgba8(henka_video_clip* clip,uint32_t frame,
    unsigned char* output,size_t output_bytes);
/* Resolve the frame at an integer microsecond media time, clamped to the
 * last frame at/after EOF; no wall clock, presentation or audio is implied. */
henka_result henka_video_frame_at_us(const henka_video_clip* clip,uint64_t time_us,uint32_t* out_frame);

typedef struct henka_video_player henka_video_player;
typedef struct henka_video_player_view
{
    henka_texture* texture; /* borrowed; player alone owns its lifetime */
    uint64_t time_us,duration_us;
    uint32_t frame;
    bool playing,looping;
} henka_video_player_view;
/* Native video-only player using the verified frame decoder and persistent
 * GPU stream. Borrow clip until destroy. The initial frame is paused.
 * The caller supplies elapsed media time or seeks to an external clock;
 * there is no implied wall-clock or audio-device synchronization. */
henka_result henka_video_player_create(henka_engine* engine,henka_video_clip* clip,
    const henka_texture_descriptor* descriptor,bool looping,henka_video_player** out_player);
void henka_video_player_destroy(henka_video_player* player);
henka_result henka_video_player_get_view(const henka_video_player* player,henka_video_player_view* out);
henka_result henka_video_player_set_playing(henka_video_player* player,bool playing);
henka_result henka_video_player_seek_us(henka_video_player* player,uint64_t time_us);
henka_result henka_video_player_advance_us(henka_video_player* player,uint64_t elapsed_us);

#endif
