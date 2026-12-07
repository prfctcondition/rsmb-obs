#include "rsmb-filter.h"

#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>

#define DEFAULT_BLUR_AMOUNT    1.10
#define DEFAULT_SAMPLES        12
#define DEFAULT_HUD_THRESHOLD  0.012
#define DEFAULT_MAX_VELOCITY   32.0
#define DEFAULT_EDGE_SHARPNESS 6.0
#define DEFAULT_DEBUG_VECTORS  false

struct rsmb_texrender_desc {
	size_t offset;
	enum gs_color_format format;
};

static const struct rsmb_texrender_desc k_texrender_table[] = {
	{offsetof(struct rsmb_filter_data, curr_tex), GS_RGBA},
	{offsetof(struct rsmb_filter_data, prev_tex), GS_RGBA},
	{offsetof(struct rsmb_filter_data, curr_luma_tex), GS_R16F},
	{offsetof(struct rsmb_filter_data, prev_luma_tex), GS_R16F},
	{offsetof(struct rsmb_filter_data, curr_luma8_tex), GS_R16F},
	{offsetof(struct rsmb_filter_data, prev_luma8_tex), GS_R16F},
	{offsetof(struct rsmb_filter_data, vel_coarse_tex), GS_RG16F},
	{offsetof(struct rsmb_filter_data, vel_tex), GS_RG16F},
	{offsetof(struct rsmb_filter_data, vel_smooth_tex), GS_RG16F},
	{offsetof(struct rsmb_filter_data, vel_dilated_tex), GS_RG16F},
	{offsetof(struct rsmb_filter_data, blur_tmp_tex), GS_RGBA16F},
};

struct rsmb_param_desc {
	const char *name;
	size_t offset;
};

static const struct rsmb_param_desc k_param_table[] = {
	{"curr_image", offsetof(struct rsmb_filter_data, param_curr_image)},
	{"prev_image", offsetof(struct rsmb_filter_data, param_prev_image)},
	{"curr_luma_image", offsetof(struct rsmb_filter_data, param_curr_luma_image)},
	{"prev_luma_image", offsetof(struct rsmb_filter_data, param_prev_luma_image)},
	{"curr_luma8_image", offsetof(struct rsmb_filter_data, param_curr_luma8_image)},
	{"prev_luma8_image", offsetof(struct rsmb_filter_data, param_prev_luma8_image)},
	{"vel_coarse_image", offsetof(struct rsmb_filter_data, param_vel_coarse_image)},
	{"vel_image", offsetof(struct rsmb_filter_data, param_vel_image)},
	{"vel_dilated_image", offsetof(struct rsmb_filter_data, param_vel_dilated_image)},
	{"blur_tmp_image", offsetof(struct rsmb_filter_data, param_blur_tmp_image)},
	{"texel_size", offsetof(struct rsmb_filter_data, param_texel_size)},
	{"quarter_texel_size", offsetof(struct rsmb_filter_data, param_quarter_texel_size)},
	{"eighth_texel_size", offsetof(struct rsmb_filter_data, param_eighth_texel_size)},
	{"resolution", offsetof(struct rsmb_filter_data, param_resolution)},
	{"blur_amount", offsetof(struct rsmb_filter_data, param_blur_amount)},
	{"samples", offsetof(struct rsmb_filter_data, param_samples)},
	{"hud_threshold", offsetof(struct rsmb_filter_data, param_hud_threshold)},
	{"max_velocity", offsetof(struct rsmb_filter_data, param_max_velocity)},
	{"edge_sharpness", offsetof(struct rsmb_filter_data, param_edge_sharpness)},
};

static inline gs_texrender_t **rsmb_texrender_slot(struct rsmb_filter_data *ctx, size_t offset)
{
	return (gs_texrender_t **)((uint8_t *)ctx + offset);
}

static inline void rsmb_set_texture(gs_eparam_t *param, gs_texture_t *tex)
{
	if (param && tex)
		gs_effect_set_texture(param, tex);
}

static inline void rsmb_set_vec2(gs_eparam_t *param, const struct vec2 *v)
{
	if (param)
		gs_effect_set_vec2(param, v);
}

static inline void rsmb_set_float(gs_eparam_t *param, float v)
{
	if (param)
		gs_effect_set_float(param, v);
}

