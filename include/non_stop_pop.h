/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NON_STOP_POP_H
#define NON_STOP_POP_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NSP_ABI 2u
/* The title adapter supplies snapshots; no game addresses cross this API.
 * Single game-thread producer for publish/command, one metadata reader.
 * destroy joins the broadcast worker before returning.
 * All timestamps use CLOCK_MONOTONIC nanoseconds. */
enum nsp_flags {
    NSP_VALID=1, NSP_SELECTED=2, NSP_POWERED=4, NSP_PAUSED=8,
    NSP_INTERIOR=16, NSP_HEADPHONES=32, NSP_PORTABLE=64,
    NSP_DIALOGUE=128, NSP_CINEMATIC=256, NSP_FOCUSED=512, NSP_WHEEL=1024
};
enum nsp_command { NSP_NEXT=1, NSP_PREVIOUS=2, NSP_TOGGLE=3 };
typedef struct nsp_vec3 { float x,y,z; } nsp_vec3;
typedef struct nsp_state {
    uint32_t size, abi, flags, reserved;
    uint64_t timestamp_ns;
    nsp_vec3 source, listener, camera, camera_right;
    float receiver_volume; /* 0..1, portable Low/Medium/Loud mapped by adapter */
    float radio_volume; /* 0..1, title's combined radio and master volume */
} nsp_state;
typedef struct nsp_info {
    uint32_t size, abi;
    char title[512], artist[512], status[256];
    uint64_t rendered_frames, skipped_frames, underruns, overruns;
    uint32_t segments, playing;
} nsp_info;
/* Host-owned 48 kHz stereo f32 output. Callbacks must be thread-safe and remain
 * valid until destroy returns. write returns the number of accepted samples;
 * queued returns the frames written but not yet played. */
typedef struct nsp_output {
    void *context;
    size_t (*write)(void *, const float *, size_t);
    void (*flush)(void *);
    size_t (*queued)(void *);
} nsp_output;
typedef struct nsp_runtime nsp_runtime;
typedef struct nsp_personal_input {
    uint64_t now_ms, label_at, prompt_at;
    uint32_t flags, shortcut, station, prompt, volume, style_off;
} nsp_personal_input;
uint64_t non_stop_pop_now(void);
/* library_dir holds station.tsv and the audio it lists. Returns NULL and writes
 * an error on failure. No callbacks into the host except through output. */
nsp_runtime *non_stop_pop_create(const char *library_dir, const nsp_output *output, char *error, uint32_t error_size);
int32_t non_stop_pop_publish(nsp_runtime *, const nsp_state *);
int32_t non_stop_pop_command(nsp_runtime *, uint32_t command);
int32_t non_stop_pop_info(nsp_runtime *, nsp_info *);
void non_stop_pop_set_pause(nsp_runtime *, int32_t paused);
void non_stop_pop_destroy(nsp_runtime *);
#ifdef __cplusplus
}
#endif
#endif
