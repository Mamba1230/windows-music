// httplib must come before any header that may pull in windows.h
#include "third_party/httplib.h"

#include "server.h"

#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace wm {

namespace {

struct Client {
	std::string id;
	std::mutex m;
	std::condition_variable cv;
	std::deque<std::string> q;
	bool closed = false;
};

std::string read_file(const std::string &path)
{
	std::string out;
	FILE *f = os_fopen(path.c_str(), "rb");
	if (!f)
		return out;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n > 0) {
		out.resize((size_t)n);
		size_t got = fread(&out[0], 1, (size_t)n, f);
		out.resize(got);
	}
	fclose(f);
	return out;
}

// SSE frame; data must not contain raw newlines, so split them into several data: lines.
std::string frame(const char *event, const std::string &data)
{
	std::string out = "event: ";
	out += event;
	out += "\n";
	size_t i = 0;
	for (;;) {
		size_t j = data.find('\n', i);
		out += "data: ";
		out.append(data, i, j == std::string::npos ? std::string::npos : j - i);
		out += "\n";
		if (j == std::string::npos)
			break;
		i = j + 1;
	}
	out += "\n";
	return out;
}

void push(const std::shared_ptr<Client> &c, std::string s)
{
	{
		std::lock_guard<std::mutex> lk(c->m);
		c->q.push_back(std::move(s));
	}
	c->cv.notify_one();
}

} // namespace

struct Server::Impl {
	httplib::Server svr;
	std::thread th;
	int port = 0;
	std::string overlayPath, coverDir;

	std::mutex mu; // guards the members below
	std::vector<std::shared_ptr<Client>> clients;
	std::unordered_map<std::string, std::string> configs;
	std::unordered_map<std::string, std::string> themes; // id -> custom html path
	std::string sessions = R"({"type":"sessions","sessions":[]})";

	void remove_client(const std::shared_ptr<Client> &c)
	{
		std::lock_guard<std::mutex> lk(mu);
		for (size_t i = 0; i < clients.size(); i++) {
			if (clients[i] == c) {
				clients.erase(clients.begin() + (long)i);
				break;
			}
		}
	}

	void routes()
	{
		svr.Get("/overlay", [this](const httplib::Request &req, httplib::Response &res) {
			std::string path = overlayPath;
			{
				std::lock_guard<std::mutex> lk(mu);
				auto it = themes.find(req.get_param_value("id"));
				if (it != themes.end())
					path = it->second;
			}
			std::string html = read_file(path);
			if (html.empty()) // custom file missing or empty: fall back to the built-in overlay
				html = read_file(overlayPath);
			if (html.empty()) {
				res.status = 500;
				res.set_content("overlay.html not found", "text/plain");
				return;
			}
			res.set_header("Cache-Control", "no-store");
			res.set_content(html, "text/html; charset=utf-8");
		});

		svr.Get(R"(/cover/([A-Za-z0-9._-]+))", [this](const httplib::Request &req, httplib::Response &res) {
			std::string name = req.matches[1];
			if (name.find("..") != std::string::npos) {
				res.status = 400;
				return;
			}
			std::string data = read_file(coverDir + "/" + name);
			if (data.empty()) {
				res.status = 404;
				return;
			}
			bool png = name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0;
			res.set_header("Cache-Control", "public, max-age=31536000, immutable");
			res.set_content(data, png ? "image/png" : "image/jpeg");
		});

		svr.Get("/events", [this](const httplib::Request &req, httplib::Response &res) {
			auto c = std::make_shared<Client>();
			c->id = req.get_param_value("id");
			{
				std::lock_guard<std::mutex> lk(mu);
				clients.push_back(c);
				auto it = configs.find(c->id);
				push(c, frame("config", it != configs.end() ? it->second : "{}"));
				push(c, frame("sessions", sessions));
			}

			res.set_header("Cache-Control", "no-cache");
			res.set_header("X-Accel-Buffering", "no");
			res.set_chunked_content_provider(
				"text/event-stream",
				[c](size_t, httplib::DataSink &sink) -> bool {
					std::deque<std::string> batch;
					{
						std::unique_lock<std::mutex> lk(c->m);
						bool woke = c->cv.wait_for(lk, std::chrono::seconds(15),
									   [&] { return !c->q.empty() || c->closed; });
						if (c->closed)
							return false;
						if (!woke) {
							// keep-alive comment; also detects a dead client
							static const char ka[] = ": ka\n\n";
							lk.unlock();
							return sink.write(ka, sizeof(ka) - 1);
						}
						batch.swap(c->q);
					}
					for (auto &s : batch)
						if (!sink.write(s.data(), s.size()))
							return false;
					return true;
				},
				[this, c](bool) { remove_client(c); });
		});
	}
};

Server::Server() : d(new Impl) {}
Server::~Server()
{
	stop();
}

bool Server::start(const std::string &overlay_path, const std::string &cover_dir)
{
	d->overlayPath = overlay_path;
	d->coverDir = cover_dir;
	d->routes();

	const int preferred = 17420;
	if (d->svr.bind_to_port("127.0.0.1", preferred)) {
		d->port = preferred;
	} else {
		d->port = d->svr.bind_to_any_port("127.0.0.1");
		if (d->port <= 0) {
			d->port = 0;
			return false;
		}
	}
	d->th = std::thread([this] { d->svr.listen_after_bind(); });
	return true;
}

void Server::stop()
{
	if (!d->th.joinable())
		return;
	{
		std::lock_guard<std::mutex> lk(d->mu);
		for (auto &c : d->clients) {
			{
				std::lock_guard<std::mutex> l2(c->m);
				c->closed = true;
			}
			c->cv.notify_all();
		}
	}
	d->svr.stop();
	d->th.join();
}

int Server::port() const
{
	return d->port;
}

void Server::publish_sessions(const std::string &json)
{
	std::vector<std::shared_ptr<Client>> copy;
	{
		std::lock_guard<std::mutex> lk(d->mu);
		d->sessions = json;
		copy = d->clients;
	}
	std::string f = frame("sessions", json);
	for (auto &c : copy)
		push(c, f);
}

void Server::set_config(const std::string &id, const std::string &json)
{
	std::vector<std::shared_ptr<Client>> copy;
	{
		std::lock_guard<std::mutex> lk(d->mu);
		d->configs[id] = json;
		for (auto &c : d->clients)
			if (c->id == id)
				copy.push_back(c);
	}
	std::string f = frame("config", json);
	for (auto &c : copy)
		push(c, f);
}

void Server::remove_config(const std::string &id)
{
	std::lock_guard<std::mutex> lk(d->mu);
	d->configs.erase(id);
	d->themes.erase(id);
}

void Server::set_theme(const std::string &id, const std::string &html_path)
{
	std::lock_guard<std::mutex> lk(d->mu);
	if (html_path.empty())
		d->themes.erase(id);
	else
		d->themes[id] = html_path;
}

} // namespace wm
