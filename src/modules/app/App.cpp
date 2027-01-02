/**
 * @file
 */

#include "App.h"
#include "core/TraceScoped.h"
#include "app/AppCommand.h"
#include "app/I18N.h"
#include "command/Alias.h"
#include "command/Command.h"
#include "command/CommandCompleter.h"
#include "command/CommandHandler.h"
#include "core/Assert.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/Tokenizer.h"
#include "core/Var.h"
#include "core/concurrent/ThreadPool.h"
#include "core/sdl/SDLSystem.h"
#include "engine-config.h"
#include "http/Client.h"
#include "http/Request.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Filesystem.h"
#include "io/StdoutWriteStream.h"
#include "io/Stream.h"
#include "metric/MetricFacade.h"
#include "util/VarUtil.h"
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_messagebox.h>
#include <signal.h>
#include <stdio.h>
#ifdef HAVE_SYS_RESOURCE_H
#include <sys/resource.h>
#endif
#include <cfenv>
#include <signal.h>
#include "system/System.h"
#ifdef HAVE_BACKWARD
#include <backward.h>
#else
#define OWN_SIGNAL_HANDLER
#endif

// osx delayed loading of a NSDocument derived file type
static core::String g_loadingDocument;
extern "C" void setLoadingDocument(const char *path) {
	g_loadingDocument = path;
}
const core::String &loadingDocument() {
	return g_loadingDocument;
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#if defined(_WIN32) || defined(__CYGWIN__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
#include <sys/utsname.h>
#endif

namespace app {

#ifdef __EMSCRIPTEN__
void App::runFrameEmscripten() {
	if (AppState::InvalidAppState == _staticInstance->_curState) {
		emscripten_cancel_main_loop();
		return;
	}
	_staticInstance->onFrame();
}
#endif

#ifdef OWN_SIGNAL_HANDLER
#ifdef _WIN32
static LONG WINAPI app_crash_handler(LPEXCEPTION_POINTERS) {
	core_write_stacktrace();
	return EXCEPTION_EXECUTE_HANDLER;
}
#elif !defined(__ANDROID__)
static void app_crash_handler(int signal) {
	core_write_stacktrace();
	_exit(1);
}
#endif
#endif

static void app_graceful_shutdown(int signo) {
	App::getInstance()->requestQuit();
}

static void app_threads(int signo) {
	App::getInstance()->threadsDump();
}

#ifndef _WIN32
static void app_timeout_handler(int signo) {
	Log::error("Application timeout");
	exit(1);
}
#endif

static void app_loop_debug_log(int signo) {
	const core::VarPtr &log = core::getVar(cfg::CoreLogLevel);
	int current = log->intVal();
	current--;
	if (current < SDL_LOG_PRIORITY_VERBOSE)
		current = SDL_LOG_PRIORITY_CRITICAL;
	log->setVal(current);
	Log::init();
}

App *App::_staticInstance;

App *App::getInstance() {
	core_assert(_staticInstance != nullptr);
	return _staticInstance;
}

App::App(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider, size_t threadPoolSize)
	: _filesystem(filesystem), _threadPool(core::make_shared<core::ThreadPool>(threadPoolSize, "Core")),
	  _timeProvider(timeProvider), _dictManager(filesystem) {
#ifdef FE_TONEAREST
	std::fesetround(FE_TONEAREST);
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
	_osName = "Windows";
#elif defined(__APPLE__)
	_osName = "MacOSX";
#elif defined(__linux__)
	_osName = "Linux";
#elif defined(__EMSCRIPTEN__)
	_osName = "Emscripten";
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
	OSVERSIONINFOA osInfo;
	osInfo.dwOSVersionInfoSize = sizeof(OSVERSIONINFOA);
	::GetVersionExA(&osInfo);
	_osVersion = core::String::format("%i.%i.%i", (int)osInfo.dwMajorVersion, (int)osInfo.dwMinorVersion,
									  (int)osInfo.dwBuildNumber);
	_pid = _getpid();
#elif defined(__linux__) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
	struct utsname details;
	if (uname(&details) == 0) {
		_osVersion = core::String::format("%s %s", details.sysname, details.machine);
	}
	_pid = getpid();
#endif

	_mainThread = core::getCurrentThreadId();

	if (_osName.empty()) {
		_osName = "unknown";
	}
	if (_osVersion.empty()) {
		_osVersion = "undetected";
	}

	core_assert_init(nullptr);

#ifdef OWN_SIGNAL_HANDLER
#ifdef __ANDROID__
	// debuggerd owns these signals and writes the tombstone. Replacing the
	// handler turns a native crash into a silent exit.
#elif defined(_WIN32)
	SetUnhandledExceptionFilter(&app_crash_handler);
#else
	struct sigaction action = {};
	action.sa_handler = app_crash_handler;
	action.sa_flags = SA_SIGINFO;
	sigaction(SIGSEGV, &action, nullptr); // Invalid memory reference
	sigaction(SIGABRT, &action, nullptr); // Abort signal from abort(3)
	sigaction(SIGBUS, &action, nullptr);  // Bus error (bad memory access)
	sigaction(SIGFPE, &action, nullptr);  // Floating point exception
	sigaction(SIGILL, &action, nullptr);  // Illegal Instruction
	sigaction(SIGIOT, &action, nullptr);  // IOT trap. A synonym for SIGABRT
	sigaction(SIGQUIT, &action, nullptr); // Quit from keyboard
	sigaction(SIGSYS, &action, nullptr);  // Bad argument to routine (SVr4)
	sigaction(SIGTRAP, &action, nullptr); // Trace/breakpoint trap
	sigaction(SIGXCPU, &action, nullptr); // CPU time limit exceeded (4.2BSD)
	sigaction(SIGXFSZ, &action, nullptr); // File size limit exceeded (4.2BSD)
#endif
#else
	// MEMORY: uses 8MB memory to represent the stack
	backward::SignalHandling sh;
#endif

	_initialLogLevel = Log::Level::Info;
	Log::setLevel(_initialLogLevel);
	_timeProvider->updateTickTime();
	_staticInstance = this;
#ifndef _WIN32
	signal(SIGALRM, app_timeout_handler);
#endif
	signal(SIGINT, app_graceful_shutdown);
	signal(SIGTERM, app_graceful_shutdown);
	// send the signal 42 to enable debug logging in a running application
	signal(42, app_loop_debug_log);
	signal(43, app_threads);
}

App::~App() {
	http::shutdown();
	Log::shutdown();
	_threadPool = core::ThreadPoolPtr();
}

bool App::readInputLine(io::WriteStream &stream) const {
#ifdef _WIN32
	HANDLE hStdin = GetStdHandle(STD_INPUT_HANDLE);
	if (WaitForSingleObject(hStdin, 100) != WAIT_OBJECT_0) {
		return true;
	}
#else
	fd_set readfds;
	FD_ZERO(&readfds);
	FD_SET(STDIN_FILENO, &readfds);

	struct timeval tv;
	tv.tv_sec = 0;
	tv.tv_usec = 100000; // 100ms timeout

	const int stdinReady = select(STDIN_FILENO + 1, &readfds, nullptr, nullptr, &tv);
	if (stdinReady <= 0 || !FD_ISSET(STDIN_FILENO, &readfds)) {
		return true;
	}
#endif

	char line[65536];
	if (fgets(line, sizeof(line), stdin) == nullptr) {
		if (ferror(stdin)) {
			Log::error("Error reading from stdin");
			return false;
		}
		if (feof(stdin)) {
			Log::info("EOF reached on stdin");
			return false;
		}
		return true;
	}
	stream.writeString(line, false);
	return true;
}

void App::threadsDump() const {
	_threadPool->dump();
}

const core::ThreadPoolPtr &App::threadPool() const {
	return _threadPool;
}

int App::threads() const {
	return _threadPool->size();
}

void App::init(const core::String &organisation, const core::String &appname) {
	_organisation = organisation;
	_appname = appname;
}

void App::setArgs(int argc, char *argv[]) {
	_argc = argc;
	_argv = argv;
}

int App::startMainLoop(int argc, char *argv[]) {
#ifdef __EMSCRIPTEN__
	setArgs(argc, argv);
	// ensure any previously installed main loop (e.g. from shell file) is cancelled
	emscripten_cancel_main_loop();
	emscripten_set_main_loop(runFrameEmscripten, 0, 1);
	return _exitCode;
#else
	return runToCompletion(argc, argv);
#endif
}

int App::runToCompletion(int argc, char *argv[]) {
	setArgs(argc, argv);
	while (AppState::InvalidAppState != _curState) {
		onFrame();
	}
	return _exitCode;
}

void App::wait(uint32_t ms) {
	SDL_Delay(ms);
}

void App::addBlocker(AppState blockedState) {
	_blockers[(int)blockedState] = true;
}

void App::remBlocker(AppState blockedState) {
	_blockers[(int)blockedState] = false;
}

bool App::isRunning(int pid) const {
#if defined(_WIN32) || defined(__CYGWIN__)
	HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
	if (process == nullptr) {
		return false;
	}
	DWORD ret = WaitForSingleObject(process, 0);
	CloseHandle(process);
	return ret == WAIT_TIMEOUT;
#else
	return kill(pid, 0) == 0;
#endif
}

bool App::createPid() {
	core::String oldPid = _filesystem->load(_filesystem->homeWritePath("app.pid"));
	if (oldPid.empty()) {
		_filesystem->homeWrite("app.pid", core::string::toString(_pid));
		return false;
	}
	// check if oldPid process is still running
	int pid = oldPid.toInt();
	if (isRunning(pid)) {
		return false;
	}
	_filesystem->homeWrite("app.pid", core::string::toString(_pid));
	// the pid doesn't exist anymore, so this was most likely a crash
	return _wantCrashLogs;
}

void App::recordInitFailure() {
	_initFailed = true;
	Log::error("Initialization failed");
	if (!Log::copyContent(core_crashlog_path())) {
		io::Filesystem::sysWrite(core_crashlog_path(), "Initialization failed\n");
	}
}

void App::deletePid() {
	core::String oldPid = _filesystem->load(_filesystem->homeWritePath("app.pid"));
	if (oldPid.empty()) {
		return;
	}
	// if the pid file exists and contains the current process pid, delete it - we
	// use this to determine whether the application was crashing
	if (oldPid.toInt() != _pid) {
		return;
	}
	io::Filesystem::sysRemoveFile(_filesystem->homeWritePath("app.pid"));
}

bool App::isMainThread(core::ThreadId threadId) const {
	return threadId == _mainThread;
}

void App::onFrame() {
	core_trace_begin_frame("Main");
	if (_nextState != AppState::InvalidAppState && _nextState != _curState) {
		if (_blockers[(int)_nextState]) {
			if (AppState::Blocked != _curState) {
				_curState = AppState::Blocked;
			}
		} else {
			_curState = _nextState;
			_nextState = AppState::InvalidAppState;
		}
	}

	_timeProvider->updateTickTime();
	http::update();
	if (AppState::Blocked == _curState) {
		wait(1);
		_deltaFrameSeconds = 0.001;
	} else {
		const double now = _timeProvider->tickSeconds();
		_deltaFrameSeconds = now - _nowSeconds;
		_nowSeconds = now;

		switch (_curState) {
		case AppState::Construct: {
			core_trace_scoped(AppOnConstruct);
			_nextState = onConstruct();
			if (_nextState == AppState::Init) {
				http::init();
			}

			if (createPid()) {
				Log::error("Previous session crashed for %s", _appname.c_str());
				const io::FilePtr &file = _filesystem->open(core_crashlog_path(), io::FileMode::SysRead);
				core::String crashLog = file->load();
				const core::String crashlogFilename = file->name();
				file->close();
				// Unclean kills leave app.pid without a crash.log; don't block startup
				// on a modal. Profiling/automation can also set VENGI_SKIP_CRASH_DIALOG=1
				const char *skipCrashDialog = SDL_getenv("VENGI_SKIP_CRASH_DIALOG");
				const bool skipDialog = _skipCrashDialog || crashLog.empty() ||
					(skipCrashDialog != nullptr && skipCrashDialog[0] != '\0' && skipCrashDialog[0] != '0');
				if (skipDialog) {
					if (crashLog.empty()) {
						Log::warn("Stale app.pid without crash.log - continuing");
					} else {
						Log::warn("Skipping crash dialog");
					}
				} else {
					SDL_MessageBoxData messageboxdata;
					core_memset(&messageboxdata, 0, sizeof(messageboxdata));
					messageboxdata.flags = SDL_MESSAGEBOX_ERROR;
					messageboxdata.title = "Detected previous crash";
					messageboxdata.numbuttons = 4;
					messageboxdata.message = "Please upload the crash logs."
											 "\n"
											 "If the error persists, reset the configuration\n\n";
					SDL_MessageBoxButtonData buttons[4];
					core_memset(&buttons, 0, sizeof(buttons));
					buttons[0].text = "Reset";
					buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
					buttons[1].text = "Continue";
					buttons[2].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
					buttons[2].text = "Upload";
					buttons[3].text = "Copy to clipboard";
					buttons[0].buttonID = 0;
					buttons[1].buttonID = 1;
					buttons[2].buttonID = 2;
					buttons[3].buttonID = 3;
					messageboxdata.buttons = buttons;
					int buttonId = -1;
					if (!SDL_ShowMessageBox(&messageboxdata, &buttonId)) {
						Log::error("Failed to show crash dialog: %s", SDL_GetError());
					} else {
						if (buttonId == 0) {
							Log::info("Reset cvars to their default values");
							core::Var::visit([](const core::VarPtr &var) { var->reset(); });
						}
						if (buttonId == 2) {
							Log::info("Upload crash log");
							http::Request request("https://vengi-voxel.de/api/crashlog", http::RequestType::POST);
							request.setBody(crashLog);
							const core::String userAgent = fullAppname() + "/" PROJECT_VERSION;
							request.setUserAgent(userAgent);
							request.addHeader("Content-Type", "text/plain");
							request.addHeader("X-OperatingSystem", _osName);
							request.addHeader("X-OperatingSystemVersion", _osVersion);
							static http::Client crashLogClient;
							crashLogClient.execute(request, [crashlogFilename](const http::Response &response) {
								if (response.success && response.statusCode >= 200 && response.statusCode < 300) {
									io::Filesystem::sysRemoveFile(crashlogFilename);
								} else {
									Log::error("Failed to upload crash log with status: %i", response.statusCode);
								}
							});
						}
						if (buttonId == 3) {
							Log::info("Copy crash log to clipboard");
							SDL_SetClipboardText(crashLog.c_str());
						}
					}
				}
			}
			Log::debug("AppState::Construct done");
			break;
		}
		case AppState::Init: {
			core_trace_scoped(AppOnInit);
			Log::debug("AppState::BeforeInit");
			onBeforeInit();
			Log::debug("AppState::Init");
			_nextState = onInit();
			Log::debug("AppState::AfterInit");
			onAfterInit();
			Log::debug("AppState::Init done");
			_nextFrameSeconds = now;
			break;
		}
		case AppState::InitFailure: {
			core_trace_scoped(AppOnCleanup);
			if (_exitCode == 0) {
				_exitCode = 1;
			}
			// Leave app.pid in place, same as a segfault, so the next start shows the crash dialog.
			if (_wantCrashLogs) {
				recordInitFailure();
			}

			shutdownTimeout();
			_nextState = onCleanup();
			Log::debug("AppState::InitFailure done");
			break;
		}
		case AppState::Running: {
			core_trace_scoped(AppOnRunning);
			{
				core_trace_scoped(AppOnBeforeRunning);
				onBeforeRunning();
			}
			const AppState state = onRunning();
			if (_nextState != AppState::Cleanup && _nextState != AppState::Destroy) {
				_nextState = state;
			}
			if (AppState::Running == _nextState) {
				core_trace_scoped(AppOnAfterRunning);
				onAfterRunning();
			} else if (state != AppState::Running) {
				core_trace_scoped(AppOnAfterRunning);
				onAfterRunning();
			}
			const double framesPerSecondsCap = _framesPerSecondsCap->floatVal();
			if (framesPerSecondsCap >= 1.0) {
				if (_nextFrameSeconds > now) {
					const double delay = _nextFrameSeconds - now;
					_nextFrameSeconds = now + 1.0 / framesPerSecondsCap;
					if (delay > 0.0) {
						const uint32_t milliDelay = (uint32_t)(delay * 1000.0);
						wait(milliDelay);
					}
				} else {
					_nextFrameSeconds = now + 1.0 / framesPerSecondsCap;
				}
			}
			break;
		}
		case AppState::Cleanup: {
			core_trace_scoped(AppOnCleanup);
			shutdownTimeout();
			_nextState = onCleanup();
			Log::debug("AppState::Cleanup done");
			break;
		}
		case AppState::Destroy: {
			core_trace_scoped(AppOnDestroy);
			_nextState = onDestroy();
			_curState = AppState::InvalidAppState;
			if (!_initFailed) {
				deletePid();
			}
			Log::debug("AppState::Destroy done");
			break;
		}
		default:
			break;
		}
	}
	onAfterFrame();
	core_trace_end_frame("Main");
}

const char *App::translate(const char *msgid) const {
	core_assert(_dict != nullptr);
	return _dict->translate(msgid);
}

const char *App::translateCtxt(const char *msgctxt, const char *msgid) const {
	core_assert(_dict != nullptr);
	return _dict->translateCtxt(msgctxt, msgid);
}

bool App::setLanguage(const core::String &language) {
	if (language.empty()) {
		_dictManager.setLanguage(_systemLanguage);
		_dict = &_dictManager.getDictionary(_systemLanguage);
	} else {
		Language lang = Language::fromEnv(language);
		if (!lang) {
			Log::error("Unknown language: %s", language.c_str());
			return false;
		}
		_dictManager.setLanguage(lang);
		Log::debug("set language to %s", lang.str().c_str());
		_dict = &_dictManager.getDictionary(lang);
	}
	return true;
}

AppState App::onConstruct() {
	registerArg("--trace").setDescription("Change log level to trace").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--debug").setDescription("Change log level to debug").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--info").setDescription("Change log level to info").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--warn").setDescription("Change log level to warn").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--error").setDescription("Change log level to error").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--language").setDescription("Set the application language");

	if (!_filesystem->init(_organisation, _appname)) {
		Log::warn("Failed to initialize the filesystem");
	}
	core_assert_init(_filesystem->homePath().c_str());

	for (const core::Path &path : _filesystem->registeredPaths()) {
		_dictManager.addDirectory(path.str());
		_dictManager.addDirectory(path.append("po").str());
	}

	if (!_systemLanguage) {
		if (hasArg("--language")) {
			const core::String lang = getArgVal("--language");
			SDL_SetHint(SDL_HINT_PREFERRED_LOCALES, lang.c_str());
		}
		int count = 0;
		SDL_Locale **locales = nullptr;
#if defined(__ANDROID__)
		if (SDL_GetAndroidJNIEnv() != nullptr)
#endif
		{
			locales = SDL_GetPreferredLocales(&count);
		}
		for (int i = 0; i < count; ++i) {
			const auto *locale = locales[i];
			const core::String language = locale->language ? locale->language : "";
			const core::String country = locale->country ? locale->country : "";
			Log::debug("Preferred locale: %s (%s)", language.c_str(), country.c_str());
			Language lang = Language::fromSpec(language, country);
			if (lang) {
				_systemLanguage = lang;
				break;
			}
		}
		SDL_free((void*)locales);
	}
	if (!_systemLanguage) {
		_systemLanguage = Language::fromSpec("en", "GB");
	}

	const core::VarDef coreLogLevel(
		cfg::CoreLogLevel, (int)_initialLogLevel, (int)Log::Level::Trace, (int)Log::Level::Error, N_("Log level"),
		N_("The lower the value, the more you see. 1 is the highest log level, 5 is just fatal errors."));

	core::VarPtr logVar = core::Var::registerVar(coreLogLevel);

	Log::debug("Initialize the cvars");
	for (int i = 0; i < _argc; ++i) {
		if (_argv[i][0] != '-' || (_argv[i][0] != '\0' && _argv[i][1] == '-')) {
			continue;
		}

		const core::String command = &_argv[i][1];
		if (command != "set") {
			continue;
		}
		if (i + 2 < _argc) {
			core::String var = _argv[i + 1];
			const char *value = _argv[i + 2];
			i += 2;
			core::VarDef varDef(var, value, core::CV_FROMCOMMANDLINE);
			core::Var::registerVar(varDef);
			Log::debug("Set %s to %s", var.c_str(), value);
		}
	}
	if (hasArg("--trace")) {
		logVar->setVal((int)Log::Level::Trace);
	} else if (hasArg("--debug")) {
		logVar->setVal((int)Log::Level::Debug);
	} else if (hasArg("--info")) {
		logVar->setVal((int)Log::Level::Info);
	} else if (hasArg("--warn")) {
		logVar->setVal((int)Log::Level::Warn);
	} else if (hasArg("--error")) {
		logVar->setVal((int)Log::Level::Error);
	}
	Log::init();

	const io::FilePtr &varsFile = _filesystem->open(_appname + ".vars");
	const core::String &content = varsFile->load();
	core::Tokenizer t(content);
	while (t.hasNext()) {
		const core::String &name = t.next();
		if (name.empty()) {
			Log::warn("%s contains invalid configuration name", varsFile->name().c_str());
			break;
		}
		if (!t.hasNext()) {
			Log::warn("%s contains invalid configuration value for %s", varsFile->name().c_str(), name.c_str());
			break;
		}
		const core::String &value = t.next();
		if (!t.hasNext()) {
			break;
		}
		const core::String &flags = t.next();
		uint32_t flagsMaskFromFile = core::CV_FROMFILE;
		for (char c : flags) {
			if (c == 'R') {
				flagsMaskFromFile |= core::CV_READONLY;
				Log::debug("read only flag for %s", name.c_str());
			} else if (c == 'X') {
				flagsMaskFromFile |= core::CV_SECRET;
				Log::debug("secret flag for %s", name.c_str());
			}
		}
		const core::VarPtr &old = core::findVar(name);
		int32_t flagsMask;
		if (old) {
			flagsMask = (int32_t)(flagsMaskFromFile | old->getFlags());
		} else {
			flagsMask = (int32_t)(flagsMaskFromFile);
		}

		flagsMask &= ~(core::CV_FROMCOMMANDLINE | core::CV_FROMENV);

		core::VarDef varDef(name, value, flagsMask);
		core::Var::registerVar(varDef);
	}
	Log::init();

	const core::VarDef coreLanguage(cfg::CoreLanguage, _systemLanguage.str(), N_("Language"),
									N_("The language to use - empty means system default"));
	core::VarPtr langVar = core::Var::registerVar(coreLanguage);
	setLanguage(langVar->strVal());

	// this ensures that we are sleeping 1 millisecond if there is enough room for it
	const core::VarDef coreMaxFPS(cfg::CoreMaxFPS, 1000.0f, N_("Max FPS"), N_("The maximum frames per second. Set to 0 to disable the cap."));
	_framesPerSecondsCap = core::Var::registerVar(coreMaxFPS);
	// is filled by the application itself - can be used to detect new versions - but as default it's just an empty cvar
	const core::VarDef appVersion(cfg::AppVersion, "", N_("App version"), N_("The application version"));
	core::Var::registerVar(appVersion);
	// username for network sessions
	core::String defaultUsername = "Unknown";
	_pipe.construct();

#if defined(_WIN32) || defined(__CYGWIN__)
	const char *username = SDL_getenv("USERNAME");
	if (username == nullptr) {
		username = SDL_getenv("USER");
	}
#else
	const char *username = SDL_getenv("USER");
	if (username == nullptr) {
		username = SDL_getenv("LOGNAME");
	}
#endif

	if (username != nullptr && *username != '\0') {
		defaultUsername = username;
	}

	const core::VarDef appUserName(cfg::AppUserName, defaultUsername, N_("Username"),
								   N_("The username to use in network sessions"));
	core::Var::registerVar(appUserName);

	registerArg("--jsonconfig").setDescription(_("Print the cvars in json format")).addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--version").setShort("-v").setDescription(_("Print the version and quit")).addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--help").setShort("-h").setDescription(_("Print this help and quit")).addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--completion").setDescription(_("Generate completion for bash, zsh and powershell")).addValidValue("bash").addValidValue("zsh").addValidValue("powershell");
	registerArg("--loglevel").setShort("-l").setDescription(_("Change log level from 1 (trace) to 6 (only critical)"));
	const core::String &logLevelVal = getArgVal("--loglevel");
	if (!logLevelVal.empty()) {
		logVar->setVal(logLevelVal);
	}

	const core::VarDef metricFlavor(cfg::MetricFlavor, "", {"telegraf", "etsy", "datadog", "influx", "json"},
									N_("Metric flavor"),
									N_("The flavor of the metrics output. This can be used to integrate with different "
									   "monitoring systems. If empty, metrics are disabled."));
	core::Var::registerVar(metricFlavor);
	Log::init();

	command::Command::registerCommand("i18nlist")
		.setHandler([&](const command::CommandArgs &args) {
			_dict->foreach([](const core::String &key, const Dictionary::Entries::value_type &value) {
				for (const core::String &v : value) {
					Log::info("%s = %s", key.c_str(), v.c_str());
				}
			});
		}).setHelp(_("List all available translated strings"));

	command::CommandArg cvarArg("name", command::ArgType::String, false, "", "Variable name");
	cvarArg.completer = command::cvarCompleter();

	command::CommandArg cvarValue("value", command::ArgType::String, false, "", "Variable value");
	cvarValue.completer = command::cvarValueCompleter();

	command::Command::registerCommand("set")
		.addArg(cvarArg)
		.addArg(cvarValue)
		.setHandler([](const command::CommandArgs &args) {
			const core::String &name = args.str("name");
			const core::String &value = args.str("value");
			core::VarPtr var = core::findVar(name);
			if (!var) {
				Log::error("Variable %s doesn't exist", name.c_str());
				return;
			}
			var->setVal(value);
		}).setHelp(_("Set a variable value"));

	command::Command::registerCommand("clear")
		.addArg(cvarArg)
		.setHandler([](const command::CommandArgs &args) {
			const core::String &name = args.str("name");
			core::VarPtr var = core::findVar(name);
			if (!var) {
				Log::error("Variable %s doesn't exist", name.c_str());
				return;
			}
			var->setVal("");
		}).setHelp(_("Clear the variable value"));

	command::Command::registerCommand("quit")
		.setHandler([&](const command::CommandArgs &args) {
			requestQuit();
		}).setHelp(_("Quit the application"));

