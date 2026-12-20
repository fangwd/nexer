#include <algorithm>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <getopt.h>
#include <mutex>
#include <netdb.h>
#include <string>
#include <thread>
#include <vector>

#include <curl/curl.h>

#include "jsini.hpp"
#include "nexer/core/logger.h"
#include "nexer/http/http_client.h"
#include "nexer/runtime/instance_lock.h"
#include "nexer/runtime/nexer.h"

static bool resolve_config_file(char *path, size_t len);

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [options] [command] [args]\n", prog);
    fprintf(stderr, "Options:\n");
    fprintf(stderr,
            "  -c, --config <file>  Path to config file (default: %s)\n",
            NEXER_CONFIG);
    fprintf(stderr, "  -d, --daemon         With run: continue in the "
                    "background once startup succeeds\n");
    fprintf(stderr, "  -w, --web            Open the console in a browser "
                    "tab, first running in the background when no instance "
                    "is\n");
    fprintf(stderr, "  -h, --help           Show this help message\n");
    fprintf(stderr, "Commands:\n");
    fprintf(stderr, "  run                  Start the environment in the "
                    "foreground (default)\n");
    fprintf(stderr, "  validate             Parse and validate the config "
                    "without starting anything\n");
    fprintf(stderr, "  status               Show process states of the running "
                    "instance\n");
    fprintf(stderr, "  running              Exit 0 if an instance is running "
                    "for the config, 1 if not\n");
    fprintf(stderr, "  logs <app> [--follow]  Print captured output; --follow "
                    "streams new lines\n");
    fprintf(stderr, "  logs <app> --web       Open the console showing the "
                    "logs of <app>\n");
    fprintf(stderr, "  start <app> [--wait]   Start an app, and first a "
                    "background instance when none is running\n");
    fprintf(stderr, "  stop <app> [--wait]    Stop an app\n");
    fprintf(stderr, "  restart <app> [--wait] Restart an app\n");
    fprintf(stderr, "  shutdown [--wait]      Stop the running instance\n");
    fprintf(stderr, "<app> may name a group from the config: the command then "
                    "applies to each of its apps\n");
}

namespace {

// Blocking client for the admin API of a running instance.
class Control {
  private:
    nexer::Config &config_;
    std::string config_path_;
    std::string base_url_;
    std::string token_;
    nexer::HttpClient client_;

    // One followed log stream; `label` goes before each of its lines.
    struct Stream {
        std::string pending;
        std::string label;
    };

    void set_headers() {
        client_.clear_headers();
        client_.add_header("Content-Type: application/json");
        if (!token_.empty()) {
            client_.add_header(config_.admin().auth_header + ": " + token_);
        }
    }

    static std::string percent_encode(const std::string &text) {
        std::string encoded;
        for (unsigned char ch : text) {
            if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' ||
                ch == '~') {
                encoded += static_cast<char>(ch);
            } else {
                char hex[4];
                snprintf(hex, sizeof hex, "%%%02X", ch);
                encoded += hex;
            }
        }
        return encoded;
    }

    static size_t stream_callback(char *data, size_t size, size_t count,
                                  void *user) {
        // Streams of several apps print from their own threads.
        static std::mutex output;
        auto *stream = static_cast<Stream *>(user);
        auto *pending = &stream->pending;
        pending->append(data, size * count);
        size_t start = 0;
        while (true) {
            auto end = pending->find("\n\n", start);
            if (end == std::string::npos) {
                break;
            }
            std::string frame = pending->substr(start, end - start);
            start = end + 2;
            auto data_pos = frame.find("data: ");
            if (data_pos == std::string::npos) {
                continue;
            }
            jsini::Value event(frame.substr(data_pos + 6));
            if (event.is_object() && event["text"].is_string()) {
                std::lock_guard<std::mutex> lock(output);
                printf("%s[%s] %s\n", stream->label.c_str(),
                       static_cast<const char *>(event["pipe"]),
                       static_cast<const char *>(event["text"]));
                fflush(stdout);
            }
        }
        pending->erase(0, start);
        return size * count;
    }

  public:
    Control(nexer::Config &config, std::string config_path)
        : config_(config), config_path_(std::move(config_path)) {
        // The admin listener is local; a proxy from the environment (often
        // this instance's own) cannot reach it.
        client_.bypass_proxy();
        auto &admin = config_.admin();
        base_url_ = "http://" + admin.bind + ":" + std::to_string(admin.port);
        if (!admin.auth_token_env.empty()) {
            if (const char *value = std::getenv(admin.auth_token_env.c_str())) {
                token_ = value;
            }
        }
        if (token_.empty() && !admin.auth_token_file.empty()) {
            std::ifstream stream(admin.auth_token_file);
            if (stream.good()) {
                std::getline(stream, token_);
            }
        }
    }

