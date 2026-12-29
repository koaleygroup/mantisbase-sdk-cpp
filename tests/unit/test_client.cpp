#include <mantisbase/sdk/client.hpp>

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <memory>
#include <string>
#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "CHECK failed: " #cond << " at " << __LINE__ << std::endl;          \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

namespace {
std::string b64url(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(tbl[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(tbl[((val << 8) >> (valb + 8)) & 0x3F]);
    return out;
}

std::string jwtWithExp(long exp) {
    std::ostringstream payload;
    payload << "{\"exp\":" << exp << "}";
    return "eyJhbGciOiJub25lIn0." + b64url(payload.str()) + ".sig";
}

void envelope(httplib::Response& res, const std::string& data, int status = 200) {
    res.status = status;
    res.set_content("{\"status\":" + std::to_string(status) + ",\"data\":" + data + ",\"error\":\"\"}", "application/json");
}
}  // namespace

int main() {
    httplib::Server svr;
    svr.Get("/api/v1/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":\"OK\"}", "application/json");
    });
    svr.Post("/api/v1/sys/admins/login", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"token\":\"tok\",\"user\":{\"id\":\"1\"}}");
    });
    svr.Get("/api/v1/entities/posts", [](const httplib::Request& req, httplib::Response& res) {
        if (req.get_header_value("Authorization") != "Bearer tok" &&
            req.get_header_value("Authorization") != "Bearer fresh") {
            res.status = 401;
            res.set_content("{\"status\":401,\"data\":{},\"error\":\"unauthorized\"}", "application/json");
            return;
        }
        envelope(res, "{\"items\":[],\"items_count\":0,\"limit\":10,\"has_more\":false,\"cursor\":null}");
    });
    svr.Post("/api/v1/entities/posts", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"p1\",\"title\":\"t\"}", 201);
    });
    svr.Get("/api/v1/entities/posts/p1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"p1\",\"title\":\"t\"}");
    });
    svr.Patch("/api/v1/entities/posts/p1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"p1\",\"title\":\"u\"}");
    });
    svr.Delete("/api/v1/entities/posts/p1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/entities/posts/missing", [](const httplib::Request&, httplib::Response& res) {
        res.status = 404;
        res.set_content("{\"status\":404,\"data\":{},\"error\":\"missing\"}", "application/json");
    });
    svr.Post("/api/v1/schemas", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"name\":\"posts\"}", 201);
    });
    svr.Get("/api/v1/custom/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"status\":\"ok\",\"source\":\"script\"}", "application/json");
    });
    svr.Get("/api/v1/auth/users/methods", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"password\":true}");
    });
    svr.Get("/api/v1/auth/verify", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"1\"}");
    });
    svr.Post("/api/v1/auth/users/otp/request", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"sent\":true}");
    });
    svr.Post("/api/v1/auth/users/otp/login", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"token\":\"otp-tok\",\"user\":{\"id\":\"1\"}}");
    });
    svr.Post("/api/v1/auth/users/verify-email/request", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"sent\":true}");
    });
    svr.Get("/api/v1/auth/users/verify-email", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("<html>ok</html>", "text/html");
    });
    svr.Post("/api/v1/auth/users/verify-email", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"verified\":true}");
    });
    svr.Post("/api/v1/auth/users/password-reset/request", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"sent\":true}");
    });
    svr.Post("/api/v1/auth/users/password-reset", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"reset\":true}");
    });
    svr.Get("/api/v1/auth/users/oauth/providers", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[{\"name\":\"google\"}]");
    });
    svr.Get("/api/v1/auth/users/oauth/accounts", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
    });
    svr.Post("/api/v1/auth/users/oauth/link/google", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"url\":\"https://example\"}");
    });
    svr.Delete("/api/v1/auth/users/oauth/link/google", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/auth/users/api-keys", [](const httplib::Request& req, httplib::Response& res) {
        if (req.has_param("user_id")) {
            envelope(res, nlohmann::json::array({{{"user_id", req.get_param_value("user_id")}}}).dump());
            return;
        }
        envelope(res, "[]");
    });
    svr.Post("/api/v1/rules/check", [](const httplib::Request& req, httplib::Response& res) {
        envelope(res, nlohmann::json{{"valid", true}, {"request", nlohmann::json::parse(req.body)}}.dump());
    });
    svr.Get("/api/v1/realtime/channels", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[{\"name\":\"room\",\"subscribers\":2}]");
    });
    svr.Post("/api/v1/auth/users/api-keys", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"k1\"}", 201);
    });
    svr.Delete("/api/v1/auth/users/api-keys/k1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Post("/api/v1/auth/users/login", [](const httplib::Request&, httplib::Response& res) {
        auto exp = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() + 5;
        envelope(res, std::string("{\"token\":\"") + jwtWithExp(exp) + "\",\"user\":{\"id\":\"1\"}}");
    });
    svr.Post("/api/v1/auth/users/refresh", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"token\":\"fresh\",\"user\":{\"id\":\"1\"}}");
    });
    svr.Post("/api/v1/auth/users/logout", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Post("/api/v1/sys/admins/refresh", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"token\":\"admin-fresh\"}");
    });
    svr.Post("/api/v1/sys/admins/logout", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Post("/api/v1/sys/admins/setup", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"a1\"}");
    });
    svr.Get("/api/v1/sys/admins", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[{\"id\":\"a1\"}]");
    });
    svr.Post("/api/v1/sys/admins", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"a2\",\"email\":\"b@c.d\"}", 201);
    });
    svr.Get("/api/v1/sys/admins/a2", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"a2\",\"email\":\"updated@example.com\"}");
    });
    svr.Patch("/api/v1/sys/admins/a2", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"a2\",\"email\":\"updated@example.com\"}");
    });
    svr.Delete("/api/v1/sys/admins/a2", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/entities/docs", [](const httplib::Request& req, httplib::Response& res) {
        if (req.has_param("after")) {
            envelope(res, "{\"items\":[{\"id\":\"2\"}],\"items_count\":1,\"limit\":1,\"has_more\":false,\"cursor\":null}");
            return;
        }
        envelope(res, "{\"items\":[{\"id\":\"1\"}],\"items_count\":1,\"limit\":1,\"has_more\":true,\"cursor\":\"c1\"}");
    });
    auto batch = [](const httplib::Request& req, httplib::Response& res) {
        envelope(res, std::string("{\"ok\":true,\"method\":\"") + req.method + "\"}");
    };
    svr.Post("/api/v1/batch/entities/docs", batch);
    svr.Patch("/api/v1/batch/entities/docs", batch);
    svr.Delete("/api/v1/batch/entities/docs", batch);
    svr.Post("/api/v1/entities/docs", [](const httplib::Request& req, httplib::Response& res) {
        if (req.get_header_value("Content-Type").find("multipart/form-data") == std::string::npos) {
            res.status = 415;
            res.set_content("{\"status\":415,\"data\":{},\"error\":\"multipart\"}", "application/json");
            return;
        }
        envelope(res, "{\"id\":\"d1\",\"attachment\":\"a.bin\"}", 201);
    });
    svr.Patch("/api/v1/entities/docs/d1", [](const httplib::Request& req, httplib::Response& res) {
        if (req.get_header_value("Content-Type").find("multipart/form-data") == std::string::npos) {
            res.status = 415;
            res.set_content("{\"status\":415,\"data\":{},\"error\":\"multipart\"}", "application/json");
            return;
        }
        envelope(res, "{\"id\":\"d1\",\"attachment\":\"b.bin\"}");
    });
    svr.Get("/api/v1/files/docs/a.bin", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(std::string("\x00\x01p", 3), "application/octet-stream");
    });
    svr.Get("/api/v1/files/docs/missing", [](const httplib::Request&, httplib::Response& res) {
        res.status = 404;
        res.set_content("{\"status\":404,\"data\":{},\"error\":\"missing\"}", "application/json");
    });
    svr.Patch("/api/v1/files/docs/a.bin", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"ok\":true}");
    });
    svr.Get("/api/v1/files", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"files\":[]}");
    });
    svr.Post("/api/v1/files", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"name\":\"note.bin\"}", 201);
    });
    svr.Get("/api/v1/files/@scripts/note.bin", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("note", "application/octet-stream");
    });
    svr.Patch("/api/v1/files/@scripts/note.bin", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"ok\":true}");
    });
    svr.Delete("/api/v1/files/@scripts/note.bin", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/schemas", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[{\"name\":\"posts\"}]");
    });
    svr.Get("/api/v1/schemas/posts", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"name\":\"posts\"}");
    });
    svr.Patch("/api/v1/schemas/posts", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"name\":\"posts\",\"has_api\":true}");
    });
    svr.Delete("/api/v1/schemas/posts", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/metrics", [](const httplib::Request&, httplib::Response& res) {
        res.set_content("ok 1", "text/plain");
    });
    svr.Get("/api/v1/sys/backups", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
    });
    svr.Post("/api/v1/sys/backups", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"b1\"}");
    });
    svr.Get("/api/v1/sys/backups/b1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"b1\"}");
    });
    svr.Get("/api/v1/sys/logs", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
    });
    svr.Get("/api/v1/sys/update", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"available\":false}");
    });
    svr.Post("/api/v1/sys/update", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"applied\":true}");
    });
    svr.Get("/api/v1/sys/api-keys", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
    });
    svr.Post("/api/v1/sys/api-keys", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"k1\"}", 201);
    });
    svr.Delete("/api/v1/sys/api-keys/k1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/sys/oauth/providers", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
    });
    svr.Post("/api/v1/sys/oauth/providers", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"p1\"}", 201);
    });
    svr.Patch("/api/v1/sys/oauth/providers/p1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"id\":\"p1\"}");
    });
    svr.Delete("/api/v1/sys/oauth/providers/p1", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Post("/api/v1/sys/oauth/entity-config", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"ok\":true}");
    });
    svr.Delete("/api/v1/sys/oauth/entity-config", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.Get("/api/v1/sys/settings/config", [](const httplib::Request& req, httplib::Response& res) {
        auto auth = req.get_header_value("Authorization");
        if (auth.empty()) {
            res.status = 401;
            res.set_content("{\"status\":401,\"data\":{},\"error\":\"unauthorized\"}", "application/json");
            return;
        }
        if (auth == "Bearer user") {
            res.status = 403;
            res.set_content("{\"status\":403,\"data\":{},\"error\":\"forbidden\"}", "application/json");
            return;
        }
        envelope(res, "{\"orgName\":\"Old\",\"smtp\":{\"password\":\"********\"}}");
    });
    svr.Patch("/api/v1/sys/settings/config", [](const httplib::Request& req, httplib::Response& res) {
        if (req.body.find("locked") != std::string::npos) {
            res.status = 503;
            res.set_content("{\"status\":503,\"data\":{},\"error\":\"config mutations disabled\"}", "application/json");
            return;
        }
        envelope(res, "{\"orgName\":\"Acme\"}");
    });
    svr.Post("/api/v1/sys/settings/smtp/test", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"ok\":true}");
    });
    std::mutex sseMu;
    std::vector<nlohmann::json> posted;
    auto sseStep = std::make_shared<std::atomic<int>>(0);
    svr.Get("/api/v1/realtime", [sseStep](const httplib::Request&, httplib::Response& res) {
        res.set_chunked_content_provider("text/event-stream", [sseStep](size_t, httplib::DataSink& sink) {
            int step = sseStep->fetch_add(1);
            if (step == 0) {
                const char* connected = "event: connected\ndata: {\"client_id\":\"rt_sse_1\"}\n\n";
                sink.write(connected, std::char_traits<char>::length(connected));
                return true;
            }
            if (step == 1) {
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                const char* change = "event: change\ndata: {\"action\":\"insert\",\"entity\":\"posts\",\"topic\":\"posts\"}\n\n";
                sink.write(change, std::char_traits<char>::length(change));
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            sink.done();
            return false;
        });
    });
    svr.Post("/api/v1/realtime", [&](const httplib::Request& req, httplib::Response& res) {
        auto body = nlohmann::json::parse(req.body, nullptr, false);
        {
            std::lock_guard<std::mutex> lock(sseMu);
            posted.push_back(body);
        }
        envelope(res, body.dump());
    });
    svr.Post("/api/v1/realtime/channels", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"name\":\"room\"}");
    });
    svr.Post("/api/v1/realtime/channels/room", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{\"ok\":true}");
    });
    svr.Delete("/api/v1/realtime/channels/room", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "{}");
    });
    svr.WebSocket("/api/v1/realtime/ws", [](const httplib::Request&, httplib::ws::WebSocket& ws) {
        std::string msg;
        bool sent = false;
        while (ws.read(msg)) {
            if (!sent && msg.find("subscribe") != std::string::npos) {
                ws.send("{\"type\":\"connected\",\"client_id\":\"rt_ws_1\"}");
                ws.send("{\"type\":\"change\",\"action\":\"insert\",\"entity\":\"posts\",\"topic\":\"posts\"}");
                sent = true;
            }
        }
    });

    const int port = 18090;
    std::thread t([&] { svr.listen("127.0.0.1", port); });
    svr.wait_until_ready();

    mantisbase::sdk::Client client("http://127.0.0.1:18090");
    auto health = client.health();
    CHECK(health["status"] == "OK");
    auto soon = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() + 5;
    CHECK(mantisbase::sdk::tokenExpiresSoon(jwtWithExp(soon)));
    CHECK(!mantisbase::sdk::tokenExpiresSoon("not-a-jwt"));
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
    CHECK(client.get("posts", "p1")["id"] == "p1");
    CHECK(client.create("posts", {{"title", "t"}})["id"] == "p1");
    CHECK(client.update("posts", "p1", {{"title", "u"}})["title"] == "u");
    client.remove("posts", "p1");
    mantisbase::sdk::ListOptions postOpts;
    postOpts.limit = 10;
    CHECK(client.list("posts", postOpts)["items_count"] == 0);

    CHECK(client.authMethods("users")["password"] == true);
    CHECK(client.verify()["id"] == "1");
    CHECK(client.requestOtp("users", "a@b.c")["sent"] == true);
    CHECK(client.loginOtp("users", "a@b.c", "123456")["token"] == "otp-tok");
    CHECK(client.token() == "otp-tok");
    CHECK(client.requestVerification("users", "a@b.c")["sent"] == true);
    CHECK(client.confirmVerification("users", "tok")["verified"] == true);
    CHECK(client.confirmVerificationGet("users", "tok").find("ok") != std::string::npos);
    CHECK(client.requestPasswordReset("users", "a@b.c")["sent"] == true);
    CHECK(client.confirmPasswordReset("users", "tok", "new-pw")["reset"] == true);
    CHECK(client.passwordResetUrl("users", "tok").find("token=tok") != std::string::npos);
    CHECK(client.oauthAuthorizeUrl("users", "google", "https://app.example/cb").find("redirect_uri=") != std::string::npos);
    CHECK(client.oauthProviders("users").is_array());
    CHECK(client.oauthAccounts("users").is_array());
    CHECK(client.oauthLink("users", "google")["url"] == "https://example");
    client.oauthUnlink("users", "google");
    CHECK(client.listEntityApiKeys("users").empty());
    CHECK(client.listEntityApiKeys("users", "u 1&x")[0]["user_id"] == "u 1&x");
    CHECK(client.createEntityApiKey("users", {{"name", "ci"}})["id"] == "k1");
    client.deleteEntityApiKey("users", "k1");

    client.login("users", "a@b.c", "pw");
    page = client.list("posts", "limit=10");
    CHECK(page["items_count"] == 0);
    CHECK(client.token() == "fresh");
    client.logout("users");
    CHECK(client.token().empty());

    client.setToken("admin");
    CHECK(client.refreshAdmin()["token"] == "admin-fresh");
    CHECK(client.setupAdmin({{"email", "a@b.c"}, {"password", "pw"}})["id"] == "a1");
    auto created = client.createAdmin({{"email", "b@c.d"}, {"password", "pw"}});
    CHECK(created["id"] == "a2");
    CHECK(client.listAdmins().is_array());
    CHECK(client.getAdmin("a2")["email"] == "updated@example.com");
    CHECK(client.updateAdmin("a2", {{"email", "updated@example.com"}})["email"] == "updated@example.com");
    client.deleteAdmin("a2");
    client.logoutAdmin();
    CHECK(client.token().empty());

    client.setToken("tok");
    mantisbase::sdk::ListOptions opts;
    opts.limit = 1;
    opts.filter = {{"status", "published"}};
    auto items = client.getFullList("docs", opts);
    CHECK(items.size() == 2);
    CHECK(client.batchCreate("docs", nlohmann::json::array({{{"title", "a"}}}))["method"] == "POST");
    CHECK(client.batchUpdate("docs", nlohmann::json::array({{{"id", "1"}, {"title", "u"}}}))["method"] == "PATCH");
    CHECK(client.batchDelete("docs", nlohmann::json::array({"1"}))["method"] == "DELETE");
    auto createdDoc = client.createMultipart("docs", {{"title", "Spec"}}, {{"attachment", {"note.txt", "hello-file", "text/plain"}}});
    CHECK(createdDoc["attachment"] == "a.bin");
    CHECK(client.updateMultipart("docs", "d1", {{"title", "Spec2"}}, {{"attachment", {"note.txt", "x", "text/plain"}}})["attachment"] == "b.bin");
    CHECK(client.fileUrl("docs", "a.bin").find("/api/v1/files/docs/a.bin") != std::string::npos);
    auto fileBody = client.getFile("docs", "a.bin");
    CHECK(fileBody.size() == 3 && fileBody[0] == '\0');
    CHECK(client.patchFileRules("docs", "a.bin", {{"get", {{"mode", "auth"}}}})["ok"] == true);
    CHECK(client.listCustomFiles()["files"].is_array());
    CHECK(client.uploadCustomFile("note.bin", "note")["name"] == "note.bin");
    CHECK(client.getCustomFile("note.bin") == "note");
    CHECK(client.patchCustomFile("note.bin", {{"get", {{"mode", "public"}}}})["ok"] == true);
    client.deleteCustomFile("note.bin");
    bool fileMissing = false;
    try {
        client.getFile("docs", "missing");
    } catch (const mantisbase::sdk::ClientError& e) {
        fileMissing = e.status() == 404;
    }
    CHECK(fileMissing);

    CHECK(client.createSchema({{"name", "posts"}})["name"] == "posts");
    CHECK(client.listSchemas().is_array());
    CHECK(client.getSchema("posts")["name"] == "posts");
    CHECK(client.updateSchema("posts", {{"has_api", true}})["has_api"] == true);
    client.deleteSchema("posts");
    auto plainRule = client.checkRule("@auth.id != null");
    CHECK(plainRule["valid"] == true);
    CHECK(plainRule["request"]["expr"] == "@auth.id != null");
    CHECK(plainRule["request"]["record"] == false);
    CHECK(plainRule["request"]["fields"].is_array() && plainRule["request"]["fields"].empty());
    auto ruleFields = nlohmann::json::array({{{"name", "owner"}, {"type", "string"}}});
    auto recordRule = client.checkRule("@record.owner == @auth.id", true, ruleFields, ruleFields);
    CHECK(recordRule["request"]["record"] == true);
    CHECK(recordRule["request"]["fields"][0]["name"] == "owner");
    CHECK(recordRule["request"]["userFields"][0]["type"] == "string");
    CHECK(client.metrics() == "ok 1");
    CHECK(client.listBackups().is_array());
    CHECK(client.createBackup()["id"] == "b1");
    CHECK(client.getBackup("b1")["id"] == "b1");
    CHECK(client.logs("limit=10").is_array());
    CHECK(client.checkUpdate()["available"] == false);
    CHECK(client.applyUpdate()["applied"] == true);
    CHECK(client.listApiKeys().is_array());
    CHECK(client.createApiKey({{"name", "k"}})["id"] == "k1");
    client.deleteApiKey("k1");
    CHECK(client.listOAuthProviders().is_array());
    CHECK(client.createOAuthProvider({{"name", "google"}})["id"] == "p1");
    CHECK(client.patchOAuthProvider("p1", {{"name", "google"}})["id"] == "p1");
    client.deleteOAuthProvider("p1");
    CHECK(client.enableEntityOAuth({{"entity", "users"}})["ok"] == true);
    client.disableEntityOAuth({{"entity", "users"}});

    client.setToken("");
    bool settings401 = false;
    try {
        client.getSettings();
    } catch (const mantisbase::sdk::ClientError& e) {
        settings401 = e.status() == 401;
    }
    CHECK(settings401);
    client.setToken("user");
    bool settings403 = false;
    try {
        client.getSettings();
    } catch (const mantisbase::sdk::ClientError& e) {
        settings403 = e.status() == 403;
    }
    CHECK(settings403);
    client.setToken("tok");
    CHECK(client.getSettings()["orgName"] == "Old");
    CHECK(client.getSettings()["smtp"]["password"] == "********");
    CHECK(client.getSetting("orgName") == "Old");
    CHECK(client.setSetting("orgName", "Acme")["orgName"] == "Acme");
    CHECK(client.updateSettings({{"orgName", "Acme"}})["orgName"] == "Acme");
    CHECK(client.smtpTest("you@example.com")["ok"] == true);
    bool settings503 = false;
    try {
        client.updateSettings({{"locked", true}});
    } catch (const mantisbase::sdk::ClientError& e) {
        settings503 = e.status() == 503;
    }
    CHECK(settings503);

    std::mutex evMu;
    std::vector<nlohmann::json> events;
    client.subscribe("posts", [&](const std::string&, const nlohmann::json& data) {
        std::lock_guard<std::mutex> lock(evMu);
        events.push_back(data);
    });
    bool gotConnected = false;
    bool gotInsert = false;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline && !(gotConnected && gotInsert)) {
        {
            std::lock_guard<std::mutex> lock(evMu);
            for (const auto& ev : events) {
                if (ev.is_object() && ev.value("client_id", "") == "rt_sse_1") gotConnected = true;
                if (ev.is_object() && ev.value("action", "") == "insert") gotInsert = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(gotConnected);
    CHECK(gotInsert);
    {
        std::lock_guard<std::mutex> lock(sseMu);
        CHECK(!posted.empty());
    }
    CHECK(client.listChannels()[0]["subscribers"] == 2);
    CHECK(client.createChannel({{"name", "room"}})["name"] == "room");
    CHECK(client.publishChannel("room", {{"text", "hi"}})["ok"] == true);
    client.deleteChannel("room");
    client.unsubscribe("posts");
    client.closeRealtime();

    std::mutex wsMu;
    std::vector<nlohmann::json> wsEvents;
    client.subscribeWs("posts", [&](const nlohmann::json& data) {
        std::lock_guard<std::mutex> lock(wsMu);
        wsEvents.push_back(data);
    });
    bool wsConnected = false;
    bool wsInsert = false;
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline && !(wsConnected && wsInsert)) {
        {
            std::lock_guard<std::mutex> lock(wsMu);
            for (const auto& ev : wsEvents) {
                if (ev.is_object() && ev.value("client_id", "") == "rt_ws_1") wsConnected = true;
                if (ev.is_object() && ev.value("action", "") == "insert") wsInsert = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(wsConnected);
    CHECK(wsInsert);
    client.wsAuth("tok");
    client.wsCreateChannel({{"name", "room"}});
    client.wsPublish("room", {{"text", "hi"}});
    client.wsDeleteChannel("room");
    client.unsubscribeWs("posts");
    client.closeRealtime();

    svr.stop();
    t.join();

    httplib::Server fail;
    auto deny = [](const httplib::Request&, httplib::Response& res) {
        res.status = 401;
        res.set_content("{\"status\":401,\"data\":{},\"error\":\"unauthorized\"}", "application/json");
    };
    fail.Get(R"(/.*)", deny);
    fail.Post(R"(/.*)", deny);
    fail.Patch(R"(/.*)", deny);
    fail.Delete(R"(/.*)", deny);
    const int failPort = 18091;
    std::thread ft([&] { fail.listen("127.0.0.1", failPort); });
    fail.wait_until_ready();
    mantisbase::sdk::Client denied("http://127.0.0.1:18091");
    denied.setToken("tok");
    auto expect401 = [&](auto fn) {
        bool hit = false;
        try {
            fn();
        } catch (const mantisbase::sdk::ClientError& e) {
            hit = e.status() == 401;
        }
        CHECK(hit);
        return hit ? 0 : 1;
    };
    CHECK(expect401([&] { denied.health(); }) == 0);
    CHECK(expect401([&] { denied.loginAdmin("a", "b"); }) == 0);
    CHECK(expect401([&] { denied.login("users", "a", "b"); }) == 0);
    CHECK(expect401([&] { denied.list("posts", "limit=1"); }) == 0);
    CHECK(expect401([&] { denied.get("posts", "1"); }) == 0);
    CHECK(expect401([&] { denied.create("posts", {{"title", "t"}}); }) == 0);
    CHECK(expect401([&] { denied.update("posts", "1", {{"title", "u"}}); }) == 0);
    CHECK(expect401([&] { denied.remove("posts", "1"); }) == 0);
    CHECK(expect401([&] { denied.getFullList("posts"); }) == 0);
    CHECK(expect401([&] { denied.batchCreate("posts", nlohmann::json::array()); }) == 0);
    CHECK(expect401([&] { denied.batchUpdate("posts", nlohmann::json::array()); }) == 0);
    CHECK(expect401([&] { denied.batchDelete("posts", nlohmann::json::array()); }) == 0);
    CHECK(expect401([&] { denied.createMultipart("docs", {{"title", "t"}}, {{"a", {"a.bin", "x", "text/plain"}}}); }) == 0);
    CHECK(expect401([&] { denied.updateMultipart("docs", "1", {{"title", "t"}}, {{"a", {"a.bin", "x", "text/plain"}}}); }) == 0);
    CHECK(expect401([&] { denied.getFile("docs", "a.bin"); }) == 0);
    CHECK(expect401([&] { denied.patchFileRules("docs", "a.bin", {}); }) == 0);
    CHECK(expect401([&] { denied.listCustomFiles(); }) == 0);
    CHECK(expect401([&] { denied.uploadCustomFile("n.bin", "x"); }) == 0);
    CHECK(expect401([&] { denied.getCustomFile("n.bin"); }) == 0);
    CHECK(expect401([&] { denied.patchCustomFile("n.bin", {}); }) == 0);
    CHECK(expect401([&] { denied.deleteCustomFile("n.bin"); }) == 0);
    CHECK(expect401([&] { denied.createSchema({{"name", "posts"}}); }) == 0);
    CHECK(expect401([&] { denied.listSchemas(); }) == 0);
    CHECK(expect401([&] { denied.getSchema("posts"); }) == 0);
    CHECK(expect401([&] { denied.updateSchema("posts", {}); }) == 0);
    CHECK(expect401([&] { denied.deleteSchema("posts"); }) == 0);
    CHECK(expect401([&] { denied.checkRule("@auth.id != null"); }) == 0);
    CHECK(expect401([&] { denied.listChannels(); }) == 0);
    CHECK(expect401([&] { denied.metrics(); }) == 0);
    CHECK(expect401([&] { denied.listBackups(); }) == 0);
    CHECK(expect401([&] { denied.createBackup(); }) == 0);
    CHECK(expect401([&] { denied.getBackup("b1"); }) == 0);
    CHECK(expect401([&] { denied.logs(); }) == 0);
    CHECK(expect401([&] { denied.checkUpdate(); }) == 0);
    CHECK(expect401([&] { denied.applyUpdate(); }) == 0);
    CHECK(expect401([&] { denied.listApiKeys(); }) == 0);
    CHECK(expect401([&] { denied.createApiKey({{"name", "k"}}); }) == 0);
    CHECK(expect401([&] { denied.deleteApiKey("k1"); }) == 0);
    CHECK(expect401([&] { denied.listOAuthProviders(); }) == 0);
    CHECK(expect401([&] { denied.createOAuthProvider({{"name", "google"}}); }) == 0);
    CHECK(expect401([&] { denied.patchOAuthProvider("p1", {{"name", "google"}}); }) == 0);
    CHECK(expect401([&] { denied.deleteOAuthProvider("p1"); }) == 0);
    CHECK(expect401([&] { denied.enableEntityOAuth({{"entity", "users"}}); }) == 0);
    CHECK(expect401([&] { denied.disableEntityOAuth({{"entity", "users"}}); }) == 0);
    CHECK(expect401([&] { denied.getSettings(); }) == 0);
    CHECK(expect401([&] { denied.updateSettings({{"orgName", "x"}}); }) == 0);
    CHECK(expect401([&] { denied.getSetting("orgName"); }) == 0);
    CHECK(expect401([&] { denied.setSetting("orgName", "x"); }) == 0);
    CHECK(expect401([&] { denied.smtpTest("you@example.com"); }) == 0);
    CHECK(expect401([&] { denied.verify(); }) == 0);
    CHECK(expect401([&] { denied.authMethods("users"); }) == 0);
    CHECK(expect401([&] { denied.requestOtp("users", "a@b.c"); }) == 0);
    CHECK(expect401([&] { denied.loginOtp("users", "a@b.c", "000000"); }) == 0);
    CHECK(expect401([&] { denied.requestVerification("users", "a@b.c"); }) == 0);
    CHECK(expect401([&] { denied.confirmVerification("users", "tok"); }) == 0);
    CHECK(expect401([&] { denied.confirmVerificationGet("users", "tok"); }) == 0);
    CHECK(expect401([&] { denied.requestPasswordReset("users", "a@b.c"); }) == 0);
    CHECK(expect401([&] { denied.confirmPasswordReset("users", "tok", "pw"); }) == 0);
    CHECK(expect401([&] { denied.oauthProviders("users"); }) == 0);
    CHECK(expect401([&] { denied.oauthAccounts("users"); }) == 0);
    CHECK(expect401([&] { denied.oauthLink("users", "google"); }) == 0);
    CHECK(expect401([&] { denied.oauthUnlink("users", "google"); }) == 0);
    CHECK(expect401([&] { denied.refresh("users"); }) == 0);
    CHECK(expect401([&] { denied.logout("users"); }) == 0);
    CHECK(expect401([&] { denied.listEntityApiKeys("users"); }) == 0);
    CHECK(expect401([&] { denied.createEntityApiKey("users", {{"name", "k"}}); }) == 0);
    CHECK(expect401([&] { denied.deleteEntityApiKey("users", "k1"); }) == 0);
    CHECK(expect401([&] { denied.refreshAdmin(); }) == 0);
    CHECK(expect401([&] { denied.logoutAdmin(); }) == 0);
    CHECK(expect401([&] { denied.setupAdmin({{"email", "a@b.c"}}); }) == 0);
    CHECK(expect401([&] { denied.listAdmins(); }) == 0);
    CHECK(expect401([&] { denied.getAdmin("1"); }) == 0);
    CHECK(expect401([&] { denied.createAdmin({{"email", "b@c.d"}}); }) == 0);
    CHECK(expect401([&] { denied.updateAdmin("1", {{"email", "c@d.e"}}); }) == 0);
    CHECK(expect401([&] { denied.deleteAdmin("1"); }) == 0);
    CHECK(expect401([&] { denied.createChannel({{"name", "room"}}); }) == 0);
    CHECK(expect401([&] { denied.publishChannel("room", {{"text", "hi"}}); }) == 0);
    CHECK(expect401([&] { denied.deleteChannel("room"); }) == 0);
    CHECK(expect401([&] { denied.send("GET", "/api/v1/custom/health", nullptr, true); }) == 0);
    bool wsFail = false;
    try {
        denied.subscribeWs("posts", [](const nlohmann::json&) {});
    } catch (const mantisbase::sdk::ClientError&) {
        wsFail = true;
    }
    CHECK(wsFail);
    fail.stop();
    ft.join();
    std::cout << "unit tests passed\n";
    return 0;
}
