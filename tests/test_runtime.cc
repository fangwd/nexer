// Subprocess integration coverage: drives an actual nexer process with
// temporary configs and loopback ports.
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>

#include "helper.h"
#include "jsini.hpp"
#include "nexer/core/timer.h"
#include "nexer/http/http_client.h"
#include "nexer/runtime/process.h"

namespace nexer {
namespace test {

namespace {

constexpr const char *kTokenEnv = "NEXER_ADMIN_TOKEN";
constexpr const char *kToken = "runtime-token";

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const char *prefix) {
        auto base = std::filesystem::temp_directory_path();
        auto ticks =
            std::chrono::steady_clock::now().time_since_epoch().count();
        std::stringstream ss;
        ss << prefix << '-' << ticks << '-' << getpid();
        path = base / ss.str();
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        assert(!ec);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

bool ProcessGone(int pid) { return kill(pid, 0) != 0 && errno == ESRCH; }

// Config files live in a temp dir, so command paths must be absolute.
std::string RunTestsPath() {
    return std::filesystem::absolute("build/run_tests").string();
}

int ParsePid(const std::string &output, const char *key) {
    auto pos = output.find(key);
    if (pos == std::string::npos) {
        return 0;
    }
    return atoi(output.c_str() + pos + strlen(key));
}

struct Runtime {
    TempDir dir{"nexer-runtime"};
    EventLoop loop;
    HttpClient client;
    int admin_port = 0;
    std::string config_path;
    std::shared_ptr<Process> process;
    std::string output;
    bool exited = false;
    int64_t exit_code = -1;
    int term_signal = 0;
    int pid = 0;

    // `apps` is the JSON array body; `root` adds more root-level entries.
    Runtime(const std::string &apps, const std::string &root = "",
            const std::string &shutdown =
                "default_grace_ms: 100, force_after_ms: 300") {
        static bool curl_ok = curl_global_init(CURL_GLOBAL_DEFAULT) == 0;
        assert(curl_ok);
        setenv(kTokenEnv, kToken, 1);
        client.bypass_proxy();
        admin_port = PickFreePort();
        assert(admin_port > 0);

        std::ostringstream conf;
        conf << "{\n  admin: { enabled: true, bind: '127.0.0.1', port: "
             << admin_port << ", auth_token_env: " << kTokenEnv
             << ", shutdown: { " << shutdown << " } },\n"
             << "  logger: { level: DEBUG, file: '"
             << (dir.path / "nexer.log").string() << "' },\n"
             << "  apps: [" << apps << "]";
        if (!root.empty()) {
            conf << ",\n  " << root;
        }
        conf << "\n}\n";
        config_path = (dir.path / "nexer.conf").string();
        std::ofstream file(config_path);
        file << conf.str();
        file.close();
    }

    void Start(const std::vector<std::string> &args = {}) {
        process = Process::create(loop, "./build/nexer");
        process->push_arg("--config");
        process->push_arg(config_path.c_str());
        for (auto &arg : args) {
            process->push_arg(arg.c_str());
        }
        process->on_data(
            [this](int, const char *s, size_t len) { output.append(s, len); });
        process->on_exit([this](int64_t code, int signal) {
            exited = true;
            exit_code = code;
            term_signal = signal;
        });
        assert(process->start());
        pid = process->pid();
        assert(pid > 0);
    }

    bool RunUntil(std::function<bool()> done, uint64_t timeout_ms = 5000) {
        bool satisfied = done();
        if (satisfied) {
            return true;
        }
        auto started = Timer::now();
        auto timer = Timer::create(loop, 10);
        std::weak_ptr<Timer> weak_timer = timer;
        timer->on_tick([&, weak_timer] {
            satisfied = done();
            if (satisfied || Timer::now() - started >= timeout_ms) {
                if (auto t = weak_timer.lock()) {
                    t->close();
                }
                loop.stop();
            }
        });
        timer->start();
        loop.run();
        return satisfied;
    }

    bool WaitExit(uint64_t timeout_ms = 5000) {
        return RunUntil([&] { return exited; }, timeout_ms);
    }

    bool WaitOutput(const char *needle, uint64_t timeout_ms = 5000) {
        return RunUntil(
            [&] { return output.find(needle) != std::string::npos; },
            timeout_ms);
    }

    std::string Url(const std::string &path) const {
        return "http://127.0.0.1:" + std::to_string(admin_port) + path;
    }

    std::unique_ptr<http::Response> Request(const std::string &method,
                                            const std::string &path,
                                            const std::string &body = "") {
        client.clear_headers();
        client.add_header(std::string("X-Nexer-Admin-Token: ") + kToken);
        return client.request(method, Url(path), body);
    }

    int Status(const std::string &method, const std::string &path,
               const std::string &body = "") {
        auto response = Request(method, path, body);
        return response ? response->status() : -1;
    }

    bool WaitReady(uint64_t timeout_ms = 5000) {
        return RunUntil([&] { return Status("GET", "/admin/readyz") == 200; },
                        timeout_ms);
    }

    std::string LogText() {
        std::ifstream file(dir.path / "nexer.log");
        std::stringstream ss;
        ss << file.rdbuf();
        return ss.str();
    }

    ~Runtime() {
        if (process && !exited) {
            process->kill(SIGKILL);
            WaitExit(2000);
        }
    }
};

std::string TreeApp(const char *name, const char *flags = "",
                    const char *extra = "auto_start: true") {
    std::string app = "{ name: ";
    app += name;
    app += ", command: { file: '" + RunTestsPath() + "', args: [helper, tree";
    if (*flags) {
        app += ", ";
        app += flags;
    }
    app += "] }, ";
    app += extra;
    app += " }";
    return app;
}

void AssertTreeGone(Runtime &runtime) {
    int leader = ParsePid(runtime.output, "leader=");
    int child = ParsePid(runtime.output, "child=");
    assert(leader > 0 && child > 0);
    assert(runtime.RunUntil([&] { return ProcessGone(child); }, 3000));
    assert(ProcessGone(leader));
}

} // namespace

static void should_exit_zero_on_sigterm_and_clean_descendants() {
    Runtime runtime(TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    auto started = Timer::now();
    assert(kill(runtime.pid, SIGTERM) == 0);
    assert(kill(runtime.pid, SIGTERM) == 0); // repeated signal is harmless
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0 && runtime.term_signal == 0);
    assert(Timer::now() - started < 3000);
    AssertTreeGone(runtime);
    assert(runtime.LogText().find("shutdown complete") != std::string::npos);
}

static void should_exit_zero_on_sigint() {
    Runtime runtime(TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());
    assert(kill(runtime.pid, SIGINT) == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
    AssertTreeGone(runtime);
}

static void should_exit_zero_on_sighup() {
    Runtime runtime(TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());
    assert(kill(runtime.pid, SIGHUP) == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
    AssertTreeGone(runtime);
}

// A killed instance cannot clean up; its orphan reaper does, escalating to
// SIGKILL for the child that ignores SIGTERM.
static void should_clean_descendants_when_killed() {
    Runtime runtime(TreeApp("a", "child-ignore-term"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());
    assert(kill(runtime.pid, SIGKILL) == 0);
    assert(runtime.WaitExit());
    assert(runtime.term_signal == SIGKILL);
    AssertTreeGone(runtime);
}

static void should_clean_descendants_of_a_leader_that_exits_early() {
    Runtime runtime(TreeApp("a", "exit-early"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    int child = ParsePid(runtime.output, "child=");
    assert(child > 0);
    // The leader exits at once; nexer tears the remaining group down.
    assert(runtime.RunUntil([&] { return ProcessGone(child); }, 3000));
    assert(runtime.Status("GET", "/admin/processes/a") == 200);
    assert(kill(runtime.pid, SIGTERM) == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
}

static void should_escalate_to_sigkill_for_descendants_ignoring_term() {
    Runtime runtime(TreeApp("a", "child-ignore-term"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());
    auto started = Timer::now();
    assert(kill(runtime.pid, SIGTERM) == 0);
    assert(runtime.WaitExit());
    auto elapsed = Timer::now() - started;
    assert(runtime.exit_code == 0);
    assert(elapsed >= 300 && elapsed < 4000);
    AssertTreeGone(runtime);
    assert(runtime.LogText().find("sending SIGKILL") != std::string::npos);
}

static void should_shutdown_over_http_and_deliver_the_response() {
    Runtime runtime(TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    auto response = runtime.Request("POST", "/admin/shutdown",
                                    "{\"reason\":\"integration\"}");
    assert(response && response->status() == 202);
    std::string body(response->body().data(), response->body().size());
    jsini::Value root(body);
    assert(root.is_object());
    assert(static_cast<std::string>(root["status"]) == "shutting_down");
    assert(static_cast<std::string>(root["reason"]) == "integration");

    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
    AssertTreeGone(runtime);
}

static void should_drain_proxy_connections_within_grace() {
    int proxy_port = PickFreePort();
    int echo_port = PickFreePort();
    std::ostringstream root;
    root << "proxies: [{ listen: " << proxy_port
         << ", upstreams: [{ host: '127.0.0.1', port: " << echo_port
         << " }] }],\n"
         << "  dummy: [{ type: tcp, listen: " << echo_port << ", echo: true }]";
    Runtime runtime(TreeApp("a"), root.str(),
                    "default_grace_ms: 2000, force_after_ms: 300");
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(proxy_port);
    assert(inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1);
    assert(connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0);
    assert(send(fd, "ping", 4, 0) == 4);
    char buffer[16] = {0};
    assert(recv(fd, buffer, sizeof buffer, 0) == 4);
    assert(std::string(buffer, 4) == "ping");

    auto started = Timer::now();
    assert(kill(runtime.pid, SIGTERM) == 0);
    // The listener closes immediately but the open connection drains.
    runtime.RunUntil([] { return false; }, 400);
    assert(!runtime.exited);
    int probe = socket(AF_INET, SOCK_STREAM, 0);
    assert(connect(probe, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
           0);
    close(probe);
    close(fd);
    assert(runtime.WaitExit());
    auto elapsed = Timer::now() - started;
    assert(runtime.exit_code == 0);
    assert(elapsed >= 400 && elapsed < 2000);
}

static void should_exit_one_when_an_auto_start_app_fails() {
    Runtime runtime(
        "{ name: broken, command: { file: ./build/does-not-exist }, "
        "auto_start: true }, " +
        TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    if (runtime.output.find("child=") != std::string::npos) {
        AssertTreeGone(runtime);
    }
    auto log = runtime.LogText();
    assert(log.find("auto-start failed for broken") != std::string::npos);
    assert(log.find("startup failed") != std::string::npos);
}

static void should_fail_startup_without_waiting_for_other_roots() {
    std::string never_ready =
        "{ name: slow, command: { file: '" + RunTestsPath() +
        "', args: [helper, tree] }, checker: { file: '" + RunTestsPath() +
        "', args: [helper, sleep], env: [NAME=never] }, auto_start: true }";
    Runtime runtime(
        "{ name: broken, command: { file: ./build/does-not-exist }, "
        "auto_start: true }, " +
            never_ready,
        "startup_timeout_ms: 0");
    runtime.Start();
    auto started = Timer::now();
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    assert(Timer::now() - started < 3000);
    if (runtime.output.find("child=") != std::string::npos) {
        AssertTreeGone(runtime);
    }
    assert(runtime.LogText().find("auto-start failed for broken") !=
           std::string::npos);
}

static void should_not_launch_later_roots_after_startup_failure() {
    TempDir scratch("nexer-marker");
    auto marker = (scratch.path / "launched").string();
    Runtime runtime(
        "{ name: broken, command: { file: ./build/does-not-exist }, "
        "auto_start: true }, { name: later, type: task, command: { "
        "file: sh, args: [-c, 'touch " +
        marker + "'] }, auto_start: true }");
    runtime.Start();
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    runtime.RunUntil([] { return false; }, 200);
    assert(access(marker.c_str(), F_OK) != 0);
}

static void should_exit_one_on_startup_timeout() {
    std::string app = "{ name: a, command: { file: '" + RunTestsPath() +
                      "', args: [helper, tree] "
                      "}, "
                      "checker: { file: '" +
                      RunTestsPath() +
                      "', args: [helper, sleep], env: "
                      "[NAME=never] }, auto_start: true }";
    Runtime runtime(app, "startup_timeout_ms: 400");
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.Status("GET", "/admin/readyz") == 503);
    auto started = Timer::now();
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    assert(Timer::now() - started < 3000);
    AssertTreeGone(runtime);
    assert(runtime.LogText().find("startup timed out") != std::string::npos);
}

static void should_report_readiness_after_checker_passes() {
    SetScenario("runtime-ready");
    std::string app = "{ name: a, command: { file: '" + RunTestsPath() +
                      "', args: [helper, tree] "
                      "}, "
                      "checker: { file: '" +
                      RunTestsPath() +
                      "', args: [helper, sleep], env: "
                      "[NAME=b] }, auto_start: true }";
    Runtime runtime(app);
    runtime.Start();
    assert(runtime.WaitOutput("child="));

    auto health = runtime.Request("GET", "/admin/healthz");
    assert(health && health->status() == 200);
    auto not_ready = runtime.Request("GET", "/admin/readyz");
    assert(not_ready && not_ready->status() == 503);
    std::string body(not_ready->body().data(), not_ready->body().size());
    jsini::Value root(body);
    assert(static_cast<std::string>(root["status"]) == "not_ready");
    assert(root["blocking"].size() == 1);
    assert(static_cast<std::string>(root["blocking"][0]["name"]) == "a");
    assert(static_cast<std::string>(root["blocking"][0]["state"]) ==
           "starting");

    assert(runtime.WaitReady());
    assert(runtime.LogText().find("nexer: ready (1 apps") != std::string::npos);
    assert(kill(runtime.pid, SIGTERM) == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
}

// Runs the nexer CLI synchronously and captures stdout+stderr.
struct CliResult {
    int64_t code = -1;
    std::string output;
};

static CliResult RunCli(const std::string &config_path,
                        std::vector<std::string> args,
                        uint64_t timeout_ms = 10000) {
    EventLoop loop;
    CliResult result;
    auto process = Process::create(loop, "./build/nexer");
    process->push_arg("--config");
    process->push_arg(config_path.c_str());
    for (auto &arg : args) {
        process->push_arg(arg.c_str());
    }
    process->on_data(
        [&](int, const char *s, size_t len) { result.output.append(s, len); });
    process->on_exit([&](int64_t code, int) { result.code = code; });
    process->set_timeout(timeout_ms);
    assert(process->start());
    loop.run();
    return result;
}

static void should_validate_without_starting_anything() {
    Runtime runtime(TreeApp("a"));
    auto ok = RunCli(runtime.config_path, {"validate"});
    assert(ok.code == 0);
    assert(access("./build/nexer", X_OK) == 0);
    assert(ok.output.find("configuration is valid") != std::string::npos);
    assert(ok.output.find("child=") == std::string::npos);
    assert(RunCli(runtime.config_path, {"status"}).code == 1); // not running

    auto bad_path = (runtime.dir.path / "bad.conf").string();
    std::ofstream bad(bad_path);
    bad << "{ apps: [{ name: a, type: task, checker: { file: x } }] }";
    bad.close();
    assert(RunCli(bad_path, {"validate"}).code == 1);
}

static void should_control_apps_from_the_cli() {
    Runtime runtime(TreeApp("a") + ", " +
                    TreeApp("idle", "", "auto_start: false"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    auto status = RunCli(runtime.config_path, {"status"});
    assert(status.code == 0);
    assert(status.output.find("a ") != std::string::npos);
    assert(status.output.find("ready") != std::string::npos);
    assert(status.output.find("readiness: ready") != std::string::npos);

    auto logs = RunCli(runtime.config_path, {"logs", "a"});
    assert(logs.code == 0);
    assert(logs.output.find("leader=") != std::string::npos);

    auto stop = RunCli(runtime.config_path, {"stop", "a", "--wait"});
    assert(stop.code == 0);
    assert(stop.output.find("stop a: succeeded") != std::string::npos);
    AssertTreeGone(runtime);
    // A stopped required app makes readiness false.
    assert(runtime.Status("GET", "/admin/readyz") == 503);
    auto after = RunCli(runtime.config_path, {"status"});
    assert(after.output.find("stopped") != std::string::npos);
    assert(after.output.find("readiness: not_ready") != std::string::npos);

    auto missing = RunCli(runtime.config_path, {"start", "nope", "--wait"});
    assert(missing.code == 1);
    assert(missing.output.find("process not found") != std::string::npos);

    runtime.output.clear();
    auto start = RunCli(runtime.config_path, {"start", "a", "--wait"});
    assert(start.code == 0);
    assert(start.output.find("start a: succeeded") != std::string::npos);
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    int before = ParsePid(runtime.output, "leader=");
    runtime.output.clear();
    auto restart = RunCli(runtime.config_path, {"restart", "a", "--wait"});
    assert(restart.code == 0);
    assert(runtime.WaitOutput("child="));
    assert(ParsePid(runtime.output, "leader=") != before);

    auto shutdown = RunCli(runtime.config_path, {"shutdown"});
    assert(shutdown.code == 0);
    assert(shutdown.output.find("shutdown:") != std::string::npos);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
    AssertTreeGone(runtime);
}

// A proxy in the environment, often the instance's own, must not capture
// control commands.
static void should_control_an_instance_despite_proxy_environment() {
    Runtime runtime(TreeApp("a"));
    runtime.Start();
    assert(runtime.WaitOutput("child="));
    assert(runtime.WaitReady());

    setenv("http_proxy", "http://127.0.0.1:1", 1);
    auto status = RunCli(runtime.config_path, {"status"});
    // The stream stays open, so the timeout ends it.
    auto follow = RunCli(runtime.config_path, {"logs", "a", "--follow"}, 500);
    auto shutdown = RunCli(runtime.config_path, {"shutdown"});
    unsetenv("http_proxy");
    assert(status.code == 0);
    assert(follow.output.find("cannot reach") == std::string::npos);
    assert(shutdown.code == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 0);
}

static void should_fail_startup_without_admin_token() {
    Runtime runtime(TreeApp("a"));
    unsetenv(kTokenEnv);
    runtime.Start();
    setenv(kTokenEnv, kToken, 1);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    assert(runtime.output.find("child=") == std::string::npos);
    assert(runtime.LogText().find("no admin token configured") !=
           std::string::npos);
}

static void should_refuse_control_commands_when_admin_is_disabled() {
    Runtime runtime(TreeApp("a"));
    std::ofstream file(runtime.config_path);
    file << "{ admin: { enabled: false }, apps: [" << TreeApp("a") << "] }";
    file.close();
    auto status = RunCli(runtime.config_path, {"status"});
    assert(status.code == 2);
    assert(status.output.find("admin listener is disabled") !=
           std::string::npos);
}

static void should_run_one_instance_per_config() {
    Runtime first(TreeApp("a"));
    first.Start();
    assert(first.WaitOutput("child="));

    auto duplicate = RunCli(first.config_path, {"run"});
    assert(duplicate.code == 1);
    assert(duplicate.output.find("already running") != std::string::npos);
    assert(duplicate.output.find("child=") == std::string::npos);

    // A different config runs independently.
    Runtime second(TreeApp("b"));
    second.Start();
    assert(second.WaitOutput("child="));
    assert(second.WaitReady());

    // A killed instance releases its lock.
    assert(kill(first.pid, SIGKILL) == 0);
    assert(first.WaitExit());
    Runtime again(TreeApp("a"));
    std::ofstream same(again.config_path);
    same.close();
    std::filesystem::copy_file(
        first.config_path, again.config_path,
        std::filesystem::copy_options::overwrite_existing);
    again.config_path = first.config_path;
    again.admin_port = first.admin_port;
    again.Start();
    assert(again.WaitOutput("child="));
    assert(again.WaitReady());
    assert(kill(again.pid, SIGTERM) == 0);
    assert(again.WaitExit());
    assert(again.exit_code == 0);
    assert(kill(second.pid, SIGTERM) == 0);
    assert(second.WaitExit());
    assert(second.exit_code == 0);
}

// The launching command returns once startup succeeds; the instance keeps
// running with its output in logger.file.
static void should_run_in_the_background() {
    Runtime runtime(TreeApp("a"));
    assert(RunCli(runtime.config_path, {"running"}).code == 1);
    auto launch = RunCli(runtime.config_path, {"--daemon"});
    assert(launch.code == 0);
    int pid = ParsePid(launch.output, "background (pid ");
    assert(pid > 0);
    assert(launch.output.find("child=") == std::string::npos);
    assert(runtime.Status("GET", "/admin/readyz") == 200);
    assert(runtime.RunUntil(
        [&] { return runtime.LogText().find("child=") != std::string::npos; }));

    auto duplicate = RunCli(runtime.config_path, {"-d"});
    assert(duplicate.code == 1);
    assert(duplicate.output.find("already running") != std::string::npos);
    assert(RunCli(runtime.config_path, {"running"}).code == 0);

    assert(RunCli(runtime.config_path, {"shutdown"}).code == 0);
    assert(runtime.RunUntil([&] { return ProcessGone(pid); }));
    assert(RunCli(runtime.config_path, {"running"}).code == 1);
}

// A startup failure is reported by the launching command.
// The SIGTERM-ignoring child delays the exit until the SIGKILL escalation, so
// only a waiting shutdown finds the instance gone when it returns.
static void should_wait_for_a_background_instance_to_exit() {
    Runtime runtime(TreeApp("a", "child-ignore-term"));
    auto launch = RunCli(runtime.config_path, {"--daemon"});
    assert(launch.code == 0);
    int pid = ParsePid(launch.output, "background (pid ");
    assert(pid > 0);

    auto shutdown = RunCli(runtime.config_path, {"shutdown", "--wait"});
    assert(shutdown.code == 0);
    assert(shutdown.output.find("shutdown: stopped") != std::string::npos);
    assert(ProcessGone(pid));
    assert(RunCli(runtime.config_path, {"running"}).code == 1);

    assert(RunCli(runtime.config_path, {"--daemon"}).code == 0);
    assert(RunCli(runtime.config_path, {"shutdown", "--wait"}).code == 0);
}

static void should_fail_background_startup_in_the_foreground() {
    Runtime runtime("{ name: broken, command: { file: ./build/does-not-exist "
                    "}, auto_start: true }");
    auto launch = RunCli(runtime.config_path, {"--daemon"});
    assert(launch.code == 1);
    assert(launch.output.find("background") == std::string::npos);

    assert(RunCli(runtime.config_path, {"--daemon", "status"}).code == 1);
}

// Interrupting the launching command before startup succeeds stops the
// background instance too.
static void should_stop_a_background_launch_on_interrupt() {
    std::string app = "{ name: a, command: { file: '" + RunTestsPath() +
                      "', args: [helper, tree] }, checker: { file: '" +
                      RunTestsPath() +
                      "', args: [helper, sleep], env: [NAME=never] }, "
                      "auto_start: true }";
    Runtime runtime(app);
    runtime.Start({"--daemon"});
    assert(runtime.WaitOutput("child="));
    assert(runtime.Status("GET", "/admin/healthz") == 200);

    assert(kill(runtime.pid, SIGINT) == 0);
    assert(runtime.WaitExit());
    assert(runtime.exit_code == 1);
    AssertTreeGone(runtime);
    // A raw probe: HttpClient would report the refused connect on stderr.
    int probe = socket(AF_INET, SOCK_STREAM, 0);
    assert(probe >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(runtime.admin_port);
    assert(inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1);
    assert(connect(probe, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
           0);
    close(probe);
}

// `start` launches the instance itself, but not for a name the config lacks.
static void should_start_an_instance_for_the_start_command() {
    Runtime runtime(TreeApp("web", "", "depends_on: [api]") + ", " +
                        TreeApp("api", "", "auto_start: false"),
                    "groups: { site: [web, api] }");
    auto unknown = RunCli(runtime.config_path, {"start", "nope"});
    assert(unknown.code == 1);
    assert(unknown.output.find("unknown app or group nope") !=
           std::string::npos);
    assert(RunCli(runtime.config_path, {"running"}).code == 1);

    auto start = RunCli(runtime.config_path, {"start", "site", "--wait"});
    assert(start.code == 0);
    assert(start.output.find("background (pid ") != std::string::npos);
    assert(start.output.find("start web: succeeded") != std::string::npos);
    assert(start.output.find("start api: succeeded") != std::string::npos);

    // Stopped as a group, `web` starts again only after `api` is allowed to.
    assert(RunCli(runtime.config_path, {"stop", "site", "--wait"}).code == 0);
    auto again = RunCli(runtime.config_path, {"start", "site", "--wait"});
    assert(again.code == 0);
    assert(again.output.find("start web: succeeded") != std::string::npos);

    assert(RunCli(runtime.config_path, {"shutdown", "--wait"}).code == 0);
}

// `--web` hands the browser the console's address with the token after the
// `#`, first running in the background when no instance is.
static void should_open_the_console() {
    Runtime runtime(TreeApp("a", "", "depends_on: [b]") + ", " +
                    TreeApp("b", "", "auto_start: false") + ", " +
                    TreeApp("c", "", "auto_start: false, conflicts: [a]"));
    setenv("BROWSER", "echo", 1);
    auto stopped = RunCli(runtime.config_path, {"logs", "a", "--web"});
    assert(stopped.code == 1);
    assert(stopped.output.find("no instance is running") != std::string::npos);
    assert(RunCli(runtime.config_path, {"--web", "status"}).code == 1);
    assert(RunCli(runtime.config_path, {"web"}).code == 1);

    auto address = runtime.Url("/admin/ui#token=") + kToken;
    auto launch = RunCli(runtime.config_path, {"--web"});
    assert(launch.code == 0);
    assert(launch.output.find("background (pid ") != std::string::npos);
    assert(launch.output.find(address + "\n") != std::string::npos);

    // An instance that runs already is only shown.
    auto again = RunCli(runtime.config_path, {"--web"});
    auto one = RunCli(runtime.config_path, {"logs", "a", "--web"});
    unsetenv("BROWSER");
    assert(again.code == 0);
    assert(again.output.find("background") == std::string::npos);
    assert(again.output.find(address + "\n") != std::string::npos);
    assert(one.code == 0);
    assert(one.output.find(address + "&show=a\n") != std::string::npos);

    // The console draws its map from what each app needs and conflicts with.
    auto list = runtime.Request("GET", "/admin/processes");
    assert(list && list->status() == 200);
    jsini::Value root(std::string(list->body().data(), list->body().size()));
    auto &processes = root["processes"];
    assert(processes.size() == 3);
    for (size_t i = 0; i < processes.size(); i++) {
        auto &process = processes[i];
        if (static_cast<std::string>(process["name"]) != "a") {
            continue;
        }
        assert(process["depends_on"].size() == 1);
        assert(static_cast<std::string>(process["depends_on"][0]) == "b");
        assert(process["conflicts"].size() == 1);
        assert(static_cast<std::string>(process["conflicts"][0]) == "c");
    }

    runtime.client.clear_headers();
    auto page = runtime.client.request("GET", runtime.Url("/admin/ui"));
    assert(page && page->status() == 200);
    assert(RunCli(runtime.config_path, {"shutdown", "--wait"}).code == 0);
}

// A start that meets an instance on its way out waits and launches another.
static void should_replace_an_instance_that_is_shutting_down() {
    // The SIGTERM-ignoring child holds the shutdown up until the SIGKILL.
    Runtime runtime(TreeApp("a", "child-ignore-term") + ", " +
                    TreeApp("idle", "", "auto_start: false"));
    auto launch = RunCli(runtime.config_path, {"--daemon"});
    assert(launch.code == 0);
    int pid = ParsePid(launch.output, "background (pid ");
    assert(pid > 0);

    assert(RunCli(runtime.config_path, {"shutdown"}).code == 0);
    auto start = RunCli(runtime.config_path, {"start", "idle", "--wait"});
    assert(start.code == 0);
    assert(start.output.find("waiting for the running instance") !=
           std::string::npos);
    int replacement = ParsePid(start.output, "background (pid ");
    assert(replacement > 0 && replacement != pid);
    assert(ProcessGone(pid));
    assert(start.output.find("start idle: succeeded") != std::string::npos);

    assert(RunCli(runtime.config_path, {"shutdown", "--wait"}).code == 0);
}

// Whichever command launches the instance, both get their app started.
static void should_share_an_instance_between_concurrent_starts() {
    Runtime runtime(TreeApp("a", "", "auto_start: false") + ", " +
                    TreeApp("b", "", "auto_start: false"));
    EventLoop loop;
    const char *apps[] = {"a", "b"};
    CliResult results[2];
    std::vector<std::shared_ptr<Process>> processes;
    for (int i = 0; i < 2; i++) {
        auto process = Process::create(loop, "./build/nexer");
        for (auto *arg : {"--config", runtime.config_path.c_str(), "start",
                          apps[i], "--wait"}) {
            process->push_arg(arg);
        }
        process->on_data([&results, i](int, const char *s, size_t len) {
            results[i].output.append(s, len);
        });
        process->on_exit(
            [&results, i](int64_t code, int) { results[i].code = code; });
        process->set_timeout(10000);
        assert(process->start());
        processes.push_back(process);
    }
    loop.run();
    for (int i = 0; i < 2; i++) {
        assert(results[i].code == 0);
        assert(results[i].output.find(std::string("start ") + apps[i] +
                                      ": succeeded") != std::string::npos);
    }
    assert(RunCli(runtime.config_path, {"shutdown", "--wait"}).code == 0);
}

void TestRuntime() {
    // Keep instance lock files out of the user's state directory.
    TempDir locks("nexer-locks");
    setenv("XDG_RUNTIME_DIR", locks.path.c_str(), 1);

    should_validate_without_starting_anything();
    should_control_apps_from_the_cli();
    should_control_an_instance_despite_proxy_environment();
    should_refuse_control_commands_when_admin_is_disabled();
    should_fail_startup_without_admin_token();
    should_run_one_instance_per_config();
    should_exit_zero_on_sigterm_and_clean_descendants();
    should_exit_zero_on_sigint();
    should_exit_zero_on_sighup();
    should_clean_descendants_when_killed();
    should_clean_descendants_of_a_leader_that_exits_early();
    should_escalate_to_sigkill_for_descendants_ignoring_term();
    should_shutdown_over_http_and_deliver_the_response();
    should_drain_proxy_connections_within_grace();
    should_exit_one_when_an_auto_start_app_fails();
    should_fail_startup_without_waiting_for_other_roots();
    should_not_launch_later_roots_after_startup_failure();
    should_exit_one_on_startup_timeout();
    should_report_readiness_after_checker_passes();
    should_run_in_the_background();
    should_wait_for_a_background_instance_to_exit();
    should_fail_background_startup_in_the_foreground();
    should_stop_a_background_launch_on_interrupt();
    should_open_the_console();
    should_start_an_instance_for_the_start_command();
    should_replace_an_instance_that_is_shutting_down();
    should_share_an_instance_between_concurrent_starts();
}

} // namespace test
} // namespace nexer
