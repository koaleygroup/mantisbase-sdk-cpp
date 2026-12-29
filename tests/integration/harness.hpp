#pragma once

#include <httplib.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

inline bool liveEnabled() {
    const char* bin = std::getenv("MB_TEST_BIN");
    const char* integ = std::getenv("MB_INTEGRATION");
    return (bin && *bin) || (integ && std::string(integ) == "1");
}

inline int freePort() {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    socklen_t len = sizeof(addr);
    getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len);
    int port = ntohs(addr.sin_port);
    close(fd);
    return port;
}

inline std::string platformAsset(const std::string& tag) {
    utsname u{};
    uname(&u);
    std::string machine = u.machine;
    bool arm = machine == "aarch64" || machine == "arm64";
#ifdef __APPLE__
    return "mantisbase_" + tag + "_darwin-aarch64.zip";
#else
    if (arm) return "mantisbase_" + tag + "_linux-aarch64.zip";
    return "mantisbase_" + tag + "_linux-x86_64.zip";
#endif
}

inline void copyTree(const fs::path& src, const fs::path& dest) {
    if (!fs::exists(src)) return;
    fs::create_directories(dest);
    for (auto& entry : fs::recursive_directory_iterator(src)) {
        auto rel = fs::relative(entry.path(), src);
        auto target = dest / rel;
        if (entry.is_directory()) fs::create_directories(target);
        else {
            fs::create_directories(target.parent_path());
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing);
        }
    }
}

inline void waitOk(const std::string& url) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < deadline) {
        try {
            auto pos = url.find("://");
            auto rest = url.substr(pos + 3);
            auto slash = rest.find('/');
            auto host = rest.substr(0, slash);
            auto path = rest.substr(slash);
            httplib::Client cli("http://" + host);
            cli.set_connection_timeout(1, 0);
            auto res = cli.Get(path);
            if (res && res->status == 200) return;
        } catch (...) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    throw std::runtime_error("timeout waiting for " + url);
}

inline fs::path findBinary(const fs::path& root) {
    for (auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        auto name = entry.path().filename().string();
        if (name == "mantisbase" || name == "mantisbase.exe") return entry.path();
    }
    throw std::runtime_error("mantisbase binary not found");
}

struct Harness {
    fs::path runDir;
    std::string baseUrl;
    std::string adminEmail = "admin@example.com";
    std::string adminPassword = "sdk-test-password-1";
    pid_t pid = -1;
    bool disableScripting = false;

    explicit Harness(bool disable = false) : disableScripting(disable) {}

    ~Harness() { stop(); }

    void start() {
        char tmpl[] = "/tmp/mantis-cpp-XXXXXX";
        char* made = mkdtemp(tmpl);
        if (!made) throw std::runtime_error("mkdtemp failed");
        runDir = made;
        auto binDir = runDir / "bin";
        fs::create_directories(binDir);
        fs::path binary;
        if (const char* override = std::getenv("MB_TEST_BIN"); override && *override) {
            binary = binDir / "mantisbase";
            fs::copy_file(override, binary, fs::copy_options::overwrite_existing);
        } else {
            std::string tag = std::getenv("MB_TEST_VERSION") ? std::getenv("MB_TEST_VERSION") : "v0.5.0-alpha.2";
            auto asset = platformAsset(tag);
            auto zipPath = runDir / asset;
            auto url = "https://github.com/allankoechke/mantisbase/releases/download/" + tag + "/" + asset;
            std::string cmd = "curl -fsSL -o " + zipPath.string() + " " + url;
            if (std::system(cmd.c_str()) != 0) throw std::runtime_error("download failed");
            auto unpack = runDir / "unpacked";
            fs::create_directories(unpack);
            std::string unzipCmd = "unzip -qo " + zipPath.string() + " -d " + unpack.string();
            if (std::system(unzipCmd.c_str()) != 0) throw std::runtime_error("unzip failed");
            binary = binDir / "mantisbase";
            fs::copy_file(findBinary(unpack), binary, fs::copy_options::overwrite_existing);
        }
        fs::permissions(binary, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);

        auto data = runDir / "data";
        auto scripts = runDir / "scripts";
        auto migrations = runDir / "migrations";
        auto pub = runDir / "public";
        for (auto& p : {data, scripts, migrations, pub}) fs::create_directories(p);
        copyTree(fs::path(MB_SDK_SOURCE_DIR) / "tests/integration/scripts", scripts);
        if (!disableScripting) copyTree(fs::path(MB_SDK_SOURCE_DIR) / "tests/integration/migrations", migrations);

        setenv("MB_JWT_SECRET", "sdk-integration-test-secret-key-32b", 1);
        {
            pid_t add = fork();
            if (add == 0) {
                execl(binary.c_str(), binary.c_str(), "--data-dir", data.c_str(), "admins", "--add",
                      adminEmail.c_str(), adminPassword.c_str(), static_cast<char*>(nullptr));
                _exit(127);
            }
            int status = 0;
            waitpid(add, &status, 0);
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) throw std::runtime_error("admins --add failed");
        }

        int port = freePort();
        baseUrl = "http://127.0.0.1:" + std::to_string(port);
        pid = fork();
        if (pid == 0) {
            auto log = (runDir / "server.log").string();
            int fd = open(log.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            if (fd >= 0) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
            }
            std::vector<std::string> args = {
                binary.string(),
                "--data-dir", data.string(),
                "--scripts-dir", scripts.string(),
                "--migrations-dir", migrations.string(),
                "--public-dir", pub.string(),
            };
            if (disableScripting) args.push_back("--disable-scripting");
            args.insert(args.end(), {"serve", "--host", "127.0.0.1", "--port", std::to_string(port), "--skip-admin-setup"});
            std::vector<char*> argv;
            for (auto& a : args) argv.push_back(a.data());
            argv.push_back(nullptr);
            execv(binary.c_str(), argv.data());
            _exit(127);
        }
        waitOk(baseUrl + "/api/v1/health");
        if (!disableScripting) waitOk(baseUrl + "/api/v1/custom/health");
    }

    void stop() {
        if (pid > 0) {
            kill(pid, SIGTERM);
            int status = 0;
            waitpid(pid, &status, 0);
            pid = -1;
        }
        if (!runDir.empty()) {
            std::error_code ec;
            fs::remove_all(runDir, ec);
            runDir.clear();
        }
    }
};
