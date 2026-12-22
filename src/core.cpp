#include "core.h"
#include "server.h"
#include "watcher.h"

#include <obs-module.h>
#include <plugin-support.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <cstring>
#include <mutex>

namespace wm {

namespace {

struct Core {
	Server server;
	Watcher watcher;
	std::mutex mu;
	std::vector<AppInfo> apps;
};

Core *g = nullptr;

std::string take(char *p)
{
	std::string s = p ? p : "";
	bfree(p);
	return s;
}

void on_line(const std::string &line)
{
	if (!g)
		return;
	obs_data_t *d = obs_data_create_from_json(line.c_str());
	if (!d)
		return;

	if (strcmp(obs_data_get_string(d, "type"), "sessions") == 0) {
		std::vector<AppInfo> apps;
		obs_data_array_t *arr = obs_data_get_array(d, "sessions");
		if (arr) {
			size_t n = obs_data_array_count(arr);
			for (size_t i = 0; i < n; i++) {
				obs_data_t *it = obs_data_array_item(arr, i);
				std::string id = obs_data_get_string(it, "id");
				std::string app = obs_data_get_string(it, "app");
				obs_data_release(it);
				if (id.empty())
					continue;
				bool dup = false;
				for (auto &a : apps)
					dup = dup || a.id == id;
				if (!dup)
					apps.push_back({id, app.empty() ? id : app});
			}
			obs_data_array_release(arr);
		}
		{
			std::lock_guard<std::mutex> lk(g->mu);
			g->apps = std::move(apps);
		}
		g->server.publish_sessions(line);
	}
	obs_data_release(d);
}

} // namespace

bool core_start()
{
	if (g)
		return true;
	g = new Core;

	std::string coverDir = take(obs_module_config_path("covers"));
	std::string overlay = take(obs_module_file("overlay.html"));
	std::string exe = take(obs_module_file("watcher/MusicWatcher.exe"));

	if (coverDir.empty() || overlay.empty()) {
		obs_log(LOG_ERROR, "cannot resolve plugin paths");
		return false;
	}
	os_mkdirs(coverDir.c_str());

	if (!g->server.start(overlay, coverDir)) {
		obs_log(LOG_ERROR, "cannot start local server");
		return false;
	}
	obs_log(LOG_INFO, "overlay server on 127.0.0.1:%d", g->server.port());

	if (exe.empty()) {
		obs_log(LOG_ERROR, "watcher/MusicWatcher.exe is missing from the plugin data folder");
		return true; // overlay still opens, it just stays empty
	}
	g->watcher.start(exe, coverDir, on_line);
	return true;
}

void core_stop()
{
	if (!g)
		return;
	g->watcher.stop();
	g->server.stop();
	delete g;
	g = nullptr;
}

std::string core_overlay_url(const std::string &instance)
{
	int port = g ? g->server.port() : 0;
	return "http://127.0.0.1:" + std::to_string(port) + "/overlay?id=" + instance;
}

std::vector<AppInfo> core_apps()
{
	if (!g)
		return {};
	std::lock_guard<std::mutex> lk(g->mu);
	return g->apps;
}

void core_set_config(const std::string &instance, const std::string &json)
{
	if (g)
		g->server.set_config(instance, json);
}

void core_set_theme(const std::string &instance, const std::string &html_path)
{
	if (g)
		g->server.set_theme(instance, html_path);
}

void core_remove_config(const std::string &instance)
{
	if (g)
		g->server.remove_config(instance);
}

} // namespace wm