#ifdef DEBUG
	command::Command::registerCommand("assert")
		.setHandler([&](const command::CommandArgs &args) {
			core_assert_msg(false, "assert triggered");
		}).setHelp(_("Trigger an assert"));
#endif

	AppCommand::init(_timeProvider);

	Log::init();

	Log::debug("%s: " PROJECT_VERSION, _appname.c_str());

	for (int i = 0; i < _argc; ++i) {
		Log::debug("argv[%i] = %s", i, _argv[i]);
	}

	if (_coredump) {
#ifdef HAVE_SYS_RESOURCE_H
		struct rlimit core_limits;
		core_limits.rlim_cur = core_limits.rlim_max = RLIM_INFINITY;
		setrlimit(RLIMIT_CORE, &core_limits);
		Log::debug("activate core dumps");
#else
		Log::debug("can't activate core dumps");
#endif
	}

	const core::String &logfilePath = _filesystem->homeWritePath("log.txt");
	Log::init(logfilePath.c_str());

	return AppState::Init;
}

void App::onBeforeInit() {
}

bool App::validateArguments() {
	bool valid = true;
	for (int i = 1; i < _argc; ++i) {
		const char *argv = _argv[i];
		if (argv[0] != '-') {
			continue;
		}

		// single dash commands like -set are registered commands
		if (argv[1] != '-' && argv[1] != '\0') {
			const core::String command = &argv[1];
			const command::Command *cmd = command::Command::getCommand(command);
			if (cmd != nullptr) {
				// skip command arguments until the next dash-prefixed token
				for (++i; i < _argc; ++i) {
					if (_argv[i][0] == '-') {
						--i;
						break;
					}
				}
				continue;
			}
		}

		const core::String arg = argv;

		// check if this matches a registered argument (by long or short name)
		const Argument *matched = nullptr;
		for (const Argument &a : _arguments) {
			if (a.longArg() == arg || a.shortArg() == arg) {
				matched = &a;
				break;
			}
		}
		if (matched != nullptr) {
			// skip the value of non-bool arguments
			if (!matched->isBool()) {
				if (i + 1 < _argc && _argv[i + 1][0] != '-') {
					++i;
				} else if (matched->defaultValue().empty() && matched->validValues().empty()) {
					Log::error("Argument '%s' requires a value", arg.c_str());
					valid = false;
				}
			}
			continue;
		}

		// check if this is a cvar name (strip leading dashes)
		const core::String varName = arg.substr(core::string::startsWith(arg, "--") ? 2 : 1);
		if (core::findVar(varName)) {
			// skip the cvar value
			if (i + 1 < _argc && _argv[i + 1][0] != '-') {
				++i;
			}
			continue;
		}

		// unknown argument - find closest match for suggestion
		core::String closestArg;
		size_t closestDistance = (size_t)-1;
		for (const Argument &a : _arguments) {
			size_t distance = core::string::levenshteinDistance(arg, a.longArg());
			if (distance < closestDistance) {
				closestDistance = distance;
				closestArg = a.longArg();
			}
			if (!a.shortArg().empty()) {
				distance = core::string::levenshteinDistance(arg, a.shortArg());
				if (distance < closestDistance) {
					closestDistance = distance;
					closestArg = a.shortArg();
				}
			}
		}
		// use a threshold relative to the argument length
		const size_t threshold = arg.size() / 2;
		if (closestDistance <= threshold && !closestArg.empty()) {
			Log::error("Unknown argument '%s'. Did you mean '%s'?", arg.c_str(), closestArg.c_str());
		} else {
			Log::error("Unknown argument '%s'", arg.c_str());
		}
		valid = false;
	}
	return valid;
}