static inline void rsmb_set_int(gs_eparam_t *param, int v)
{
	if (param)
		gs_effect_set_int(param, v);
}

static inline void rsmb_swap_texrenders(gs_texrender_t **a, gs_texrender_t **b)
{
	gs_texrender_t *tmp = *a;
	*a = *b;
	*b = tmp;
}

static const char *rsmb_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("RSMBFilter.Name");
}

static void rsmb_reset_history(struct rsmb_filter_data *ctx)
{
	ctx->last_frame_time = 0;
	ctx->has_prev_frame = false;
	ctx->has_velocity = false;
}

static void rsmb_destroy_texrenders(struct rsmb_filter_data *ctx)
{
	for (size_t i = 0; i < sizeof(k_texrender_table) / sizeof(k_texrender_table[0]); i++) {
		gs_texrender_t **slot = rsmb_texrender_slot(ctx, k_texrender_table[i].offset);
		if (*slot) {
			gs_texrender_destroy(*slot);
			*slot = NULL;
		}
	}

	ctx->width = 0;
	ctx->height = 0;
	ctx->quarter_width = 0;
	ctx->quarter_height = 0;
	ctx->eighth_width = 0;
	ctx->eighth_height = 0;
	rsmb_reset_history(ctx);
}

static bool rsmb_ensure_texrenders(struct rsmb_filter_data *ctx, uint32_t width, uint32_t height)
{
	if (ctx->width == width && ctx->height == height && ctx->curr_tex)
		return true;

	rsmb_destroy_texrenders(ctx);

	uint32_t qw = width / 4;
	uint32_t qh = height / 4;
	if (qw < 1)
		qw = 1;
	if (qh < 1)
		qh = 1;

	uint32_t ew = qw / 2;
	uint32_t eh = qh / 2;
	if (ew < 1)
		ew = 1;
	if (eh < 1)
		eh = 1;

	for (size_t i = 0; i < sizeof(k_texrender_table) / sizeof(k_texrender_table[0]); i++) {
		gs_texrender_t **slot = rsmb_texrender_slot(ctx, k_texrender_table[i].offset);
		*slot = gs_texrender_create(k_texrender_table[i].format, GS_ZS_NONE);
		if (!*slot) {
			blog(LOG_ERROR, "[rsmb-obs] Failed to allocate gs_texrender_t targets (%ux%u)",
			     width, height);
			rsmb_destroy_texrenders(ctx);
			return false;
		}
	}

	ctx->width = width;
	ctx->height = height;
	ctx->quarter_width = qw;
	ctx->quarter_height = qh;
	ctx->eighth_width = ew;
	ctx->eighth_height = eh;
	return true;
}

static void rsmb_update(void *data, obs_data_t *settings)
{
	struct rsmb_filter_data *ctx = data;

	struct rsmb_settings next;
	next.blur_amount = (float)obs_data_get_double(settings, "blur_amount");
	next.samples = (int)obs_data_get_int(settings, "samples");
	next.hud_threshold = (float)obs_data_get_double(settings, "hud_threshold");
	next.max_velocity = (float)obs_data_get_double(settings, "max_velocity");
	next.edge_sharpness = (float)obs_data_get_double(settings, "edge_sharpness");
	next.debug_vectors = obs_data_get_bool(settings, "debug_vectors");

	if (next.samples < 4)
		next.samples = 4;
	else if (next.samples > 24)
		next.samples = 24;

	pthread_mutex_lock(&ctx->settings_mutex);
	ctx->settings = next;
	pthread_mutex_unlock(&ctx->settings_mutex);
}

