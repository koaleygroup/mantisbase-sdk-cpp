#include <mantisbase/sdk/client.hpp>

#include <httplib.h>
#include <iostream>
#include <thread>

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "CHECK failed: " #cond << " at " << __LINE__ << std::endl;          \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

int main() {
    httplib::Server svr;
    svr.Get("/api/v1/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":\"OK\"}", "application/json");
    });
    svr.Post("/api/v1/sys/admins/login", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":200,\"data\":{\"token\":\"tok\",\"user\":{\"id\":\"1\"}},\"error\":\"\"}",
                        "application/json");
    });
    svr.Get("/api/v1/entities/posts", [](const httplib::Request& req, httplib::Response& res) {
        if (req.get_header_value("Authorization") != "Bearer tok") {
            res.status = 401;
            res.set_content("{\"status\":401,\"data\":{},\"error\":\"unauthorized\"}", "application/json");
            return;
        }
        res.set_content(
            "{\"status\":200,\"data\":{\"items\":[],\"items_count\":0,\"limit\":10,\"has_more\":false,\"cursor\":null},\"error\":\"\"}",
            "application/json");
    });
    svr.Get("/api/v1/entities/posts/missing", [](const httplib::Request&, httplib::Response& res) {
        res.status = 404;
        res.set_content("{\"status\":404,\"data\":{},\"error\":\"missing\"}", "application/json");
    });
    svr.Get("/api/v1/custom/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":\"ok\",\"source\":\"script\"}", "application/json");
    });

    const int port = 18090;
    std::thread t([&] { svr.listen("127.0.0.1", port); });
    svr.wait_until_ready();

    mantisbase::sdk::Client client("http://127.0.0.1:18090");
    auto health = client.health();
    CHECK(health["status"] == "OK");
    client.loginAdmin("a@b.c", "pw");
    CHECK(client.token() == "tok");
    auto page = client.list("posts", "limit=10");
    CHECK(page["items_count"] == 0);
    auto raw = client.send("GET", "/api/v1/custom/health", nullptr, true);
    CHECK(raw["source"] == "script");
    bool threw = false;
    try {
        client.get("posts", "missing");
    } catch (const mantisbase::sdk::ClientError& e) {
        threw = e.status() == 404;
    }
    CHECK(threw);

    svr.stop();
    t.join();
    std::cout << "unit tests passed\n";
    return 0;
}