AppState App::onInit() {
	Log::debug("Initialize sdl");

	const core::String metadataIdentifier = core::String::format("com.github.%s.%s", _organisation.c_str(), _appname.c_str());
	if (!SDL_SetAppMetadata(_appname.c_str(), PROJECT_VERSION, metadataIdentifier.c_str())) {
		Log::debug("Failed to set SDL app metadata: %s", SDL_GetError());
	}

	SDL_SetMainReady();
	SDL_Init(0);

	Log::debug("Initialize the log system");
	Log::init();
	_logLevelVar = core::getVar(cfg::CoreLogLevel);

	core::Var::needsSaving();
	core::Var::visit([&](const core::VarPtr &var) { var->markClean(); });

	if (hasArg("--jsonconfig")) {
		io::StdoutWriteStream stream;
		writeConfigJson(stream);
		return AppState::Destroy;
	}
	if (hasArg("--version")) {
		Log::info("%s " PROJECT_VERSION, _appname.c_str());
		return AppState::Destroy;
	}
	if (hasArg("--help")) {
		usage();
		return AppState::Destroy;
	}
	if (hasArg("--completion")) {
		const core::String type = getArgVal("--completion", "bash");
		handleCompletion(type);
		return AppState::Destroy;
	}

	if (!validateArguments()) {
		return AppState::Destroy;
	}

	_availableMemoryMiB = systemTotalMemoryMiB();

	for (const Argument &arg : _arguments) {
		if (!arg.mandatory()) {
			continue;
		}
		if (!hasArg(arg.longArg())) {
			Log::error("Missing mandatory argument %s", arg.longArg().c_str());
			usage();
			return AppState::Destroy;
		}
	}

	Log::debug("Initialize the threadpool");
	_threadPool->init();
	http::init();

	_pipe.init();

	if (!_deferMetrics && metric::init(fullAppname())) {
		metric::count("start", 1, {{"os", _osName}, {"os_version", _osVersion}});
	}

	core_trace_init();
	core_trace_app_info(core::String::format("%s " PROJECT_VERSION, _appname.c_str()).c_str());

	return AppState::Running;
}