static void *rsmb_create(obs_data_t *settings, obs_source_t *context)
{
	struct rsmb_filter_data *ctx = bzalloc(sizeof(struct rsmb_filter_data));
	ctx->context = context;

	if (pthread_mutex_init(&ctx->settings_mutex, NULL) != 0) {
		blog(LOG_ERROR, "[rsmb-obs] Failed to initialize settings mutex");
		bfree(ctx);
		return NULL;
	}

	char *effect_path = obs_module_file("effects/rsmb_motion_blur.effect");
	if (!effect_path) {
		blog(LOG_ERROR, "[rsmb-obs] Could not locate effects/rsmb_motion_blur.effect");
		pthread_mutex_destroy(&ctx->settings_mutex);
		bfree(ctx);
		return NULL;
	}

	obs_enter_graphics();
	ctx->effect = gs_effect_create_from_file(effect_path, NULL);
	obs_leave_graphics();
	bfree(effect_path);

	if (!ctx->effect) {
		blog(LOG_ERROR, "[rsmb-obs] Failed to compile rsmb_motion_blur.effect");
		pthread_mutex_destroy(&ctx->settings_mutex);
		bfree(ctx);
		return NULL;
	}

	for (size_t i = 0; i < sizeof(k_param_table) / sizeof(k_param_table[0]); i++) {
		gs_eparam_t **dst = (gs_eparam_t **)((uint8_t *)ctx + k_param_table[i].offset);
		*dst = gs_effect_get_param_by_name(ctx->effect, k_param_table[i].name);
	}

	rsmb_update(ctx, settings);
	return ctx;
}

static void rsmb_destroy(void *data)
{
	struct rsmb_filter_data *ctx = data;
	if (!ctx)
		return;

	obs_enter_graphics();
	rsmb_destroy_texrenders(ctx);
	if (ctx->effect) {
		gs_effect_destroy(ctx->effect);
		ctx->effect = NULL;
	}
	obs_leave_graphics();

	pthread_mutex_destroy(&ctx->settings_mutex);
	bfree(ctx);
}

static void rsmb_hide_or_deactivate(void *data)
{
	struct rsmb_filter_data *ctx = data;
	if (ctx)
		rsmb_reset_history(ctx);
}

static void rsmb_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, "blur_amount", DEFAULT_BLUR_AMOUNT);
	obs_data_set_default_int(settings, "samples", DEFAULT_SAMPLES);
	obs_data_set_default_double(settings, "hud_threshold", DEFAULT_HUD_THRESHOLD);
	obs_data_set_default_double(settings, "max_velocity", DEFAULT_MAX_VELOCITY);
	obs_data_set_default_double(settings, "edge_sharpness", DEFAULT_EDGE_SHARPNESS);
	obs_data_set_default_bool(settings, "debug_vectors", DEFAULT_DEBUG_VECTORS);
}

static obs_properties_t *rsmb_properties(void *unused)
{
	UNUSED_PARAMETER(unused);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_float_slider(props, "blur_amount",
					    obs_module_text("RSMBFilter.BlurAmount"),
					    0.0, 3.0, 0.05);
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.BlurAmount.Desc"));

	p = obs_properties_add_int_slider(props, "samples",
					  obs_module_text("RSMBFilter.Samples"),
					  4, 24, 2);
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.Samples.Desc"));

	p = obs_properties_add_float_slider(props, "hud_threshold",
					    obs_module_text("RSMBFilter.HudThreshold"),
					    0.000, 0.060, 0.001);
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.HudThreshold.Desc"));

	p = obs_properties_add_float_slider(props, "max_velocity",
					    obs_module_text("RSMBFilter.MaxVelocity"),
					    5.0, 80.0, 1.0);
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.MaxVelocity.Desc"));

	p = obs_properties_add_float_slider(props, "edge_sharpness",
					    obs_module_text("RSMBFilter.EdgeSharpness"),
					    0.0, 20.0, 0.5);
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.EdgeSharpness.Desc"));

	p = obs_properties_add_bool(props, "debug_vectors",
				    obs_module_text("RSMBFilter.DebugVectors"));
	obs_property_set_long_description(p, obs_module_text("RSMBFilter.DebugVectors.Desc"));

	return props;
}

static void rsmb_draw_fullscreen_pass(gs_effect_t *effect, const char *tech_name,
				      gs_texrender_t *dest, uint32_t w, uint32_t h)
{
	gs_texrender_reset(dest);
	if (!gs_texrender_begin(dest, w, h))
		return;

	struct vec4 clear_color;
	vec4_zero(&clear_color);

	gs_viewport_push();
	gs_projection_push();
	gs_matrix_push();
	gs_blend_state_push();

	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_set_viewport(0, 0, (int)w, (int)h);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
	gs_matrix_identity();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

	while (gs_effect_loop(effect, tech_name))
		gs_draw_sprite(NULL, 0, w, h);

	gs_blend_state_pop();
	gs_matrix_pop();
	gs_projection_pop();
	gs_viewport_pop();

	gs_texrender_end(dest);
}