    // Whether the admin listener accepts connections. A plain connect:
    // HttpClient reports a refused one on stderr.
    bool listening() const {
        auto &admin = config_.admin();
        addrinfo hints = {};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo *addresses = nullptr;
        if (getaddrinfo(admin.bind.c_str(), std::to_string(admin.port).c_str(),
                        &hints, &addresses) != 0) {
            return false;
        }
        bool connected = false;
        for (auto *address = addresses; address && !connected;
             address = address->ai_next) {
            int fd = socket(address->ai_family, address->ai_socktype,
                            address->ai_protocol);
            if (fd >= 0) {
                connected =
                    connect(fd, address->ai_addr, address->ai_addrlen) == 0;
                close(fd);
            }
        }
        freeaddrinfo(addresses);
        return connected;
    }

    // Whether the instance reports that it is on its way out.
    bool shutting_down() {
        if (!listening()) {
            return false;
        }
        set_headers();
        auto response = client_.request("GET", base_url_ + "/admin/readyz", "");
        if (!response || response->status() < 100) {
            return false;
        }
        jsini::Value json(
            std::string(response->body().data(), response->body().size()));
        return json.is_object() && json["shutting_down"].is_bool() &&
               static_cast<bool>(json["shutting_down"]);
    }

    // Address of the console, signed in: the token goes after the `#`,
    // which a browser keeps to itself.
    std::string console_url(const std::string &show) const {
        auto url = base_url_ + "/admin/ui#token=" + percent_encode(token_);
        return show.empty() ? url : url + "&show=" + percent_encode(show);
    }

    bool available() const {
        if (!config_.admin().enabled) {
            fprintf(stderr,
                    "nexer: the admin listener is disabled in %s; enable "
                    "`admin` to use control commands\n",
                    config_path_.c_str());
            return false;
        }
        return true;
    }

    // Returns the HTTP status, or -1 after printing a connection error. The
    // response body is returned in `payload`.
    int request(const std::string &method, const std::string &path,
                std::string &payload, const std::string &body = "") {
        set_headers();
        auto response = client_.request(method, base_url_ + path, body);
        if (!response || response->status() < 100) {
            fprintf(stderr,
                    "nexer: cannot reach the admin listener at %s (is the "
                    "instance running?)\n",
                    base_url_.c_str());
            return -1;
        }
        payload.assign(response->body().data(), response->body().size());
        if (response->status() >= 400) {
            jsini::Value json(payload);
            const char *message =
                json.is_object() && json["message"].is_string()
                    ? static_cast<const char *>(json["message"])
                    : "request failed";
            fprintf(stderr, "nexer: %s (%d)\n", message, response->status());
        }
        return response->status();
    }

    // Streams the SSE log endpoint until the connection closes.
    int follow(const std::string &path, const std::string &label = "") const {
        CURL *curl = curl_easy_init();
        if (!curl) {
            return 1;
        }
        Stream stream;
        stream.label = label;
        struct curl_slist *headers = nullptr;
        if (!token_.empty()) {
            headers = curl_slist_append(
                headers, (config_.admin().auth_header + ": " + token_).c_str());
        }
        auto url = base_url_ + path;
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, stream_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &stream);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
        auto result = curl_easy_perform(curl);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        if (result != CURLE_OK) {
            fprintf(stderr,
                    "nexer: cannot reach the admin listener at %s: %s\n",
                    base_url_.c_str(), curl_easy_strerror(result));
            return 1;
        }
        return status >= 400 ? 1 : 0;
    }
};

int command_validate(nexer::Config &config, const std::string &config_path) {
    (void)config;
    printf("%s: configuration is valid (%zu apps, %zu proxies)\n",
           config_path.c_str(), config.apps().size(), config.proxies().size());
    return 0;
}