void App::onAfterInit() {
	const io::FilePtr &aliasesFile = _filesystem->open(_appname + ".aliases");
	const core::String &aliasesContent = aliasesFile->load();
	if (!aliasesContent.empty()) {
		Log::debug("Load aliases from '%s'", aliasesFile->name().c_str());
		command::Alias::parse(aliasesContent);
	}

	Log::debug("handle %i command line arguments", _argc);
	for (int i = 0; i < _argc; ++i) {
		// every command is started with a '-'
		if (_argv[i][0] != '-' || (_argv[i][0] != '\0' && _argv[i][1] == '-')) {
			continue;
		}

		const core::String command = &_argv[i][1];
		if (command == "set") {
			// already handled
			continue;
		}
		if (command::Command::getCommand(command) == nullptr) {
			continue;
		}
		core::String args;
		args.reserve(256);
		for (++i; i < _argc;) {
			if (_argv[i][0] == '-') {
				--i;
				break;
			}
			args.append(_argv[i++]);
			args.append(" ");
		}
		Log::debug("Execute %s with %i arguments", command.c_str(), (int)args.size());
		command::executeCommands(command + " " + args);
	}

	const core::String &autoexecCommands = filesystem()->load("autoexec.cfg");
	if (!autoexecCommands.empty()) {
		Log::debug("execute autoexec.cfg");
		command::Command::execute(autoexecCommands);
	} else {
		Log::debug("skip autoexec.cfg");
	}

	const core::String &autoexecAppCommands = filesystem()->load("%s-autoexec.cfg", _appname.c_str());
	if (!autoexecAppCommands.empty()) {
		Log::debug("execute %s-autoexec.cfg", _appname.c_str());
		command::Command::execute(autoexecAppCommands);
	}

	// we might have changed the loglevel from the commandline
	if (_logLevelVar->isDirty()) {
		Log::init();
		_logLevelVar->markClean();
	}
}

double App::rssGB() {
	return systemProcessMemoryGB();
}

bool App::hasEnoughMemory(size_t bytes) const {
	if (_availableMemoryMiB <= 0) {
		// assume we have enough memory if the system does not report the available memory
		return true;
	}
	const uint32_t s = 1024 * 1024;
	return _availableMemoryMiB * (size_t)s >= bytes;
}