static void rsmb_draw_to_active_target(gs_effect_t *effect, const char *tech_name,
				       uint32_t w, uint32_t h)
{
	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	while (gs_effect_loop(effect, tech_name))
		gs_draw_sprite(NULL, 0, w, h);

	gs_blend_state_pop();
}

static void rsmb_draw_passthrough(gs_texture_t *tex, uint32_t w, uint32_t h)
{
	gs_effect_t *default_effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	if (!default_effect || !tex)
		return;

	rsmb_set_texture(gs_effect_get_param_by_name(default_effect, "image"), tex);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	while (gs_effect_loop(default_effect, "Draw"))
		gs_draw_sprite(tex, 0, w, h);

	gs_blend_state_pop();
}

static bool rsmb_capture_upstream(struct rsmb_filter_data *ctx, obs_source_t *target,
				  obs_source_t *parent, uint32_t width, uint32_t height)
{
	gs_texrender_reset(ctx->curr_tex);
	if (!gs_texrender_begin(ctx->curr_tex, width, height))
		return false;

	struct vec4 clear_color;
	vec4_zero(&clear_color);

	gs_viewport_push();
	gs_projection_push();
	gs_matrix_push();
	gs_blend_state_push();

	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_set_viewport(0, 0, (int)width, (int)height);
	gs_ortho(0.0f, (float)width, 0.0f, (float)height, -100.0f, 100.0f);
	gs_matrix_identity();
	gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA,
				   GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	uint32_t parent_flags = obs_source_get_output_flags(parent);
	bool custom_draw = (parent_flags & OBS_SOURCE_CUSTOM_DRAW) != 0;
	bool async = (parent_flags & OBS_SOURCE_ASYNC) != 0;

	if (target == parent && !custom_draw && !async)
		obs_source_default_render(target);
	else
		obs_source_video_render(target);

	gs_blend_state_pop();
	gs_matrix_pop();
	gs_projection_pop();
	gs_viewport_pop();

	gs_texrender_end(ctx->curr_tex);
	return true;
}

static void rsmb_run_flow_passes(struct rsmb_filter_data *ctx, gs_texture_t *curr_texture,
				 const struct vec2 *texel_size,
				 const struct vec2 *quarter_texel_size,
				 const struct vec2 *eighth_texel_size,
				 const struct vec2 *resolution)
{
	/* Pass 0a: 4x4 box-filtered Luma (1/4 res) */
	rsmb_set_texture(ctx->param_curr_image, curr_texture);
	rsmb_set_vec2(ctx->param_texel_size, texel_size);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechDownsampleLuma4", ctx->curr_luma_tex,
				  ctx->quarter_width, ctx->quarter_height);

	/* Pass 0b: 2x2 box-filtered Luma (1/8 res) */
	gs_texture_t *curr_luma = gs_texrender_get_texture(ctx->curr_luma_tex);
	rsmb_set_texture(ctx->param_curr_luma_image, curr_luma);
	rsmb_set_vec2(ctx->param_quarter_texel_size, quarter_texel_size);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechDownsampleLuma8", ctx->curr_luma8_tex,
				  ctx->eighth_width, ctx->eighth_height);

	if (!ctx->has_prev_frame) {
		ctx->has_prev_frame = true;
		ctx->has_velocity = false;
		return;
	}

	gs_texture_t *prev_luma = gs_texrender_get_texture(ctx->prev_luma_tex);
	gs_texture_t *curr_luma8 = gs_texrender_get_texture(ctx->curr_luma8_tex);
	gs_texture_t *prev_luma8 = gs_texrender_get_texture(ctx->prev_luma8_tex);
	if (!curr_luma || !prev_luma || !curr_luma8 || !prev_luma8) {
		ctx->has_velocity = false;
		return;
	}

	/* Pass 1a: Coarse Optical Flow at 1/8 resolution (+/-40 px) */
	rsmb_set_texture(ctx->param_curr_luma8_image, curr_luma8);
	rsmb_set_texture(ctx->param_prev_luma8_image, prev_luma8);
	rsmb_set_vec2(ctx->param_eighth_texel_size, eighth_texel_size);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechMotionCoarse", ctx->vel_coarse_tex,
				  ctx->eighth_width, ctx->eighth_height);

	/* Pass 1b: 1/4-res Local Refinement + Sub-Pixel Parabolic Interpolation */
	rsmb_set_texture(ctx->param_curr_luma_image, curr_luma);
	rsmb_set_texture(ctx->param_prev_luma_image, prev_luma);
	rsmb_set_texture(ctx->param_vel_coarse_image,
			 gs_texrender_get_texture(ctx->vel_coarse_tex));
	rsmb_set_vec2(ctx->param_quarter_texel_size, quarter_texel_size);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechMotionRefine", ctx->vel_tex,
				  ctx->quarter_width, ctx->quarter_height);

	/* Pass 2a: 3x3 Vector Medoid + Agreement-Weighted Smoothing (1/4 res) */
	rsmb_set_texture(ctx->param_vel_image, gs_texrender_get_texture(ctx->vel_tex));
	rsmb_set_vec2(ctx->param_quarter_texel_size, quarter_texel_size);
	rsmb_set_vec2(ctx->param_resolution, resolution);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechVelocitySmooth", ctx->vel_smooth_tex,
				  ctx->quarter_width, ctx->quarter_height);

	/* Pass 2b: 5x5 Neighbor-Max Velocity Dilation for trailing dash wake */
	rsmb_set_texture(ctx->param_vel_image, gs_texrender_get_texture(ctx->vel_smooth_tex));
	rsmb_set_vec2(ctx->param_quarter_texel_size, quarter_texel_size);
	rsmb_draw_fullscreen_pass(ctx->effect, "TechVelocityDilate", ctx->vel_dilated_tex,
				  ctx->quarter_width, ctx->quarter_height);

	ctx->has_velocity = true;
}