int command_status(Control &control) {
    std::string payload;
    int status = control.request("GET", "/admin/processes", payload);
    if (status != 200) {
        return 1;
    }
    jsini::Value json(payload);
    printf("%-20s %-9s %-10s %-8s %-7s %s\n", "NAME", "TYPE", "STATE",
           "DESIRED", "PID", "LAST ERROR");
    auto &processes = json["processes"];
    for (size_t i = 0; i < processes.size(); i++) {
        auto &entry = processes[i];
        int64_t pid = entry["pid"].is_integer() ? (int64_t)entry["pid"] : -1;
        const char *last_error =
            entry["last_error"].is_object()
                ? (const char *)entry["last_error"]["message"]
                : "";
        printf("%-20s %-9s %-10s %-8s %-7s %s\n", (const char *)entry["name"],
               (const char *)entry["type"], (const char *)entry["state"],
               (const char *)entry["desired_state"],
               pid > 0 ? std::to_string(pid).c_str() : "-", last_error);
    }
    std::string ready_payload;
    int ready_status = control.request("GET", "/admin/readyz", ready_payload);
    if (ready_status == 200 || ready_status == 503) {
        jsini::Value ready(ready_payload);
        printf("readiness: %s\n", (const char *)ready["status"]);
    }
    return 0;
}

// The apps a command addresses: a group's members, or the one app named.
std::vector<std::string> resolve_apps(nexer::Config &config,
                                      const std::string &target) {
    auto group = config.groups().find(target);
    if (group == config.groups().end()) {
        return {target};
    }
    std::vector<std::string> apps;
    for (auto *app : group->second) {
        apps.push_back(app->name);
    }
    return apps;
}

bool known_target(nexer::Config &config, const std::string &target) {
    auto &apps = config.apps();
    return config.groups().count(target) ||
           std::any_of(apps.begin(), apps.end(),
                       [&](auto *app) { return app->name == target; });
}