void App::zshCompletion() const {
	Log::printf("#compdef %s\n", fullAppname().c_str());
	Log::printf("_%s_completion() {\n", appname().c_str());
	Log::printf("\tlocal -a options\n");
	Log::printf("\toptions=(\n");
	Log::printf("\t\t'-set[\"Set cvar value\"]:cvar name:->cvars:cvar value:->cvarvalues'\n");
	for (const Argument & arg : arguments()) {
		Log::printf("\t\t'%s[\"%s\"]", arg.longArg().c_str(), arg.description().c_str());
		if (arg.needsFile()) {
			Log::printf(":filename:_files");
		} else if (arg.needsDirectory()) {
			Log::printf(":filename:_files -/");
		} else if (!arg.validValues().empty()) {
			Log::printf(":values:(");
			for (size_t n = 0; n < arg.validValues().size(); ++n) {
				if (n > 0) {
					Log::printf(" ");
				}
				Log::printf("%s", arg.validValues()[n].c_str());
			}
			Log::printf(")");
		}
		Log::printf("'\n");
		if (!arg.shortArg().empty()) {
			Log::printf("\t\t'%s[\"%s\"]", arg.shortArg().c_str(), arg.description().c_str());
			if (arg.needsFile()) {
				Log::printf(":filename:_files");
			} else if (arg.needsDirectory()) {
				Log::printf(":filename:_files -/");
			}
			Log::printf("'\n");
		}
	}
	command::Command::visitSorted([=](const command::Command &c) {
		// TODO: add the arguments of the command to the completion
		Log::printf("\t\t'-%s[\"%s\"]'\n", c.name().c_str(), c.help().c_str());
	});

	Log::printf("\t)\n");
	Log::printf("\t_arguments $options\n");
	Log::printf("\tcase \"$state\" in\n");
	Log::printf("\t\tcvars)\n");
	Log::printf("\t\t\tlocal -a variable_names=(\n");
	core::Var::visit([](const core::VarPtr &var) {
		if (!var->description().empty()) {
			core::String desc = core::string::replaceAll(var->description(), ":", "\\:");
			Log::printf("\t\t\t\t\"%s:%s\"\n", var->name().c_str(), desc.c_str());
		} else if (!var->title().empty()) {
			core::String title = core::string::replaceAll(var->title(), ":", "\\:");
			Log::printf("\t\t\t\t\"%s:%s\"\n", var->name().c_str(), title.c_str());
		} else {
			Log::printf("\t\t\t\t\"%s\"\n", var->name().c_str());
		}
	});
	Log::printf("\t\t\t)\n");
	Log::printf("\t\t\t_describe 'cvars' variable_names\n");
	Log::printf("\t\t;;\n");
	Log::printf("\t\tcvarvalues)\n");
	Log::printf("\t\t\tlocal cvar_name=${words[CURRENT-1]}\n");
	Log::printf("\t\t\tcase \"$cvar_name\" in\n");
	{
		core::String boolCvars;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Boolean) {
				if (!boolCvars.empty()) {
					boolCvars += "|";
				}
				boolCvars += var->name();
			}
		});
		if (!boolCvars.empty()) {
			Log::printf("\t\t\t%s)\n", boolCvars.c_str());
			Log::printf("\t\t\t\tlocal -a values=(true false)\n");
			Log::printf("\t\t\t\t_describe 'values' values\n");
			Log::printf("\t\t\t\t;;\n");
		}
		core::String pathCvars;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Path) {
				if (!pathCvars.empty()) {
					pathCvars += "|";
				}
				pathCvars += var->name();
			}
		});
		if (!pathCvars.empty()) {
			Log::printf("\t\t\t%s)\n", pathCvars.c_str());
			Log::printf("\t\t\t\t_files\n");
			Log::printf("\t\t\t\t;;\n");
		}
		core::String dirCvars;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Directory) {
				if (!dirCvars.empty()) {
					dirCvars += "|";
				}
				dirCvars += var->name();
			}
		});
		if (!dirCvars.empty()) {
			Log::printf("\t\t\t%s)\n", dirCvars.c_str());
			Log::printf("\t\t\t\t_files -/\n");
			Log::printf("\t\t\t\t;;\n");
		}
		core::Var::visit([&](const core::VarPtr &var) {
			if (!var->validValues().empty()) {
				Log::printf("\t\t\t%s)\n", var->name().c_str());
				Log::printf("\t\t\t\tlocal -a values=(\n");
				for (const auto &v : var->validValues()) {
					Log::printf("\t\t\t\t\t%s\n", v.c_str());
				}
				Log::printf("\t\t\t\t)\n");
				Log::printf("\t\t\t\t_describe 'values' values\n");
				Log::printf("\t\t\t\t;;\n");
			}
		});
	}
	Log::printf("\t\t\tesac\n");
	Log::printf("\t\t;;\n");
	Log::printf("\tesac\n");
	Log::printf("}\n");

	core::String binary = core::string::extractFilenameWithExtension(_argv[0]);
	if (binary.empty()) {
		binary = fullAppname();
	}
	Log::printf("compdef _%s_completion %s\n", appname().c_str(), binary.c_str());
}

void App::bashCompletion() const {
	Log::printf("_%s_completion() {\n", appname().c_str());
	Log::printf("\tlocal cur prev prev_prev cword\n");
	Log::printf("\t_init_completion || return\n");
	Log::printf("\tif [[ $cword -gt 2 ]]; then\n");
	Log::printf("\t\tprev_prev=${words[cword - 2]}\n");
	Log::printf("\tfi\n");

	// command line arguments or built-in commands
	Log::printf("\tlocal options=\"");
	for (const Argument & arg : arguments()) {
		Log::printf("%s ", arg.longArg().c_str());
		if (!arg.shortArg().empty()) {
			Log::printf("%s ", arg.shortArg().c_str());
		}
	}
	bool firstArg = true;
	command::Command::visitSorted([&](const command::Command &c) {
		if (!firstArg) {
			Log::printf(" ");
		}
		// TODO: add the arguments of the command to the completion
		Log::printf("-%s", c.name().c_str());
		firstArg = false;
	});
	Log::printf("\"\n");

	// cvars
	Log::printf("\tlocal variable_names=\"");
	bool firstVar = true;
	core::Var::visit([&](const core::VarPtr &var) {
		if (!firstVar) {
			Log::printf(" ");
		}
		Log::printf("%s", var->name().c_str());
		firstVar = false;
	});
	Log::printf("\"\n");

	// complete cvar values based on VarType
	Log::printf("\tcase $prev_prev in\n");
	Log::printf("\t-set)\n");
	Log::printf("\t\tcase $prev in\n");
	// group boolean cvars for true/false completion
	core::String boolCvars;
	core::Var::visit([&](const core::VarPtr &var) {
		if (var->type() == core::VarType::Boolean) {
			if (!boolCvars.empty()) {
				boolCvars += "|";
			}
			boolCvars += var->name();
		}
	});
	if (!boolCvars.empty()) {
		Log::printf("\t\t%s)\n", boolCvars.c_str());
		Log::printf("\t\t\tcompopt +o nospace 2>/dev/null\n");
		Log::printf("\t\t\tCOMPREPLY=( $(compgen -W \"true false\" -- \"$cur\") )\n");
		Log::printf("\t\t\treturn\n");
		Log::printf("\t\t\t;;\n");
	}
	// group path cvars for file completion
	core::String pathCvars;
	core::Var::visit([&](const core::VarPtr &var) {
		if (var->type() == core::VarType::Path) {
			if (!pathCvars.empty()) {
				pathCvars += "|";
			}
			pathCvars += var->name();
		}
	});
	if (!pathCvars.empty()) {
		Log::printf("\t\t%s)\n", pathCvars.c_str());
		Log::printf("\t\t\tcompopt -o nospace 2>/dev/null\n");
		Log::printf("\t\t\tmapfile -t COMPREPLY < <(compgen -f -- \"$cur\")\n");
		Log::printf("\t\t\treturn\n");
		Log::printf("\t\t\t;;\n");
	}
	core::String dirCvars;
	core::Var::visit([&](const core::VarPtr &var) {
		if (var->type() == core::VarType::Directory) {
			if (!dirCvars.empty()) {
				dirCvars += "|";
			}
			dirCvars += var->name();
		}
	});
	if (!dirCvars.empty()) {
		Log::printf("\t\t%s)\n", dirCvars.c_str());
		Log::printf("\t\t\tcompopt -o nospace 2>/dev/null\n");
		Log::printf("\t\t\tmapfile -t COMPREPLY < <(compgen -d -- \"$cur\")\n");
		Log::printf("\t\t\treturn\n");
		Log::printf("\t\t\t;;\n");
	}
	// enum cvars with valid values - each gets its own case
	core::Var::visit([&](const core::VarPtr &var) {
		if (!var->validValues().empty()) {
			Log::printf("\t\t%s)\n", var->name().c_str());
			Log::printf("\t\t\tcompopt +o nospace 2>/dev/null\n");
			Log::printf("\t\t\tCOMPREPLY=( $(compgen -W \"");
			for (size_t n = 0; n < var->validValues().size(); ++n) {
				if (n > 0) {
					Log::printf(" ");
				}
				Log::printf("%s", var->validValues()[n].c_str());
			}
			Log::printf("\" -- \"$cur\") )\n");
			Log::printf("\t\t\treturn\n");
			Log::printf("\t\t\t;;\n");
		}
	});
	Log::printf("\t\t*)\n");
	Log::printf("\t\t\treturn 0\n");
	Log::printf("\t\t\t;;\n");
	Log::printf("\t\tesac\n");
	Log::printf("\t\t;;\n");
	Log::printf("\tesac\n");

	Log::printf("\tcase $prev in\n");
	for (const Argument & arg : arguments()) {
		core::String args = arg.longArg();
		if (!arg.shortArg().empty()) {
			args += "|" + arg.shortArg();
		}
		if (arg.needsFile()) {
			Log::printf("\t%s)\n", args.c_str());
			Log::printf("\t\tcompopt -o nospace 2>/dev/null\n");
			Log::printf("\t\tmapfile -t COMPREPLY < <(compgen -f -- \"$cur\")\n");
			Log::printf("\t\t;;\n");
		} else if (arg.needsDirectory()) {
			Log::printf("\t%s)\n", args.c_str());
			Log::printf("\t\tcompopt -o nospace 2>/dev/null\n");
			Log::printf("\t\tmapfile -t COMPREPLY < <(compgen -d -- \"$cur\")\n");
			Log::printf("\t\t;;\n");
		} else if (!arg.validValues().empty()) {
			Log::printf("\t%s)\n", args.c_str());
			Log::printf("\t\tlocal valid_values=\"");
			for (size_t n = 0; n < arg.validValues().size(); ++n) {
				if (n > 0) {
					Log::printf(" ");
				}
				Log::printf("%s", arg.validValues()[n].c_str());
			}
			Log::printf("\"\n");
			Log::printf("\t\tcompopt +o nospace 2>/dev/null\n");
			Log::printf("\t\tCOMPREPLY=( $(compgen -W \"$valid_values\" -- \"$cur\") )\n");
			Log::printf("\t\t;;\n");
		}
	}
	Log::printf("\t-set)\n");
	Log::printf("\t\tcompopt +o nospace 2>/dev/null\n");
	Log::printf("\t\tCOMPREPLY=( $(compgen -W \"$variable_names\" -- \"$cur\") )\n");
	Log::printf("\t\t;;\n");
	Log::printf("\t*)\n");
	Log::printf("\t\tcompopt +o nospace 2>/dev/null\n");
	Log::printf("\t\tCOMPREPLY=( $(compgen -W \"$options\" -- \"$cur\") )\n");
	Log::printf("\t\t;;\n");
	Log::printf("\tesac\n");
	Log::printf("}\n");
	core::String binary = core::string::extractFilenameWithExtension(_argv[0]);
	if (binary.empty()) {
		binary = fullAppname();
	}
	// https://www.gnu.org/software/bash/manual/html_node/Programmable-Completion-Builtins.html
	Log::printf("complete -o nosort -F _%s_completion -o bashdefault -- %s\n", appname().c_str(), binary.c_str());
}

