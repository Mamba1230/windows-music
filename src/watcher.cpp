#include "watcher.h"

#include <vector>

#include <obs-module.h>
#include <plugin-support.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace wm {

static std::wstring widen(const std::string &s)
{
	if (s.empty())
		return L"";
	int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring w((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}

bool Watcher::start(const std::string &exe_utf8, const std::string &cover_dir_utf8, LineCb cb)
{
	exe_ = exe_utf8;
	coverDir_ = cover_dir_utf8;
	while (!coverDir_.empty() && (coverDir_.back() == '/' || coverDir_.back() == '\\'))
		coverDir_.pop_back();
	cb_ = std::move(cb);
	stop_ = false;

	HANDLE job = CreateJobObjectW(nullptr, nullptr);
	if (job) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
		li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
	}
	job_ = job;

	thread_ = std::thread([this] { run(); });
	return true;
}

void Watcher::run()
{
	int quick_failures = 0;
	while (!stop_) {
		ULONGLONG t0 = GetTickCount64();
		spawn_and_read();
		if (stop_)
			break;

		quick_failures = (GetTickCount64() - t0 < 5000) ? quick_failures + 1 : 0;
		if (quick_failures >= 5) {
			obs_log(LOG_ERROR, "MusicWatcher keeps exiting, giving up");
			break;
		}
		for (int i = 0; i < 20 && !stop_; i++)
			Sleep(100);
	}
}

void Watcher::spawn_and_read()
{
	SECURITY_ATTRIBUTES sa = {};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	HANDLE outR = nullptr, outW = nullptr, inR = nullptr, inW = nullptr;
	if (!CreatePipe(&outR, &outW, &sa, 0))
		return;
	SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
	if (!CreatePipe(&inR, &inW, &sa, 0)) {
		CloseHandle(outR);
		CloseHandle(outW);
		return;
	}
	SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
	HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = inR;
	si.hStdOutput = outW;
	si.hStdError = nul != INVALID_HANDLE_VALUE ? nul : outW;

	std::wstring cmd = L"\"" + widen(exe_) + L"\" \"" + widen(coverDir_) + L"\"";
	PROCESS_INFORMATION pi = {};
	BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);

	// the child owns these ends now
	CloseHandle(outW);
	CloseHandle(inR);
	if (nul != INVALID_HANDLE_VALUE)
		CloseHandle(nul);

	if (!ok) {
		obs_log(LOG_ERROR, "failed to start MusicWatcher (error %lu): %s", GetLastError(), exe_.c_str());
		CloseHandle(outR);
		CloseHandle(inW);
		return;
	}

	if (job_)
		AssignProcessToJobObject((HANDLE)job_, pi.hProcess);

	{
		std::lock_guard<std::mutex> lk(mu_);
		proc_ = pi.hProcess;
		stdinW_ = inW;
		running_ = true;
		if (stop_) { // stop() raced with startup: make the child exit right away
			CloseHandle((HANDLE)stdinW_);
			stdinW_ = nullptr;
		}
	}
	obs_log(LOG_INFO, "MusicWatcher started (pid %lu)", pi.dwProcessId);

	std::string buf;
	std::vector<char> tmp(64 * 1024);
	DWORD n = 0;
	while (ReadFile(outR, tmp.data(), (DWORD)tmp.size(), &n, nullptr) && n > 0) {
		buf.append(tmp.data(), n);
		size_t p;
		while ((p = buf.find('\n')) != std::string::npos) {
			std::string line = buf.substr(0, p);
			buf.erase(0, p + 1);
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			if (!line.empty() && cb_)
				cb_(line);
		}
	}
	CloseHandle(outR);

	{
		std::lock_guard<std::mutex> lk(mu_);
		if (stdinW_) {
			CloseHandle((HANDLE)stdinW_);
			stdinW_ = nullptr;
		}
		WaitForSingleObject(pi.hProcess, 500);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		proc_ = nullptr;
		running_ = false;
	}
}

void Watcher::stop()
{
	if (!thread_.joinable())
		return;
	stop_ = true;
	{
		std::lock_guard<std::mutex> lk(mu_);
		if (stdinW_) { // EOF on stdin makes the watcher exit by itself
			CloseHandle((HANDLE)stdinW_);
			stdinW_ = nullptr;
		}
	}
	for (int i = 0; i < 20 && running_; i++)
		Sleep(100);
	{
		std::lock_guard<std::mutex> lk(mu_);
		if (proc_)
			TerminateProcess((HANDLE)proc_, 0);
	}
	thread_.join();
	if (job_) {
		CloseHandle((HANDLE)job_);
		job_ = nullptr;
	}
}

} // namespace wm
