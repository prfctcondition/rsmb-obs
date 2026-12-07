#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/threading.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct rsmb_settings {
	float blur_amount;
	int samples;
	float hud_threshold;
	float max_velocity;
	float edge_sharpness;
	bool debug_vectors;
};

struct rsmb_filter_data {
	obs_source_t *context;

	pthread_mutex_t settings_mutex;
	struct rsmb_settings settings;

	gs_effect_t *effect;

	/* Cached shader uniform handles */
	gs_eparam_t *param_curr_image;
	gs_eparam_t *param_prev_image;
	gs_eparam_t *param_curr_luma_image;
	gs_eparam_t *param_prev_luma_image;
	gs_eparam_t *param_curr_luma8_image;
	gs_eparam_t *param_prev_luma8_image;
	gs_eparam_t *param_vel_coarse_image;
	gs_eparam_t *param_vel_image;
	gs_eparam_t *param_vel_dilated_image;
	gs_eparam_t *param_blur_tmp_image;
	gs_eparam_t *param_texel_size;
	gs_eparam_t *param_quarter_texel_size;
	gs_eparam_t *param_eighth_texel_size;
	gs_eparam_t *param_resolution;
	gs_eparam_t *param_blur_amount;
	gs_eparam_t *param_samples;
	gs_eparam_t *param_hud_threshold;
	gs_eparam_t *param_max_velocity;
	gs_eparam_t *param_edge_sharpness;

	/* Render targets (owned by graphics thread) */
	gs_texrender_t *curr_tex;
	gs_texrender_t *prev_tex;
	gs_texrender_t *curr_luma_tex;
	gs_texrender_t *prev_luma_tex;
	gs_texrender_t *curr_luma8_tex;
	gs_texrender_t *prev_luma8_tex;
	gs_texrender_t *vel_coarse_tex;
	gs_texrender_t *vel_tex;
	gs_texrender_t *vel_smooth_tex;
	gs_texrender_t *vel_dilated_tex;
	gs_texrender_t *blur_tmp_tex;

	uint32_t width;
	uint32_t height;
	uint32_t quarter_width;
	uint32_t quarter_height;
	uint32_t eighth_width;
	uint32_t eighth_height;
	uint64_t last_frame_time;
	bool has_prev_frame;
	bool has_velocity;
};

extern struct obs_source_info rsmb_filter_info;

#ifdef __cplusplus
}
#endif