void App::powershellCompletion() const {
	core::String binary = core::string::extractFilenameWithExtension(_argv[0]);
	if (binary.empty()) {
		binary = fullAppname();
	}

	Log::printf("Register-ArgumentCompleter -Native -CommandName '%s' -ScriptBlock {\n", binary.c_str());
	Log::printf("\tparam($wordToComplete, $commandAst, $cursorPosition)\n");
	Log::printf("\t$tokens = $commandAst.ToString().Split()\n");
	Log::printf("\t$prevToken = if ($tokens.Count -ge 2) { $tokens[$tokens.Count - 2] } else { '' }\n");
	Log::printf("\t$prevPrevToken = if ($tokens.Count -ge 3) { $tokens[$tokens.Count - 3] } else { '' }\n");

	// cvar value completion when prev_prev is -set
	Log::printf("\tif ($prevPrevToken -eq '-set') {\n");
	Log::printf("\t\tswitch ($prevToken) {\n");
	{
		bool firstBool = true;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Boolean) {
				if (firstBool) {
					Log::printf("\t\t\t{ $_ -in @(");
					firstBool = false;
				} else {
					Log::printf(", ");
				}
				Log::printf("'%s'", var->name().c_str());
			}
		});
		if (!firstBool) {
			Log::printf(") } {\n");
			Log::printf("\t\t\t\t@('true', 'false') | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n");
			Log::printf("\t\t\t\t\t[System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $_)\n");
			Log::printf("\t\t\t\t}\n");
			Log::printf("\t\t\t}\n");
		}

		core::Var::visit([&](const core::VarPtr &var) {
			if (!var->validValues().empty()) {
				Log::printf("\t\t\t'%s' {\n", var->name().c_str());
				Log::printf("\t\t\t\t@(");
				for (size_t n = 0; n < var->validValues().size(); ++n) {
					if (n > 0) {
						Log::printf(", ");
					}
					Log::printf("'%s'", var->validValues()[n].c_str());
				}
				Log::printf(") | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n");
				Log::printf("\t\t\t\t\t[System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $_)\n");
				Log::printf("\t\t\t\t}\n");
				Log::printf("\t\t\t}\n");
			}
		});

		bool firstPath = true;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Path) {
				if (firstPath) {
					Log::printf("\t\t\t{ $_ -in @(");
					firstPath = false;
				} else {
					Log::printf(", ");
				}
				Log::printf("'%s'", var->name().c_str());
			}
		});
		if (!firstPath) {
			Log::printf(") } {\n");
			Log::printf("\t\t\t\tGet-ChildItem -Path \"$wordToComplete*\" -ErrorAction SilentlyContinue | ForEach-Object {\n");
			Log::printf("\t\t\t\t\t[System.Management.Automation.CompletionResult]::new($_.FullName, $_.Name, 'ProviderItem', $_.FullName)\n");
			Log::printf("\t\t\t\t}\n");
			Log::printf("\t\t\t}\n");
		}

		bool firstDir = true;
		core::Var::visit([&](const core::VarPtr &var) {
			if (var->type() == core::VarType::Directory) {
				if (firstDir) {
					Log::printf("\t\t\t{ $_ -in @(");
					firstDir = false;
				} else {
					Log::printf(", ");
				}
				Log::printf("'%s'", var->name().c_str());
			}
		});
		if (!firstDir) {
			Log::printf(") } {\n");
			Log::printf("\t\t\t\tGet-ChildItem -Path \"$wordToComplete*\" -Directory -ErrorAction SilentlyContinue | ForEach-Object {\n");
			Log::printf("\t\t\t\t\t[System.Management.Automation.CompletionResult]::new($_.FullName, $_.Name, 'ProviderItem', $_.FullName)\n");
			Log::printf("\t\t\t\t}\n");
			Log::printf("\t\t\t}\n");
		}
	}
	Log::printf("\t\t}\n");
	Log::printf("\t\treturn\n");
	Log::printf("\t}\n");

	// cvar name completion when prev is -set
	Log::printf("\tif ($prevToken -eq '-set') {\n");
	Log::printf("\t\t@(");
	{
		bool firstVar = true;
		core::Var::visit([&](const core::VarPtr &var) {
			if (!firstVar) {
				Log::printf(", ");
			}
			Log::printf("'%s'", var->name().c_str());
			firstVar = false;
		});
	}
	Log::printf(") | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n");
	Log::printf("\t\t\t[System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $_)\n");
	Log::printf("\t\t}\n");
	Log::printf("\t\treturn\n");
	Log::printf("\t}\n");

	// argument value completion
	Log::printf("\tswitch ($prevToken) {\n");
	for (const Argument &arg : arguments()) {
		if (arg.needsFile()) {
			Log::printf("\t\t{ $_ -in @('%s'", arg.longArg().c_str());
			if (!arg.shortArg().empty()) {
				Log::printf(", '%s'", arg.shortArg().c_str());
			}
			Log::printf(") } {\n");
			Log::printf("\t\t\tGet-ChildItem -Path \"$wordToComplete*\" -File -ErrorAction SilentlyContinue | ForEach-Object {\n");
			Log::printf("\t\t\t\t[System.Management.Automation.CompletionResult]::new($_.FullName, $_.Name, 'ProviderItem', $_.FullName)\n");
			Log::printf("\t\t\t}\n");
			Log::printf("\t\t}\n");
		} else if (arg.needsDirectory()) {
			Log::printf("\t\t{ $_ -in @('%s'", arg.longArg().c_str());
			if (!arg.shortArg().empty()) {
				Log::printf(", '%s'", arg.shortArg().c_str());
			}
			Log::printf(") } {\n");
			Log::printf("\t\t\tGet-ChildItem -Path \"$wordToComplete*\" -Directory -ErrorAction SilentlyContinue | ForEach-Object {\n");
			Log::printf("\t\t\t\t[System.Management.Automation.CompletionResult]::new($_.FullName, $_.Name, 'ProviderItem', $_.FullName)\n");
			Log::printf("\t\t\t}\n");
			Log::printf("\t\t}\n");
		} else if (!arg.validValues().empty()) {
			Log::printf("\t\t{ $_ -in @('%s'", arg.longArg().c_str());
			if (!arg.shortArg().empty()) {
				Log::printf(", '%s'", arg.shortArg().c_str());
			}
			Log::printf(") } {\n");
			Log::printf("\t\t\t@(");
			for (size_t n = 0; n < arg.validValues().size(); ++n) {
				if (n > 0) {
					Log::printf(", ");
				}
				Log::printf("'%s'", arg.validValues()[n].c_str());
			}
			Log::printf(") | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n");
			Log::printf("\t\t\t\t[System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $_)\n");
			Log::printf("\t\t\t}\n");
			Log::printf("\t\t}\n");
		}
	}
	Log::printf("\t}\n");

	// default: complete options and commands
	Log::printf("\t@(\n");
	Log::printf("\t\t'-set'\n");
	for (const Argument &arg : arguments()) {
		Log::printf("\t\t'%s'\n", arg.longArg().c_str());
		if (!arg.shortArg().empty()) {
			Log::printf("\t\t'%s'\n", arg.shortArg().c_str());
		}
	}
	command::Command::visitSorted([=](const command::Command &c) {
		Log::printf("\t\t'-%s'\n", c.name().c_str());
	});
	Log::printf("\t) | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n");
	Log::printf("\t\t$tooltip = switch ($_) {\n");
	Log::printf("\t\t\t'-set' { 'Set cvar value' }\n");
	for (const Argument &arg : arguments()) {
		core::String desc = core::string::replaceAll(arg.description(), "'", "''");
		Log::printf("\t\t\t'%s' { '%s' }\n", arg.longArg().c_str(), desc.c_str());
		if (!arg.shortArg().empty()) {
			Log::printf("\t\t\t'%s' { '%s' }\n", arg.shortArg().c_str(), desc.c_str());
		}
	}
	command::Command::visitSorted([=](const command::Command &c) {
		core::String help = core::string::replaceAll(c.help(), "'", "''");
		Log::printf("\t\t\t'-%s' { '%s' }\n", c.name().c_str(), help.c_str());
	});
	Log::printf("\t\t\tdefault { $_ }\n");
	Log::printf("\t\t}\n");
	Log::printf("\t\t[System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $tooltip)\n");
	Log::printf("\t}\n");
	Log::printf("}\n");
}

