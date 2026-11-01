#ifndef __PLAY_MEDIA_H__
#define __PLAY_MEDIA_H__

#ifdef __cplusplus
extern "C" {
#endif

enum AV_CODEC {
    AV_CODEC_UNKNOWN = 0,
    AV_CODEC_H264,
    AV_CODEC_MJPEG
};

enum {
    TYPE_NONE = 0,
    TYPE_VIDEO,
    TYPE_AUDIO
};

typedef void* p_play_source;

p_play_source create_playing(const char *filename);
int read_playing_data(p_play_source play, void **data, int *size);
void reset_read_playing_data(void *data);
void set_playing_time(p_play_source play, int time);
void destory_playing(p_play_source play);
enum AV_CODEC read_playing_av_type(p_play_source play, int type);
int read_playing_video_resolution(p_play_source play, int *width, int *height);
int read_playing_video_frames_num(p_play_source play, int *frames_num);
int read_playing_video_fps(p_play_source play, int *fps);

#ifdef __cplusplus
}
#endif

#endif /* __PLAY_MEDIA_H__ */
