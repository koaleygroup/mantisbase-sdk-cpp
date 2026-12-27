#include <mantisbase/sdk/client.hpp>

#include <httplib.h>
#include <chrono>
#include <iostream>
#include <sstream>
#include <thread>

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
    svr.Get("/api/v1/entities/posts/missing", [](const httplib::Request&, httplib::Response& res) {
        res.status = 404;
        res.set_content("{\"status\":404,\"data\":{},\"error\":\"missing\"}", "application/json");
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
    svr.Get("/api/v1/auth/users/api-keys", [](const httplib::Request&, httplib::Response& res) {
        envelope(res, "[]");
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
    CHECK(client.listEntityApiKeys("users").is_array());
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

    svr.stop();
    t.join();
    std::cout << "unit tests passed\n";
    return 0;
}