bool App::handleCompletion(const core::String &type) const {
	if (type == "bash") {
		bashCompletion();
		return true;
	} else if (type == "zsh") {
		zshCompletion();
		return true;
	} else if (type == "powershell") {
		powershellCompletion();
		return true;
	}
	Log::warn("Unknown completion type '%s' (supported: 'bash', 'zsh', 'powershell')", type.c_str());
	return false;
}

void App::printUsageHeader() const {
	Log::info("Version " PROJECT_VERSION);
}

void App::usageFooter() const {
	Log::info("Links:");
	Log::info(" * Bug reports: " PROJECT_HOMEPAGE_URL);
	Log::info(" * Mastodon: https://mastodon.social/@mgerhardy");
	Log::info(" * Discord: https://vengi-voxel.de/discord");

	if (core::getVar(cfg::MetricFlavor)->strVal().empty()) {
		Log::info(
			"Please enable anonymous usage statistics. You can do this by setting the metric_flavor cvar to 'json'");
		Log::info("Example: '%s -set metric_flavor json --input xxx --output yyy'", fullAppname().c_str());
	}
}

void App::usage() const {
	const core::VarDef logLevelDef(cfg::CoreLogLevel, (int)Log::Level::Info, (int)Log::Level::Trace, (int)Log::Level::Error, N_("Log level"), N_("The lower the value, the more you see. 1 is the highest log level, 5 is just fatal errors."));
	const core::VarPtr &logLevel = core::Var::registerVar(logLevelDef);
	logLevel->setVal((int)Log::Level::Info);
	Log::init();

	printUsageHeader();

	Log::info("Usage: %s [--help] [--version] [-set configvar value] [-commandname] %s", fullAppname().c_str(),
			  _additionalUsage.c_str());
	Log::info("------------");

	int maxWidthLong = 0;
	int maxWidthShort = 0;
	for (const Argument &a : _arguments) {
		maxWidthLong = core_max(maxWidthLong, (int)a.longArg().size());
		maxWidthShort = core_max(maxWidthShort, (int)a.shortArg().size());
	}
	int maxWidthOnlyLong = maxWidthLong + maxWidthShort + 3;
	for (const Argument &a : _arguments) {
		const core::String defaultVal =
			a.defaultValue().empty() ? "" : core::String::format(" (default: %s)", a.defaultValue().c_str());
		if (a.shortArg().empty()) {
			Log::info("%-*s - %s %s", maxWidthOnlyLong, a.longArg().c_str(), a.description().c_str(),
					  defaultVal.c_str());
		} else {
			Log::info("%-*s | %-*s - %s %s", maxWidthLong, a.longArg().c_str(), maxWidthShort, a.shortArg().c_str(),
					  a.description().c_str(), defaultVal.c_str());
		}
	}

	int maxWidth = 0;
	core::Var::visit([&](const core::VarPtr &v) { maxWidth = core_max(maxWidth, (int)v->name().size()); });
	command::Command::visit(
		[&](const command::Command &c) { maxWidth = core_max(maxWidth, (int)c.name().size()); });

	Log::info("------------");
	Log::info("Config variables:");
	util::visitVarSorted(
		[=](const core::VarPtr &v) {
			const uint32_t flags = v->getFlags();
			core::String flagsStr = "     ";
			const char *value = v->strVal().c_str();
			if ((flags & core::CV_READONLY) != 0) {
				flagsStr[0] = 'R';
			}
			if ((flags & core::CV_NOPERSIST) != 0) {
				flagsStr[1] = 'N';
			}
			if ((flags & core::CV_SECRET) != 0) {
				flagsStr[2] = 'X';
				value = "***secret***";
			}
			if (v->isDirty()) {
				flagsStr[4] = 'D';
			}
			Log::info("   %-*s %s %s", maxWidth, v->name().c_str(), flagsStr.c_str(), value);
			if (!v->title().empty()) {
				Log::info("   -- %s: %s", v->title().c_str(), v->description().c_str());
			}
			if (v->type() == core::VarType::Int) {
				Log::info("   -- min: %i, max: %i", v->intMinValue(), v->intMaxValue());
			} else if (v->type() == core::VarType::Float) {
				Log::info("   -- min: %f, max: %f", v->floatMinValue(), v->floatMaxValue());
			} else if (v->type() == core::VarType::Enum) {
				Log::info("   -- valid values: %s", core::string::join(v->validValues(), ", ").c_str());
			} else if (v->type() == core::VarType::Boolean) {
				Log::info("   -- valid values: true, false");
			}
		},
		0u);
	Log::info("Flags:");
	Log::info("   %-*s Readonly  can't get modified at runtime - only at startup", maxWidth, "R");
	Log::info("   %-*s Nopersist value won't get persisted in the cfg file", maxWidth, "N");
	Log::info("   %-*s Shader    changing the value would result in a recompilation of the shaders", maxWidth, "S");
	Log::info("   %-*s Dirty     the config variable is dirty, means that the initial value was changed", maxWidth,
			  "D");
	Log::info("   %-*s Secret    the value of the config variable won't be shown in the logs", maxWidth, "X");

	Log::info("------------");
	Log::info("Commands:");
	command::Command::visitSorted(
		[=](const command::Command &c) { Log::info("   %-*s %s", maxWidth, c.name().c_str(), c.help().c_str()); });
	Log::info("------------");
	Log::info("Search paths:");
	const io::Paths &paths = _filesystem->registeredPaths();
	for (const core::Path &path : paths) {
		Log::info(" * %s", path.c_str());
	}
	Log::info("------------");
	Log::info("Config variables can either be set via autoexec.cfg, %s.vars, environment or command line parameter.",
			  _appname.c_str());
	Log::info("Command aliases are stored in %s.aliases and can be created with: alias <name> \"command1 ; command2\"",
			  _appname.c_str());
	Log::info("The highest order is the command line. If you specify it on the command line, every other method");
	Log::info("will not be used. If the engine finds the cvar name in your environment variables, this one will");
	Log::info("take precedence over the one that is found in the configuration file. Next is the configuration");
	Log::info("file - this one will take precedence over the default settings that are specified in the code.");
	Log::info("The environment variable can be either lower case or upper case. For example it will work if you");
	Log::info("have CL_GAMMA or cl_gamma exported. The lower case variant has the higher priority.");
	Log::info("Examples:");
	Log::info("export the variable CORE_LOGLEVEL with the value 1 to override previous values.");
	Log::info("%s -set core_loglevel 1.", fullAppname().c_str());
}

void App::onAfterRunning() {
}