// A concurrent command may have launched the instance moments ago: it
// listens right after taking its lock.
void wait_for_listener(Control &control, const std::string &config_path) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (nexer::InstanceLock::running(config_path) && !control.listening() &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

// Several apps print as one log: in time order, each line under its app's
// name.
int command_logs(Control &control, const std::vector<std::string> &apps,
                 bool follow) {
    bool labelled = apps.size() > 1;
    int width = 0;
    for (auto &app : apps) {
        width = std::max(width, static_cast<int>(app.size()));
    }
    auto label = [&](const std::string &app) {
        return labelled ? app + std::string(width - app.size(), ' ') + " | "
                        : std::string();
    };

    if (follow) {
        std::vector<int> results(apps.size(), 0);
        std::vector<std::thread> threads;
        for (size_t i = 0; i < apps.size(); i++) {
            threads.emplace_back([&, i] {
                results[i] = control.follow("/admin/processes/" + apps[i] +
                                                "/logs/stream",
                                            label(apps[i]));
            });
        }
        int result = 0;
        for (size_t i = 0; i < threads.size(); i++) {
            threads[i].join();
            result = result ? result : results[i];
        }
        return result;
    }

    struct Line {
        std::string ts;
        std::string text;
    };
    std::vector<Line> lines;
    for (auto &app : apps) {
        std::string payload;
        if (control.request("GET", "/admin/processes/" + app + "/logs",
                            payload) != 200) {
            return 1;
        }
        jsini::Value json(payload);
        auto &entries = json["entries"];
        for (size_t i = 0; i < entries.size(); i++) {
            auto &entry = entries[i];
            // An empty line's text reads as a null pointer.
            const char *text = (const char *)entry["text"];
            std::string ts = (const char *)entry["ts"];
            lines.push_back({ts, ts + " " + label(app) + "[" +
                                     (const char *)entry["pipe"] + "] " +
                                     (text ? text : "")});
        }
    }
    std::stable_sort(lines.begin(), lines.end(),
                     [](const Line &a, const Line &b) { return a.ts < b.ts; });
    for (auto &line : lines) {
        printf("%s\n", line.text.c_str());
    }
    return 0;
}

// Opens the console with $BROWSER, or the desktop's way of opening an
// address.
int command_web(const Control &control, const std::string &config_path,
                const std::string &show) {
    if (!nexer::InstanceLock::running(config_path)) {
        fprintf(stderr, "nexer: no instance is running for %s\n",
                config_path.c_str());
        return 1;
    }
#ifdef __APPLE__
    const char *opener = "open";
#else
    const char *opener = "xdg-open";
#endif
    if (const char *browser = std::getenv("BROWSER"); browser && *browser) {
        opener = browser;
    }
    auto url = control.console_url(show);
    pid_t pid = fork();
    if (pid == 0) {
        execlp(opener, opener, url.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr,
                "nexer: could not open a browser with %s; open this address "
                "yourself:\n%s\n",
                opener, url.c_str());
        return 1;
    }
    return 0;
}

// Requests `verb` for every app before waiting, so they proceed together.
int command_control(Control &control, const std::string &verb,
                    const std::vector<std::string> &apps, bool wait) {
    struct Operation {
        std::string app;
        std::string id;
    };
    std::vector<Operation> pending;
    int result = 0;
    for (auto &app : apps) {
        std::string payload;
        if (control.request("POST", "/admin/processes/" + app + "/" + verb,
                            payload) != 202) {
            result = 1;
            continue;
        }
        jsini::Value json(payload);
        std::string id = (const char *)json["operation"]["id"];
        printf("%s %s: accepted (operation %s)\n", verb.c_str(), app.c_str(),
               id.c_str());
        pending.push_back({app, id});
    }
    if (!wait) {
        return result;
    }
    while (!pending.empty()) {
        for (auto it = pending.begin(); it != pending.end();) {
            std::string payload;
            if (control.request("GET", "/admin/operations/" + it->id,
                                payload) != 200) {
                return 1;
            }
            jsini::Value state(payload);
            std::string value = (const char *)state["state"];
            if (value == "succeeded") {
                printf("%s %s: succeeded\n", verb.c_str(), it->app.c_str());
            } else if (value == "failed") {
                fprintf(stderr, "nexer: %s %s failed: %s\n", verb.c_str(),
                        it->app.c_str(),
                        (const char *)state["error"]["message"]);
                result = 1;
            } else {
                ++it;
                continue;
            }
            it = pending.erase(it);
        }
        if (!pending.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    return result;
}

int command_shutdown(Control &control, const std::string &config_path,
                     bool wait) {
    std::string payload;
    int status = control.request("POST", "/admin/shutdown", payload,
                                 "{\"reason\":\"nexer shutdown command\"}");
    if (status != 202) {
        return 1;
    }
    jsini::Value json(payload);
    printf("shutdown: %s\n", (const char *)json["status"]);
    if (!wait) {
        return 0;
    }
    // The instance holds its lock until it exits.
    while (nexer::InstanceLock::running(config_path)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    printf("shutdown: stopped\n");
    return 0;
}

const int kLaunchSignals[] = {SIGINT, SIGTERM, SIGHUP};
pid_t daemon_pid = 0;
volatile sig_atomic_t daemon_interrupted = 0;

void stop_daemon(int) {
    daemon_interrupted = 1;
    kill(daemon_pid, SIGTERM);
}

// --daemon parent: returns 0 once the child reports readiness, otherwise the
// child's exit code. Interrupting it stops the child and returns 1.
int wait_for_daemon(pid_t pid, int ready_fd, const std::string &log_file,
                    const sigset_t &unblocked) {
    daemon_pid = pid;
    struct sigaction action = {};
    action.sa_handler = stop_daemon;
    sigemptyset(&action.sa_mask);
    for (int signum : kLaunchSignals) {
        sigaction(signum, &action, nullptr);
    }
    sigprocmask(SIG_SETMASK, &unblocked, nullptr);

    char byte;
    ssize_t n;
    while ((n = read(ready_fd, &byte, 1)) < 0 && errno == EINTR) {
    }
    close(ready_fd);
    bool ready = n == 1 && !daemon_interrupted;
    int status = 0;
    if (!ready) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    // The child is on its own or gone; the caller may carry on.
    for (int signum : kLaunchSignals) {
        signal(signum, SIG_DFL);
    }
    if (ready) {
        printf("nexer: running in the background (pid %d)%s\n",
               static_cast<int>(pid),
               log_file.empty() ? "; output is discarded without logger.file"
                                : "");
        return 0;
    }
    if (daemon_interrupted) {
        return 1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

// --daemon child: drops the terminal, kept until now for startup errors, and
// releases the parent.
void detach(int ready_fd, const std::string &log_file) {
    int null_fd = open("/dev/null", O_RDWR);
    int out = log_file.empty()
                  ? null_fd
                  : open(log_file.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
    if (out < 0) {
        out = null_fd;
    }
    fflush(stdout);
    fflush(stderr);
    dup2(null_fd, 0);
    dup2(out, 1);
    dup2(out, 2);
    if (out > 2 && out != null_fd) {
        close(out);
    }
    if (null_fd > 2) {
        close(null_fd);
    }
    char byte = 1;
    if (write(ready_fd, &byte, 1) < 0) {
        // The parent is gone; nothing waits for this.
    }
    close(ready_fd);
}

// With `daemon` this returns twice: in the caller once the instance is up,
// and in the instance when it exits, where `*instance` is set.
int command_run(nexer::Config &config, const std::string &config_path,
                bool daemon, bool *instance = nullptr) {
    int ready_fd = -1;
    if (daemon) {
        // Forks before any event loop exists; the child takes the lock so it
        // records its own pid.
        int fds[2];
        if (pipe(fds) != 0) {
            fprintf(stderr, "nexer: pipe: %s\n", strerror(errno));
            return 1;
        }
        // Held back until the parent can pass them on to the child.
        sigset_t signals, unblocked;
        sigemptyset(&signals);
        for (int signum : kLaunchSignals) {
            sigaddset(&signals, signum);
        }
        sigprocmask(SIG_BLOCK, &signals, &unblocked);
        pid_t pid = fork();
        if (pid < 0) {
            fprintf(stderr, "nexer: fork: %s\n", strerror(errno));
            return 1;
        }
        if (pid > 0) {
            close(fds[1]);
            return wait_for_daemon(pid, fds[0], config.logger().file,
                                   unblocked);
        }
        sigprocmask(SIG_SETMASK, &unblocked, nullptr);
        close(fds[0]);
        fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        setsid();
        ready_fd = fds[1];
    }
    if (instance) {
        *instance = true;
    }

    nexer::InstanceLock lock;
    std::string error;
    if (!lock.acquire(config_path, error)) {
        fprintf(stderr, "nexer: %s\n", error.c_str());
        return 1;
    }
    default_logger.open(config.logger().file.c_str(), config.logger().level);
    nexer::Nexer nexer(config);
    if (daemon) {
        nexer.on_ready(
            [ready_fd, &config] { detach(ready_fd, config.logger().file); });
    }
    return nexer.run();
}

} // namespace

int main(int argc, char **argv) {
    std::string config_path;

    static struct option long_options[] = {
        {"config", required_argument, nullptr, 'c'},
        {"daemon", no_argument, nullptr, 'd'},
        {"web", no_argument, nullptr, 'w'},
        {"help", no_argument, nullptr, 'h'},
        {nullptr, 0, nullptr, 0},
    };

    bool daemon = false;
    bool console = false;
    int opt;
    while ((opt = getopt_long(argc, argv, "+c:dwh", long_options, nullptr)) !=
           -1) {
        switch (opt) {
        case 'c':
            config_path.assign(optarg);
            break;
        case 'd':
            daemon = true;
            break;
        case 'w':
            console = true;
            break;
        case 'h':
            print_usage(argv[0]);
            return 0;
        default:
            print_usage(argv[0]);
            return 1;
        }
    }

    std::string command = optind < argc ? argv[optind] : "run";
    if ((daemon || console) && command != "run") {
        fprintf(stderr, "nexer: --daemon and --web only apply to run\n");
        return 1;
    }
    std::vector<std::string> args(argv + std::min(optind + 1, argc),
                                  argv + argc);
    bool wait = false;
    bool follow = false;
    bool web = false;
    std::string target;
    for (auto &arg : args) {
        if (arg == "--wait") {
            wait = true;
        } else if (arg == "--follow" || arg == "-f") {
            follow = true;
        } else if (arg == "--web") {
            web = true;
        } else if (!arg.empty() && arg[0] == '-') {
            fprintf(stderr, "nexer: unknown option %s\n", arg.c_str());
            print_usage(argv[0]);
            return 1;
        } else if (target.empty()) {
            target = arg;
        } else {
            fprintf(stderr, "nexer: unexpected argument %s\n", arg.c_str());
            return 1;
        }
    }

    if (config_path.empty()) {
        char path[1024] = {0};
        if (!resolve_config_file(path, sizeof path)) {
            log_fatal("Cannot find %s", NEXER_CONFIG);
            return 1;
        }
        config_path.assign(path);
    }

    nexer::Config config;
    if (!nexer::Config::parse_file(config, config_path.c_str())) {
        log_fatal("Failed to parse %s", config_path.c_str());
        return 1;
    }

    if (command == "run" && !console) {
        return command_run(config, config_path, daemon);
    }
    if (command == "validate") {
        return command_validate(config, config_path);
    }
    if (command == "running") {
        bool running = nexer::InstanceLock::running(config_path);
        printf("nexer: %s\n", running ? "running" : "not running");
        return running ? 0 : 1;
    }

    bool needs_target = command == "logs" || command == "start" ||
                        command == "stop" || command == "restart";
    if (needs_target && target.empty()) {
        fprintf(stderr, "nexer: %s requires an app name\n", command.c_str());
        return 1;
    }
    if (!needs_target && command != "status" && command != "shutdown" &&
        !console) {
        fprintf(stderr, "nexer: unknown command %s\n", command.c_str());
        print_usage(argv[0]);
        return 1;
    }

    Control control(config, config_path);
    if (!control.available()) {
        return 2;
    }
    bool launches = command == "start" || console;
    if (launches) {
        wait_for_listener(control, config_path);
        // An instance on its way out is replaced once it is gone.
        if (control.shutting_down()) {
            printf("nexer: waiting for the running instance to shut down\n");
            fflush(stdout);
            while (nexer::InstanceLock::running(config_path)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    }
    if (launches && !nexer::InstanceLock::running(config_path)) {
        // No instance is there to reject the name.
        if (command == "start" && !known_target(config, target)) {
            fprintf(stderr, "nexer: unknown app or group %s\n", target.c_str());
            return 1;
        }
        bool instance = false;
        int code = command_run(config, config_path, true, &instance);
        if (instance) {
            return code;
        }
        // A failed launch is fine when a concurrent command won the lock.
        if (code != 0 && (daemon_interrupted ||
                          !nexer::InstanceLock::running(config_path))) {
            return code;
        }
        wait_for_listener(control, config_path);
    }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    int status = 1;
    if (command == "status") {
        status = command_status(control);
    } else if (console || (command == "logs" && web)) {
        status = command_web(control, config_path, target);
    } else if (command == "logs") {
        status = command_logs(control, resolve_apps(config, target), follow);
    } else if (command == "shutdown") {
        status = command_shutdown(control, config_path, wait);
    } else {
        auto apps = resolve_apps(config, target);
        if (command == "stop") {
            // A group lists dependencies first; they stop last.
            std::reverse(apps.begin(), apps.end());
        }
        status = command_control(control, command, apps, wait);
    }
    curl_global_cleanup();
    return status;
}

static bool resolve_config_file(char *path, size_t len) {
    if (!path || len == 0)
        return false;

    auto exists_noexcept = [](const std::filesystem::path &p) -> bool {
        std::error_code ec;
        return std::filesystem::exists(p, ec) && !ec;
    };

    auto set_path = [&](const std::filesystem::path &p) -> bool {
        const std::string s =
            p.string(); // narrow string (OK for typical config paths)
        if (s.size() + 1 > len)
            return false;
        std::memcpy(path, s.c_str(), s.size() + 1);
        return true;
    };

    // 1) Path was provided by caller (argument)
    if (path[0] != '\0') {
        return exists_noexcept(std::filesystem::path(path));
    }

    // 2) Try "./NEXER_CONFIG"
    if (!set_path(NEXER_CONFIG))
        return false;
    if (exists_noexcept(std::filesystem::path(path)))
        return true;

    // 3) Try user config dir
    // Prefer XDG_CONFIG_HOME on Unix; fall back to HOME/.config
#ifndef _WIN32
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        std::filesystem::path cand =
            std::filesystem::path(xdg) / "nexer" / NEXER_CONFIG;
        if (set_path(cand) && exists_noexcept(cand))
            return true;
    }

    if (const char *home = std::getenv("HOME"); home && *home) {
        std::filesystem::path cand =
            std::filesystem::path(home) / ".config" / "nexer" / NEXER_CONFIG;
        if (set_path(cand) && exists_noexcept(cand))
            return true;
    }
#else
    // Windows: prefer APPDATA (Roaming)
    if (const char *appdata = std::getenv("APPDATA"); appdata && *appdata) {
        std::filesystem::path cand =
            std::filesystem::path(appdata) / "nexer" / NEXER_CONFIG;
        if (set_path(cand) && exists_noexcept(cand))
            return true;
    }
    // Optional fallback if APPDATA isn't set
    if (const char *home = std::getenv("USERPROFILE"); home && *home) {
        std::filesystem::path cand = std::filesystem::path(home) / "AppData" /
                                     "Roaming" / "nexer" / NEXER_CONFIG;
        if (set_path(cand) && exists_noexcept(cand))
            return true;
    }
#endif

    return false;
}
