#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace wm {

// Runs MusicWatcher.exe as a hidden child process and delivers every stdout line.
// The child is bound to a Job Object, so it dies together with OBS even if OBS crashes.
class Watcher {
public:
	using LineCb = std::function<void(const std::string &)>;

	bool start(const std::string &exe_utf8, const std::string &cover_dir_utf8, LineCb cb);
	void stop();

private:
	void run();
	void spawn_and_read();

	std::string exe_, coverDir_;
	LineCb cb_;
	std::thread thread_;
	std::atomic<bool> stop_{false};
	std::atomic<bool> running_{false};
	std::mutex mu_;
	void *job_ = nullptr;
	void *proc_ = nullptr;
	void *stdinW_ = nullptr;
};

} // namespace wm