void App::onBeforeRunning() {
	_pipeBuffer.seek(_pipeBuffer.size());
	if (_pipe.read(_pipeBuffer) > 0) {
		_pipeBuffer.seek(_pipeReadPos);
		core::String command;
		while (_pipeBuffer.readLine(command)) {
			if (!command.empty()) {
				command::executeCommands(command);
			}
			_pipeReadPos = _pipeBuffer.pos();
		}
	}
}

AppState App::onRunning() {
	if (_logLevelVar->isDirty()) {
		Log::init();
		_logLevelVar->markClean();
	}

	command::Command::update(_deltaFrameSeconds);

	if (!_failedToSaveConfiguration && core::Var::needsSaving()) {
		if (!saveConfiguration()) {
			_failedToSaveConfiguration = true;
			Log::warn("Failed to save configuration");
		}
	}

	return AppState::Cleanup;
}

bool App::hasArg(const core::String &arg) const {
	for (int i = 1; i < _argc; ++i) {
		if (arg == _argv[i]) {
			return true;
		}
	}
	for (const Argument &a : _arguments) {
		// Unset shortArg is empty; must not match an empty argv token (e.g. -set var "").
		if (a.longArg() == arg || (!a.shortArg().empty() && a.shortArg() == arg)) {
			for (int i = 1; i < _argc; ++i) {
				if (a.longArg() == _argv[i] || (!a.shortArg().empty() && a.shortArg() == _argv[i])) {
					return true;
				}
			}
			break;
		}
	}
	return false;
}

core::String App::getArgVal(const core::String &arg, const core::String &defaultVal, int *argi) {
	int start = argi == nullptr ? 1 : core_max(1, *argi);
	for (int i = start; i < _argc; ++i) {
		if (arg != _argv[i]) {
			continue;
		}
		if (i + 1 < _argc) {
			if (argi != nullptr) {
				*argi = i + 1;
			}
			return _argv[i + 1];
		}
	}
	for (const Argument &a : _arguments) {
		if (a.longArg() != arg && (a.shortArg().empty() || a.shortArg() != arg)) {
			continue;
		}
		for (int i = start; i < _argc; ++i) {
			if (a.longArg() != _argv[i] && (a.shortArg().empty() || a.shortArg() != _argv[i])) {
				continue;
			}
			if (i + 1 < _argc) {
				if (argi != nullptr) {
					*argi = i + 1;
				}
				return _argv[i + 1];
			}
		}
		if (!a.mandatory()) {
			if (!defaultVal.empty()) {
				return defaultVal;
			}
			return a.defaultValue();
		}
		if (defaultVal.empty() && a.defaultValue().empty()) {
			requestQuit();
		}
		if (!defaultVal.empty()) {
			return defaultVal;
		}
		return a.defaultValue();
	}
	return core::String::Empty;
}

App::Argument &App::registerArg(const core::String &arg) {
	const App::Argument argument(arg);
	_arguments.push_back(argument);
	return _arguments.back();
}

bool App::saveConfiguration() {
	if (_organisation.empty() || _appname.empty()) {
		Log::debug("don't save the config variables because organisation or appname is missing");
		return false;
	}
	if (!_saveConfiguration) {
		Log::debug("Don't save the config variables for %s", _appname.c_str());
		return true;
	}
	const core::String filename = _appname + ".vars";
	Log::debug("save the config variables to '%s'", filename.c_str());
	core::String ss;
	ss.reserve(16384);
	util::visitVarSorted(
		[&](const core::VarPtr &var) {
			if ((var->getFlags() & core::CV_NOPERSIST) != 0u) {
				return;
			}
			const uint32_t flags = var->getFlags();
#ifdef __EMSCRIPTEN__
			// A link must not enable telemetry or redirect it on later visits.
			if ((flags & core::CV_FROMENV) != 0u &&
				(core::string::startsWith(var->name(), "metric_") || var->name() == cfg::HighscoreUrl)) {
				return;
			}
#endif
			core::String flagsStr;
			const char *value = var->strVal().c_str();
			if ((flags & core::CV_READONLY) == core::CV_READONLY) {
				flagsStr.append("R");
			}
			if ((flags & core::CV_SECRET) == core::CV_SECRET) {
				flagsStr.append("X");
			}
			ss += "\"";
			ss += var->name();
			ss += "\" \"";
			ss += value;
			ss += "\" \"";
			ss += flagsStr;
			ss += "\"\n";
		},
		0u);
	const bool savedVars = _filesystem->homeWrite(filename, ss);
	const core::String aliasesFilename = _appname + ".aliases";
	Log::debug("save the command aliases to '%s'", aliasesFilename.c_str());
	const bool savedAliases = _filesystem->homeWrite(aliasesFilename, command::Alias::serialize());
	return savedVars && savedAliases;
}

void App::shutdownTimeout() {
	// terminate any pending alarms
	alarm(0);
	const int timeoutInSecondsForCleanup = 10;
	alarm(timeoutInSecondsForCleanup);
}

AppState App::onCleanup() {
	_pipe.shutdown();

	if (_suspendRequested) {
		addBlocker(AppState::Init);
		return AppState::Init;
	}

	metric::count("stop");

	metric::shutdown();

	saveConfiguration();

	_threadPool->shutdown(true);
	http::shutdown();

	command::Command::shutdown();
	core::Var::shutdown();

	const SDL_AssertData *item = SDL_GetAssertionReport();
	while (item != nullptr) {
		Log::warn("'%s', %s (%s:%d), triggered %u times, always ignore: %s.\n", item->condition, item->function,
				  item->filename, item->linenum, item->trigger_count, item->always_ignore != 0 ? "yes" : "no");
		item = item->next;
	}
	SDL_ResetAssertionReport();

	_filesystem->shutdown();

	core_trace_shutdown();

	SDL_Quit();

	// disable the alarm again
	alarm(0);

	return AppState::Destroy;
}

AppState App::onDestroy() {
	// Help and shell completion can reach Destroy without Cleanup.
	http::shutdown();
	SDL_Quit();
	alarm(0);
	return AppState::InvalidAppState;
}

void App::readyForInit() {
	remBlocker(AppState::Init);
}

bool App::allowedToQuit() {
	return true;
}

void App::requestQuit() {
	if (AppState::Running == _curState) {
		if (_nextState != AppState::Cleanup) {
			if (allowedToQuit()) {
				shutdownTimeout();
				_nextState = AppState::Cleanup;
			}
		}
	} else if (_nextState != AppState::Destroy) {
		shutdownTimeout();
		_nextState = AppState::Destroy;
	}
}

void App::requestSuspend() {
	_nextState = AppState::Cleanup;
	_suspendRequested = true;
}

void App::openURL(const core::String &url) {
	SDL_OpenURL(url.c_str());
}

void App::writeConfigJson(io::WriteStream &stream) const {
	stream.writeString("{", false);
	bool first = true;
	core::Var::visit([&](const core::VarPtr &var) {
		if (!first) {
			stream.write(",", 1);
		} else {
			first = false;
		}
		stream.writeJsonString(var->name().c_str());
		stream.writeString(": {", false);
		stream.writeString("\"value\":", false);
		stream.writeJsonString(var->strVal().c_str());
		stream.writeStringFormat(false, ",\"flags\": %u", var->getFlags());
		stream.writeStringFormat(false, ",\"readonly\": %s", var->isReadOnly() ? "true" : "false");
		stream.writeStringFormat(false, ",\"secret\": %s", var->isSecret() ? "true" : "false");
		stream.writeStringFormat(false, ",\"persist\": %s", var->isPersisted() ? "true" : "false");
		stream.writeString(",\"title\": ", false);
		stream.writeJsonString(var->title().c_str());
		stream.writeString(",\"description\": ", false);
		stream.writeJsonString(var->description().c_str());
		if (var->hasMinMax()) {
			if (var->type() == core::VarType::Int) {
				stream.writeStringFormat(false, ",\"min\": %i, \"max\": %i", var->intMinValue(), var->intMaxValue());
			} else {
				stream.writeStringFormat(false, ",\"min\": %f, \"max\": %f", var->floatMinValue(),
										 var->floatMaxValue());
			}
		}
		stream.writeStringFormat(false, ",\"type\": \"%s\"", core::varTypeName(var->type()));
		const core::DynamicArray<core::String> &validValues = var->validValues();
		if (!validValues.empty()) {
			stream.writeStringFormat(false, ",\"valid_values\": [");
			for (size_t i = 0; i < validValues.size(); ++i) {
				if (i > 0) {
					stream.write(",", 1);
				}
				stream.writeJsonString(validValues[i].c_str());
			}
			stream.writeString("]", false);
		}

		writeConfigJsonExtra(stream, var);
		stream.writeString("}", false);
	});
	stream.writeString("}", false);
}

void App::writeConfigJsonExtra(io::WriteStream &stream, const core::VarPtr &var) const {
}

void App::schedule(core::Function<void()> &&f) {
	return _threadPool->schedule(core::forward<core::Function<void()>>(f));
}

} // namespace app
