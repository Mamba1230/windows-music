#pragma once
#include <memory>
#include <string>

namespace wm {

// Local HTTP server bound to 127.0.0.1:
//   GET /overlay?id=X   -> overlay.html
//   GET /events?id=X    -> Server-Sent Events: "config" (per source) and "sessions" (shared)
//   GET /cover/<name>   -> cover image written by the watcher
class Server {
public:
	Server();
	~Server();

	bool start(const std::string &overlay_path, const std::string &cover_dir);
	void stop();
	int port() const;

	void publish_sessions(const std::string &json);
	void set_config(const std::string &id, const std::string &json);
	void set_theme(const std::string &id, const std::string &html_path); // "" = built-in overlay
	void remove_config(const std::string &id);

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};

} // namespace wm
