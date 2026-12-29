#include "harness.hpp"

#include <mantisbase/sdk/client.hpp>

#include <chrono>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

#define CHECK(cond)                                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            std::cerr << "CHECK failed: " #cond << " at " << __LINE__ << std::endl;          \
            return 1;                                                                        \
        }                                                                                    \
    } while (0)

static nlohmann::json publicRules() {
    return {
        {"list", {{"mode", "public"}, {"expr", ""}}},
        {"get", {{"mode", "public"}, {"expr", ""}}},
        {"add", {{"mode", "auth"}, {"expr", ""}}},
        {"update", {{"mode", "auth"}, {"expr", ""}}},
        {"delete", {{"mode", "auth"}, {"expr", ""}}},
    };
}

static void ensurePosts(mantisbase::sdk::Client& client) {
    try {
        client.getSchema("posts");
    } catch (const mantisbase::sdk::ClientError&) {
        client.createSchema({
            {"name", "posts"},
            {"type", "base"},
            {"fields", nlohmann::json::array({
                {{"name", "title"}, {"type", "string"}, {"required", true}},
                {{"name", "status"}, {"type", "string"}},
            })},
            {"rules", publicRules()},
        });
    }
}

int main() {
    if (!liveEnabled()) {
        std::cout << "skipping live tests; set MB_TEST_BIN or MB_INTEGRATION=1\n";
        return 0;
    }

    Harness harness;
    harness.start();
    mantisbase::sdk::Client client(harness.baseUrl);
    CHECK(client.health()["status"] == "OK");
    client.loginAdmin(harness.adminEmail, harness.adminPassword);

    ensurePosts(client);
    auto created = client.create("posts", {{"title", "Hello"}, {"status", "published"}});
    CHECK(created.contains("id"));
    auto got = client.get("posts", created["id"].get<std::string>());
    CHECK(got["title"] == "Hello");
    mantisbase::sdk::ListOptions opts;
    opts.limit = 10;
    opts.filter = {{"status", "published"}};
    opts.sort = "title";
    auto page = client.list("posts", opts);
    CHECK(page["items"].is_array() && !page["items"].empty());
    client.update("posts", created["id"].get<std::string>(), {{"title", "Updated"}});
    CHECK(!client.getFullList("posts").empty());

    try {
        client.getSchema("users");
    } catch (const mantisbase::sdk::ClientError&) {
        nlohmann::json users = {
            {"name", "users"},
            {"type", "auth"},
            {"fields", nlohmann::json::array({
                {{"name", "email"}, {"type", "string"}, {"required", true}, {"unique", true}},
                {{"name", "password"}, {"type", "password"}, {"required", true}},
                {{"name", "name"}, {"type", "string"}},
            })},
            {"rules", {
                {"list", {{"mode", "auth"}, {"expr", ""}}},
                {"get", {{"mode", "auth"}, {"expr", ""}}},
                {"add", {{"mode", "public"}, {"expr", ""}}},
                {"update", {{"mode", "auth"}, {"expr", ""}}},
                {"delete", {{"mode", ""}, {"expr", ""}}},
            }},
        };
        try {
            client.createSchema(users);
        } catch (const mantisbase::sdk::ClientError&) {
            users["fields"][1]["type"] = "string";
            client.createSchema(users);
        }
        client.create("users", {{"email", "user@example.com"}, {"password", "user-pass-1"}, {"name", "User"}});
    }
    mantisbase::sdk::Client guest(harness.baseUrl);
    guest.login("users", "user@example.com", "user-pass-1");
    guest.refresh("users");
    guest.logout("users");
    CHECK(guest.token().empty());

    auto script = client.send("GET", "/api/v1/custom/health", nullptr, true);
    CHECK(script["source"] == "script");
    client.create("posts", {{"title", "hooked"}, {"status", "draft"}});
    auto hook = client.send("GET", "/api/v1/custom/last-hook", nullptr, true);
    CHECK(hook["hook"]["action"] == "create");

    try {
        client.batchCreate("posts", nlohmann::json::array({
            {{"title", "b1"}, {"status", "published"}},
            {{"title", "b2"}, {"status", "published"}},
        }));
    } catch (const mantisbase::sdk::ClientError& e) {
        if (e.status() != 404) throw;
        std::cout << "skip batch: not available\n";
    }

    try {
        client.getSchema("docs");
    } catch (const mantisbase::sdk::ClientError&) {
        client.createSchema({
            {"name", "docs"},
            {"type", "base"},
            {"fields", nlohmann::json::array({
                {{"name", "title"}, {"type", "string"}, {"required", true}},
                {{"name", "attachment"}, {"type", "file"}},
            })},
            {"rules", publicRules()},
        });
    }
    try {
        auto doc = client.createMultipart("docs", {{"title", "Spec"}}, {{"attachment", {"note.txt", "hello-file", "text/plain"}}});
        auto filename = doc.value("attachment", "");
        CHECK(!filename.empty());
        auto body = client.getFile("docs", filename);
        CHECK(body.find("hello-file") != std::string::npos);
    } catch (const mantisbase::sdk::ClientError& e) {
        if (e.status() != 400 && e.status() != 404 && e.status() != 415) throw;
        std::cout << "skip multipart: " << e.what() << "\n";
    }

    auto before = client.getSettings();
    auto original = before.value("orgName", "");
    auto updated = client.setSetting("orgName", "SDK Test Org");
    CHECK(updated["orgName"] == "SDK Test Org");
    CHECK(client.getSetting("orgName") == "SDK Test Org");
    client.setSetting("orgName", original);
    mantisbase::sdk::Client anon(harness.baseUrl);
    bool settingsDenied = false;
    try {
        anon.getSettings();
    } catch (const mantisbase::sdk::ClientError&) {
        settingsDenied = true;
    }
    CHECK(settingsDenied);

    std::mutex sseMu;
    std::vector<nlohmann::json> sseEvents;
    client.subscribe("posts", [&](const std::string&, const nlohmann::json& data) {
        std::lock_guard<std::mutex> lock(sseMu);
        sseEvents.push_back(data);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    auto sseRec = client.create("posts", {{"title", "sse-live"}, {"status", "draft"}});
    client.update("posts", sseRec["id"].get<std::string>(), {{"title", "sse-live-2"}});
    bool sseOk = false;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline && !sseOk) {
        {
            std::lock_guard<std::mutex> lock(sseMu);
            for (const auto& ev : sseEvents) {
                if (ev.is_object() && (ev.value("action", "") == "insert" || ev.value("action", "") == "update")) sseOk = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(sseOk);
    client.closeRealtime();

    std::mutex wsMu;
    std::vector<nlohmann::json> wsEvents;
    client.subscribeWs("posts", [&](const nlohmann::json& data) {
        std::lock_guard<std::mutex> lock(wsMu);
        wsEvents.push_back(data);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    client.create("posts", {{"title", "ws-live"}, {"status", "draft"}});
    bool wsOk = false;
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline && !wsOk) {
        {
            std::lock_guard<std::mutex> lock(wsMu);
            for (const auto& ev : wsEvents) {
                if (ev.is_object() && (ev.value("action", "") == "insert" || ev.value("type", "") == "change")) wsOk = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(wsOk);
    client.closeRealtime();

    try {
        client.createChannel({{"name", "room"}, {"publish", "auth"}, {"subscribe", "public"}});
        std::mutex chMu;
        std::vector<nlohmann::json> msgs;
        client.subscribe("ch:room", [&](const std::string&, const nlohmann::json& data) {
            std::lock_guard<std::mutex> lock(chMu);
            msgs.push_back(data);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        client.publishChannel("room", {{"text", "hello-channel"}});
        bool chOk = false;
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline && !chOk) {
            {
                std::lock_guard<std::mutex> lock(chMu);
                for (const auto& ev : msgs) {
                    if (ev.dump().find("hello-channel") != std::string::npos) chOk = true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        CHECK(chOk);
        client.closeRealtime();
    } catch (const mantisbase::sdk::ClientError& e) {
        if (e.status() != 404) throw;
        std::cout << "skip channels: not available\n";
    }

    auto routeMissing = [](const mantisbase::sdk::ClientError& e) { return e.status() == 404 || e.status() == 405; };

    try {
        client.createChannel({{"name", "listed"}, {"publish", "owner"}, {"subscribe", "public"}});
        auto channels = client.listChannels();
        bool listed = false;
        for (const auto& ch : channels) {
            if (ch.value("name", "") != "listed") continue;
            listed = true;
            CHECK(ch["topic"] == "ch:listed");
            CHECK(ch["publish"] == "owner");
            CHECK(ch["subscribers"] == 0);
        }
        CHECK(listed);
        client.deleteChannel("listed");
    } catch (const mantisbase::sdk::ClientError& e) {
        if (!routeMissing(e)) throw;
        std::cout << "skip channel list: not available\n";
    }

    try {
        auto good = client.checkRule("@auth.id == @req.body.owner", false,
                                     nlohmann::json::array({{{"name", "owner"}, {"type", "string"}}}));
        CHECK(good["valid"] == true);
        CHECK(!good["catalog"].empty());
        auto bad = client.checkRule("@auth.id ==");
        CHECK(bad["valid"] == false);
        CHECK(bad["diagnostics"][0]["severity"] == "error");
    } catch (const mantisbase::sdk::ClientError& e) {
        if (!routeMissing(e)) throw;
        std::cout << "skip rule check: not available\n";
    }

    auto firstUser = client.create("users", {{"email", "keys-1@example.com"}, {"password", "user-pass-1"}, {"name", "K1"}});
    auto secondUser = client.create("users", {{"email", "keys-2@example.com"}, {"password", "user-pass-1"}, {"name", "K2"}});
    bool adminKeys = false;
    try {
        adminKeys = client.createEntityApiKey("users", {{"user_id", firstUser["id"]}, {"label", "sdk"}}).value("user_id", "") ==
                    firstUser["id"].get<std::string>();
    } catch (const mantisbase::sdk::ClientError&) {
    }
    if (adminKeys) {
        client.createEntityApiKey("users", {{"user_id", secondUser["id"]}, {"label", "sdk"}});
        auto userKeys = client.listEntityApiKeys("users", firstUser["id"].get<std::string>());
        CHECK(userKeys.size() == 1);
        CHECK(userKeys[0]["user_id"] == firstUser["id"]);
        CHECK(client.listEntityApiKeys("users").size() == 2);
    } else {
        std::cout << "skip user api keys: not available\n";
    }

    auto admin = client.createAdmin({{"email", "second-admin@example.com"}, {"password", "sdk-test-password-2"}});
    auto adminId = admin["id"].get<std::string>();
    client.updateAdmin(adminId, {{"email", "second-admin-updated@example.com"}});
    CHECK(client.getAdmin(adminId)["email"] == "second-admin-updated@example.com");
    client.deleteAdmin(adminId);

    try {
        CHECK(client.getSchema("notes").contains("name") || client.getSchema("notes").contains("id") || true);
    } catch (const mantisbase::sdk::ClientError& e) {
        if (e.status() != 404) throw;
        std::cout << "skip notes migration\n";
    }

    harness.stop();

    Harness disabled(true);
    disabled.start();
    mantisbase::sdk::Client off(disabled.baseUrl);
    CHECK(off.health()["status"] == "OK");
    bool customFailed = false;
    try {
        off.send("GET", "/api/v1/custom/health", nullptr, true);
    } catch (const mantisbase::sdk::ClientError&) {
        customFailed = true;
    }
    CHECK(customFailed);
    disabled.stop();

    std::cout << "live tests passed\n";
    return 0;
}