static void rsmb_bind_blur_common(struct rsmb_filter_data *ctx, gs_texture_t *curr_texture,
				  gs_texture_t *vel_smooth_texture,
				  gs_texture_t *vel_dilated_texture,
				  const struct vec2 *texel_size, const struct vec2 *resolution,
				  const struct rsmb_settings *cfg)
{
	rsmb_set_texture(ctx->param_curr_image, curr_texture);
	rsmb_set_texture(ctx->param_vel_image, vel_smooth_texture);
	rsmb_set_texture(ctx->param_vel_dilated_image, vel_dilated_texture);
	rsmb_set_vec2(ctx->param_texel_size, texel_size);
	rsmb_set_vec2(ctx->param_resolution, resolution);
	rsmb_set_float(ctx->param_max_velocity, cfg->max_velocity);
}

static void rsmb_video_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct rsmb_filter_data *ctx = data;
	obs_source_t *target = obs_filter_get_target(ctx->context);
	obs_source_t *parent = obs_filter_get_parent(ctx->context);

	if (!target || !parent || !ctx->effect) {
		obs_source_skip_video_filter(ctx->context);
		return;
	}

	struct rsmb_settings cfg;
	pthread_mutex_lock(&ctx->settings_mutex);
	cfg = ctx->settings;
	pthread_mutex_unlock(&ctx->settings_mutex);

	/* Zero GPU cost bypass when blur is turned off and debug view is inactive */
	if (cfg.blur_amount <= 0.0001f && !cfg.debug_vectors) {
		rsmb_reset_history(ctx);
		obs_source_skip_video_filter(ctx->context);
		return;
	}

	uint32_t width = obs_source_get_base_width(target);
	uint32_t height = obs_source_get_base_height(target);
	if (width == 0 || height == 0 || !rsmb_ensure_texrenders(ctx, width, height)) {
		obs_source_skip_video_filter(ctx->context);
		return;
	}

	struct vec2 texel_size;
	struct vec2 quarter_texel_size;
	struct vec2 eighth_texel_size;
	struct vec2 resolution;
	vec2_set(&texel_size, 1.0f / (float)width, 1.0f / (float)height);
	vec2_set(&quarter_texel_size, 1.0f / (float)ctx->quarter_width,
		 1.0f / (float)ctx->quarter_height);
	vec2_set(&eighth_texel_size, 1.0f / (float)ctx->eighth_width,
		 1.0f / (float)ctx->eighth_height);
	vec2_set(&resolution, (float)width, (float)height);

	/* Deduplicate multiple renders within the same OBS video tick */
	uint64_t frame_time = obs_get_video_frame_time();
	bool is_new_frame = !ctx->has_prev_frame || (frame_time == 0) ||
			    (frame_time != ctx->last_frame_time);

	if (is_new_frame) {
		if (ctx->has_prev_frame) {
			rsmb_swap_texrenders(&ctx->prev_tex, &ctx->curr_tex);
			rsmb_swap_texrenders(&ctx->prev_luma_tex, &ctx->curr_luma_tex);
			rsmb_swap_texrenders(&ctx->prev_luma8_tex, &ctx->curr_luma8_tex);
		}

		if (!rsmb_capture_upstream(ctx, target, parent, width, height)) {
			obs_source_skip_video_filter(ctx->context);
			return;
		}

		gs_texture_t *curr_texture = gs_texrender_get_texture(ctx->curr_tex);
		if (!curr_texture) {
			obs_source_skip_video_filter(ctx->context);
			return;
		}

		ctx->last_frame_time = frame_time;
		rsmb_run_flow_passes(ctx, curr_texture, &texel_size, &quarter_texel_size,
				     &eighth_texel_size, &resolution);
	}

	gs_texture_t *curr_texture = gs_texrender_get_texture(ctx->curr_tex);
	gs_texture_t *prev_texture = gs_texrender_get_texture(ctx->prev_tex);
	gs_texture_t *vel_smooth_texture = gs_texrender_get_texture(ctx->vel_smooth_tex);
	gs_texture_t *vel_dilated_texture = gs_texrender_get_texture(ctx->vel_dilated_tex);

	if (!curr_texture) {
		obs_source_skip_video_filter(ctx->context);
		return;
	}

	if (!ctx->has_velocity || !prev_texture || !vel_smooth_texture || !vel_dilated_texture) {
		rsmb_draw_passthrough(curr_texture, width, height);
		return;
	}

	if (cfg.debug_vectors) {
		rsmb_bind_blur_common(ctx, curr_texture, vel_smooth_texture, vel_dilated_texture,
				      &texel_size, &resolution, &cfg);
		rsmb_set_texture(ctx->param_prev_image, prev_texture);
		rsmb_set_float(ctx->param_hud_threshold, cfg.hud_threshold);
		rsmb_draw_to_active_target(ctx->effect, "TechMotionDebug", width, height);
		return;
	}

	/* Pass 3A: Linear-Light Trailing Shutter + Velocity Wake -> blur_tmp_tex (GS_RGBA16F) */
	rsmb_bind_blur_common(ctx, curr_texture, vel_smooth_texture, vel_dilated_texture,
			      &texel_size, &resolution, &cfg);
	rsmb_set_texture(ctx->param_prev_image, prev_texture);
	rsmb_set_float(ctx->param_blur_amount, cfg.blur_amount);
	rsmb_set_int(ctx->param_samples, cfg.samples);
	rsmb_set_float(ctx->param_hud_threshold, cfg.hud_threshold);
	rsmb_set_float(ctx->param_edge_sharpness, cfg.edge_sharpness);

	rsmb_draw_fullscreen_pass(ctx->effect, "TechMotionBlurPass1", ctx->blur_tmp_tex,
				  width, height);

	/* Pass 3B: 9-tap Sub-Step Convolution + Linear -> sRGB to active OBS target */
	gs_texture_t *blur_tmp_texture = gs_texrender_get_texture(ctx->blur_tmp_tex);
	if (!blur_tmp_texture) {
		rsmb_draw_passthrough(curr_texture, width, height);
		return;
	}

	rsmb_bind_blur_common(ctx, curr_texture, vel_smooth_texture, vel_dilated_texture,
			      &texel_size, &resolution, &cfg);
	rsmb_set_texture(ctx->param_blur_tmp_image, blur_tmp_texture);
	rsmb_set_float(ctx->param_blur_amount, cfg.blur_amount);
	rsmb_set_int(ctx->param_samples, cfg.samples);

	rsmb_draw_to_active_target(ctx->effect, "TechMotionBlurPass2", width, height);
}

struct obs_source_info rsmb_filter_info = {
	.id = "rsmb_motion_blur_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = rsmb_get_name,
	.create = rsmb_create,
	.destroy = rsmb_destroy,
	.update = rsmb_update,
	.get_defaults = rsmb_defaults,
	.get_properties = rsmb_properties,
	.video_render = rsmb_video_render,
	.hide = rsmb_hide_or_deactivate,
	.deactivate = rsmb_hide_or_deactivate,
};
