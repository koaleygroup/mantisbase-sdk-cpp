#include <mantisbase/sdk/client.hpp>

#include <httplib.h>

namespace mantisbase::sdk {
namespace {

struct ParsedUrl {
    std::string schemeHost;
    std::string pathPrefix;
};

ParsedUrl parseBase(const std::string& base) {
    ParsedUrl p;
    auto pos = base.find("://");
    if (pos == std::string::npos) {
        p.schemeHost = "http://" + base;
        return p;
    }
    auto slash = base.find('/', pos + 3);
    if (slash == std::string::npos) {
        p.schemeHost = base;
    } else {
        p.schemeHost = base.substr(0, slash);
        p.pathPrefix = base.substr(slash);
    }
    return p;
}

}  // namespace

Client::Client(std::string baseUrl) : baseUrl_(std::move(baseUrl)) {
    while (!baseUrl_.empty() && baseUrl_.back() == '/') baseUrl_.pop_back();
}

void Client::setToken(std::string token) { token_ = std::move(token); }

std::string Client::apiPath(const std::string& path) const {
    if (path.rfind("/api/v1", 0) == 0) return path;
    if (!path.empty() && path.front() == '/') return "/api/v1" + path;
    return "/api/v1/" + path;
}

nlohmann::json Client::send(const std::string& method, const std::string& path, const nlohmann::json& body, bool raw) {
    auto parsed = parseBase(baseUrl_);
    httplib::Client cli(parsed.schemeHost);
    cli.set_connection_timeout(10, 0);
    cli.set_read_timeout(30, 0);
    httplib::Headers headers;
    if (!token_.empty()) headers.emplace("Authorization", "Bearer " + token_);
    std::string payload;
    if (!body.is_null()) {
        payload = body.dump();
        headers.emplace("Content-Type", "application/json");
    }
    const auto full = parsed.pathPrefix + apiPath(path);
    httplib::Result res;
    if (method == "GET") res = cli.Get(full, headers);
    else if (method == "POST") res = cli.Post(full, headers, payload, "application/json");
    else if (method == "PATCH") res = cli.Patch(full, headers, payload, "application/json");
    else if (method == "DELETE") res = cli.Delete(full, headers, payload, "application/json");
    else throw ClientError("unsupported method " + method);

    if (!res) throw ClientError("connection failed", 0, baseUrl_ + full);
    nlohmann::json parsedBody = nullptr;
    if (!res->body.empty()) {
        parsedBody = nlohmann::json::parse(res->body, nullptr, false);
        if (parsedBody.is_discarded()) parsedBody = res->body;
    }
    if (res->status < 200 || res->status >= 300) {
        std::string msg = "status " + std::to_string(res->status);
        if (parsedBody.is_object() && parsedBody.contains("error") && parsedBody["error"].is_string()) {
            msg = parsedBody["error"].get<std::string>();
        }
        throw ClientError(msg, res->status, baseUrl_ + full, parsedBody);
    }
    if (raw) return parsedBody;
    if (parsedBody.is_object() && parsedBody.contains("data") && parsedBody.contains("status")) {
        return parsedBody["data"];
    }
    return parsedBody;
}

nlohmann::json Client::health() { return send("GET", "/health", nullptr, true); }

nlohmann::json Client::loginAdmin(const std::string& identity, const std::string& password) {
    auto data = send("POST", "/sys/admins/login", {{"identity", identity}, {"password", password}});
    if (data.contains("token")) token_ = data["token"].get<std::string>();
    return data;
}

nlohmann::json Client::login(const std::string& entity, const std::string& identity, const std::string& password) {
    auto data = send("POST", "/auth/" + entity + "/login", {{"identity", identity}, {"password", password}});
    if (data.contains("token")) token_ = data["token"].get<std::string>();
    return data;
}

nlohmann::json Client::list(const std::string& entity, const std::string& query) {
    auto path = "/entities/" + entity;
    if (!query.empty()) path += "?" + query;
    return send("GET", path);
}

nlohmann::json Client::get(const std::string& entity, const std::string& id) {
    return send("GET", "/entities/" + entity + "/" + id);
}

nlohmann::json Client::create(const std::string& entity, const nlohmann::json& body) {
    return send("POST", "/entities/" + entity, body);
}

nlohmann::json Client::update(const std::string& entity, const std::string& id, const nlohmann::json& body) {
    return send("PATCH", "/entities/" + entity + "/" + id, body);
}

nlohmann::json Client::remove(const std::string& entity, const std::string& id) {
    return send("DELETE", "/entities/" + entity + "/" + id);
}

nlohmann::json Client::createSchema(const nlohmann::json& body) {
    return send("POST", "/schemas", body);
}

}  // namespace mantisbase::sdk
