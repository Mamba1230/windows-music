#pragma once
#include <string>
#include <vector>

namespace wm {

struct AppInfo {
	std::string id;    // AUMID: stable identifier of the app that owns the media session
	std::string label; // human readable name shown in the property list
};

// Starts the watcher process and the local HTTP/SSE server.
bool core_start();
void core_stop();

std::string core_overlay_url(const std::string &instance);
std::vector<AppInfo> core_apps();
void core_set_config(const std::string &instance, const std::string &json);
void core_set_theme(const std::string &instance, const std::string &html_path);
void core_remove_config(const std::string &instance);

void register_music_source();

} // namespace wm
