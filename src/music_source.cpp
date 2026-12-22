// "Windows Music" source: a thin wrapper that renders an internal Browser Source
// pointed at the local overlay server, and feeds it its own settings over SSE.
#include "core.h"

#include <obs-module.h>
#include <plugin-support.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <cstdint>
#include <string>

namespace wm {
namespace {

struct Src {
	obs_source_t *self = nullptr;
	obs_source_t *child = nullptr;
	std::string instance;
	bool showing = false;
	bool active = false;
	bool ready = false; // false while create() is still running
	std::atomic<float> refresh_in{0.0f};
	uint32_t w = 1920;
	uint32_t h = 1080;
};

const char *T(const char *key)
{
	return obs_module_text(key);
}

const char *src_name(void *)
{
	return T("Source.Name");
}

void apply_size(Src *s, obs_data_t *settings)
{
	s->w = (uint32_t)std::clamp<long long>(obs_data_get_int(settings, "width"), 64, 7680);
	s->h = (uint32_t)std::clamp<long long>(obs_data_get_int(settings, "height"), 64, 4320);
}

// Reloads every Browser Source (the internal one and any the user added by hand) that shows
// this instance's overlay, so a changed setting never needs a manual refresh in OBS.
bool refresh_enum(void *param, obs_source_t *src)
{
	const std::string &needle = *static_cast<const std::string *>(param);
	if (strcmp(obs_source_get_id(src), "browser_source") != 0)
		return true;
	obs_data_t *st = obs_source_get_settings(src);
	std::string url = obs_data_get_string(st, "url");
	obs_data_release(st);
	if (url.find(needle) == std::string::npos)
		return true;
	obs_properties_t *pr = obs_source_properties(src);
	obs_property_t *btn = pr ? obs_properties_get(pr, "refreshnocache") : nullptr;
	if (btn)
		obs_property_button_clicked(btn, src);
	obs_properties_destroy(pr);
	return true;
}

void refresh_task(void *param)
{
	std::unique_ptr<std::string> needle(static_cast<std::string *>(param));
	obs_enum_all_sources(refresh_enum, needle.get());
}

// Debounced: sliders fire many updates, we reload once after the last one.
void schedule_refresh(Src *s)
{
	s->refresh_in = 0.5f;
}

void src_tick(void *data, float seconds)
{
	auto *s = static_cast<Src *>(data);
	float left = s->refresh_in.load();
	if (left <= 0.0f)
		return;
	left -= seconds;
	s->refresh_in = left;
	if (left <= 0.0f)
		obs_queue_task(OBS_TASK_UI, refresh_task, new std::string("/overlay?id=" + s->instance), false);
}

void src_update(void *data, obs_data_t *settings)
{
	auto *s = static_cast<Src *>(data);
	apply_size(s, settings);

	obs_data_set_string(settings, "url_view", core_overlay_url(s->instance).c_str());
	core_set_theme(s->instance, obs_data_get_string(settings, "custom_html"));
	// the overlay reads the very same keys, so the settings are its config
	core_set_config(s->instance, obs_data_get_json(settings));

	if (s->child) {
		obs_data_t *bs = obs_data_create();
		obs_data_set_int(bs, "width", s->w);
		obs_data_set_int(bs, "height", s->h);
		obs_data_set_bool(bs, "fps_custom", true);
		obs_data_set_int(bs, "fps", std::clamp<long long>(obs_data_get_int(settings, "fps"), 1, 60));
		obs_source_update(s->child, bs);
		obs_data_release(bs);
	}
	if (s->ready)
		schedule_refresh(s);
}

void *src_create(obs_data_t *settings, obs_source_t *self)
{
	auto *s = new Src;
	s->self = self;

	// The source UUID survives OBS restarts, so a URL pasted into a manual Browser Source stays valid.
	const char *uuid = obs_source_get_uuid(self);
	if (uuid && *uuid) {
		s->instance = std::string("u") + uuid;
	} else {
		char id[40];
		snprintf(id, sizeof(id), "s%llx", (unsigned long long)(uintptr_t)self);
		s->instance = id;
	}

	obs_data_t *bs = obs_data_create();
	obs_data_set_string(bs, "url", core_overlay_url(s->instance).c_str());
	obs_data_set_int(bs, "width", 1920);
	obs_data_set_int(bs, "height", 1080);
	obs_data_set_bool(bs, "fps_custom", true);
	obs_data_set_int(bs, "fps", 30);
	obs_data_set_bool(bs, "shutdown", false);
	obs_data_set_bool(bs, "restart_when_active", false);
	obs_data_set_bool(bs, "reroute_audio", false);
	obs_data_set_bool(bs, "is_local_file", false);
	obs_data_set_string(bs, "css", "body { background-color: rgba(0, 0, 0, 0); margin: 0; overflow: hidden; }");
	s->child = obs_source_create_private("browser_source", "Windows Music (browser)", bs);
	obs_data_release(bs);

	if (!s->child)
		obs_log(LOG_WARNING, "browser_source is not available; add a Browser Source manually with the URL shown in properties");

	src_update(s, settings);
	s->ready = true;
	obs_log(LOG_INFO, "source created, overlay id %s, internal browser: %s", s->instance.c_str(),
		s->child ? "yes" : "NO");
	return s;
}

void src_destroy(void *data)
{
	auto *s = static_cast<Src *>(data);
	core_remove_config(s->instance);
	if (s->child) {
		if (s->active)
			obs_source_dec_active(s->child);
		if (s->showing)
			obs_source_dec_showing(s->child);
		obs_source_release(s->child);
	}
	delete s;
}

void src_show(void *data)
{
	auto *s = static_cast<Src *>(data);
	if (s->child && !s->showing)
		obs_source_inc_showing(s->child);
	s->showing = true;
}

void src_hide(void *data)
{
	auto *s = static_cast<Src *>(data);
	if (s->child && s->showing)
		obs_source_dec_showing(s->child);
	s->showing = false;
}

void src_activate(void *data)
{
	auto *s = static_cast<Src *>(data);
	if (s->child && !s->active)
		obs_source_inc_active(s->child);
	s->active = true;
}

void src_deactivate(void *data)
{
	auto *s = static_cast<Src *>(data);
	if (s->child && s->active)
		obs_source_dec_active(s->child);
	s->active = false;
}

void src_render(void *data, gs_effect_t *)
{
	auto *s = static_cast<Src *>(data);
	if (s->child)
		obs_source_video_render(s->child);
}

uint32_t src_width(void *data)
{
	return static_cast<Src *>(data)->w;
}

uint32_t src_height(void *data)
{
	return static_cast<Src *>(data)->h;
}

void src_defaults(obs_data_t *d)
{
	obs_data_set_default_string(d, "app", "");
	obs_data_set_default_string(d, "style", "card");
	obs_data_set_default_bool(d, "show_cover", true);
	obs_data_set_default_string(d, "custom_html", "");
	obs_data_set_default_bool(d, "hide_paused", true);
	obs_data_set_default_int(d, "hide_delay", 0);
	obs_data_set_default_string(d, "position", "bl");
	obs_data_set_default_int(d, "pos_x", 0);
	obs_data_set_default_int(d, "pos_y", 100);
	obs_data_set_default_int(d, "margin", 24);
	obs_data_set_default_int(d, "scale", 100);
	obs_data_set_default_bool(d, "show_progress", true);
	obs_data_set_default_bool(d, "show_eq", true);
	obs_data_set_default_bool(d, "accent_from_cover", true);
	obs_data_set_default_int(d, "accent_color", 0xFF54B91D); // #1DB954 in OBS ABGR order
	obs_data_set_default_int(d, "width", 1920);
	obs_data_set_default_int(d, "height", 1080);
	obs_data_set_default_int(d, "fps", 30);
}

void fill_apps(obs_property_t *list, const char *saved)
{
	obs_property_list_clear(list);
	obs_property_list_add_string(list, T("App.Any"), "");
	bool found = saved[0] == '\0';
	for (const auto &a : core_apps()) {
		obs_property_list_add_string(list, a.label.c_str(), a.id.c_str());
		found = found || a.id == saved;
	}
	if (!found) { // keep a saved choice visible even when that app is closed right now
		std::string label = std::string(saved) + " " + T("App.NotRunning");
		obs_property_list_add_string(list, label.c_str(), saved);
	}
}

bool refresh_cb(obs_properties_t *props, obs_property_t *, void *data)
{
	auto *s = static_cast<Src *>(data);
	obs_data_t *st = obs_source_get_settings(s->self);
	fill_apps(obs_properties_get(props, "app"), obs_data_get_string(st, "app"));
	obs_data_release(st);
	return true;
}

void toggle_custom(obs_properties_t *props, obs_data_t *settings)
{
	bool custom = strcmp(obs_data_get_string(settings, "position"), "custom") == 0;
	obs_property_set_visible(obs_properties_get(props, "pos_x"), custom);
	obs_property_set_visible(obs_properties_get(props, "pos_y"), custom);
}

bool position_modified(obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	toggle_custom(props, settings);
	return true;
}

bool accent_modified(obs_properties_t *props, obs_property_t *, obs_data_t *settings)
{
	obs_property_set_visible(obs_properties_get(props, "accent_color"),
				 !obs_data_get_bool(settings, "accent_from_cover"));
	return true;
}

bool reload_cb(obs_properties_t *, obs_property_t *, void *data)
{
	schedule_refresh(static_cast<Src *>(data));
	return false;
}

obs_properties_t *src_properties(void *data)
{
	auto *s = static_cast<Src *>(data);
	obs_data_t *st = obs_source_get_settings(s->self);
	obs_properties_t *p = obs_properties_create();

	obs_property_t *app = obs_properties_add_list(p, "app", T("App"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	fill_apps(app, obs_data_get_string(st, "app"));
	obs_properties_add_button2(p, "refresh", T("App.Refresh"), refresh_cb, s);

	obs_properties_add_bool(p, "hide_paused", T("HidePaused"));
	obs_properties_add_int_slider(p, "hide_delay", T("HideDelay"), 0, 60, 1);

	obs_property_t *pos = obs_properties_add_list(p, "position", T("Position"), OBS_COMBO_TYPE_LIST,
						      OBS_COMBO_FORMAT_STRING);
	static const char *const keys[] = {"tl", "tc", "tr", "center", "bl", "bc", "br", "custom"};
	static const char *const names[] = {"Pos.TL", "Pos.TC", "Pos.TR", "Pos.Center",
					    "Pos.BL", "Pos.BC", "Pos.BR", "Pos.Custom"};
	for (int i = 0; i < 8; i++)
		obs_property_list_add_string(pos, T(names[i]), keys[i]);
	obs_property_set_modified_callback(pos, position_modified);
	obs_properties_add_int_slider(p, "pos_x", T("PosX"), 0, 100, 1);
	obs_properties_add_int_slider(p, "pos_y", T("PosY"), 0, 100, 1);
	toggle_custom(p, st);

	obs_properties_add_int_slider(p, "margin", T("Margin"), 0, 400, 1);
	obs_properties_add_int_slider(p, "scale", T("Scale"), 50, 300, 5);

	obs_property_t *style = obs_properties_add_list(p, "style", T("Style"), OBS_COMBO_TYPE_LIST,
							OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(style, T("Style.Card"), "card");
	obs_property_list_add_string(style, T("Style.Compact"), "compact");
	obs_property_list_add_string(style, T("Style.Minimal"), "minimal");
	obs_properties_add_bool(p, "show_cover", T("ShowCover"));
	obs_properties_add_bool(p, "show_progress", T("ShowProgress"));
	obs_properties_add_bool(p, "show_eq", T("ShowEq"));
	obs_property_t *acc = obs_properties_add_bool(p, "accent_from_cover", T("AccentFromCover"));
	obs_property_set_modified_callback(acc, accent_modified);
	obs_properties_add_color(p, "accent_color", T("AccentColor"));
	obs_property_set_visible(obs_properties_get(p, "accent_color"), !obs_data_get_bool(st, "accent_from_cover"));

	obs_properties_add_int(p, "width", T("Width"), 64, 7680, 1);
	obs_properties_add_int(p, "height", T("Height"), 64, 4320, 1);
	obs_properties_add_int_slider(p, "fps", T("Fps"), 1, 60, 1);
	obs_properties_add_path(p, "custom_html", T("CustomHtml"), OBS_PATH_FILE, "HTML (*.html *.htm)", nullptr);
	obs_properties_add_button2(p, "reload", T("Reload"), reload_cb, s);
	obs_properties_add_text(p, "url_view", T("Url"), OBS_TEXT_DEFAULT);

	obs_data_release(st);
	return p;
}

} // namespace

void register_music_source()
{
	static obs_source_info info = {};
	info.id = "windows_music_overlay";
	info.type = OBS_SOURCE_TYPE_INPUT;
	// CUSTOM_DRAW is required: otherwise libobs keeps its default effect active around video_render
	// and the nested Browser Source cannot start its own effect, so nothing gets drawn.
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB;
	info.icon_type = OBS_ICON_TYPE_BROWSER;
	info.get_name = src_name;
	info.create = src_create;
	info.destroy = src_destroy;
	info.update = src_update;
	info.get_defaults = src_defaults;
	info.get_properties = src_properties;
	info.show = src_show;
	info.hide = src_hide;
	info.activate = src_activate;
	info.deactivate = src_deactivate;
	info.video_render = src_render;
	info.video_tick = src_tick;
	info.get_width = src_width;
	info.get_height = src_height;
	obs_register_source(&info);
}

} // namespace wm
