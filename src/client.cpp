#include <mantisbase/sdk/client.hpp>

#include <httplib.h>

#include <chrono>
#include <cctype>
#include <sstream>
#include <vector>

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

std::string urlEncode(const std::string& value) {
    std::ostringstream out;
    out << std::hex;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << c;
        } else {
            out << '%' << std::uppercase << (c < 16 ? "0" : "") << static_cast<int>(c) << std::nouppercase;
        }
    }
    return out.str();
}

int b64Value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

std::string b64Decode(std::string input) {
    for (char& c : input) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    while (input.size() % 4 != 0) input.push_back('=');
    std::string out;
    for (size_t i = 0; i + 3 < input.size(); i += 4) {
        int a = b64Value(input[i]);
        int b = b64Value(input[i + 1]);
        int c = input[i + 2] == '=' ? -2 : b64Value(input[i + 2]);
        int d = input[i + 3] == '=' ? -2 : b64Value(input[i + 3]);
        if (a < 0 || b < 0) return {};
        out.push_back(static_cast<char>((a << 2) | (b >> 4)));
        if (c >= 0) out.push_back(static_cast<char>(((b & 15) << 4) | (c >> 2)));
        if (d >= 0 && c >= 0) out.push_back(static_cast<char>(((c & 3) << 6) | d));
    }
    return out;
}

}  // namespace

bool tokenExpiresSoon(const std::string& token, int skewSec) {
    auto p1 = token.find('.');
    auto p2 = token.find('.', p1 == std::string::npos ? 0 : p1 + 1);
    if (p1 == std::string::npos || p2 == std::string::npos) return false;
    auto payload = b64Decode(token.substr(p1 + 1, p2 - p1 - 1));
    auto claims = nlohmann::json::parse(payload, nullptr, false);
    if (!claims.is_object() || !claims.contains("exp") || !claims["exp"].is_number()) return false;
    auto exp = claims["exp"].get<double>();
    auto now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    return exp - now < static_cast<double>(skewSec);
}

Client::Client(std::string baseUrl) : baseUrl_(std::move(baseUrl)) {
    while (!baseUrl_.empty() && baseUrl_.back() == '/') baseUrl_.pop_back();
}

void Client::setToken(std::string token) { token_ = std::move(token); }

std::string Client::apiPath(const std::string& path) const {
    if (path.rfind("/api/v1", 0) == 0) return path;
    if (!path.empty() && path.front() == '/') return "/api/v1" + path;
    return "/api/v1/" + path;
}

void Client::rememberAuth(const std::string& kind, const std::string& entity) {
    refreshPath_ = kind == "admin" ? "/sys/admins/refresh" : "/auth/" + entity + "/refresh";
}

void Client::saveTokenFrom(const nlohmann::json& data) {
    if (data.is_object() && data.contains("token") && data["token"].is_string()) {
        token_ = data["token"].get<std::string>();
    }
}

void Client::maybeRefresh(const std::string& path) {
    if (token_.empty() || refreshPath_.empty()) return;
    if (path.find("/refresh") != std::string::npos || path.find("/login") != std::string::npos ||
        path.find("/logout") != std::string::npos) {
        return;
    }
    if (!tokenExpiresSoon(token_)) return;
    auto data = send("POST", refreshPath_);
    saveTokenFrom(data);
}

nlohmann::json Client::send(const std::string& method, const std::string& path, const nlohmann::json& body, bool raw) {
    maybeRefresh(path);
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
    saveTokenFrom(data);
    rememberAuth("admin");
    return data;
}

nlohmann::json Client::login(const std::string& entity, const std::string& identity, const std::string& password) {
    auto data = send("POST", "/auth/" + entity + "/login", {{"identity", identity}, {"password", password}});
    saveTokenFrom(data);
    rememberAuth("user", entity);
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

nlohmann::json Client::verify() { return send("GET", "/auth/verify"); }

nlohmann::json Client::authMethods(const std::string& entity) {
    return send("GET", "/auth/" + entity + "/methods");
}

nlohmann::json Client::requestOtp(const std::string& entity, const std::string& email) {
    return send("POST", "/auth/" + entity + "/otp/request", {{"email", email}});
}

nlohmann::json Client::loginOtp(const std::string& entity, const std::string& email, const std::string& otp) {
    auto data = send("POST", "/auth/" + entity + "/otp/login", {{"email", email}, {"otp", otp}});
    saveTokenFrom(data);
    rememberAuth("user", entity);
    return data;
}

nlohmann::json Client::requestVerification(const std::string& entity, const std::string& email) {
    return send("POST", "/auth/" + entity + "/verify-email/request", {{"email", email}});
}

nlohmann::json Client::confirmVerification(const std::string& entity, const std::string& token) {
    return send("POST", "/auth/" + entity + "/verify-email", {{"token", token}});
}

std::string Client::confirmVerificationGet(const std::string& entity, const std::string& token) {
    auto body = send("GET", "/auth/" + entity + "/verify-email?token=" + urlEncode(token), nullptr, true);
    if (body.is_string()) return body.get<std::string>();
    return body.dump();
}

nlohmann::json Client::requestPasswordReset(const std::string& entity, const std::string& email) {
    return send("POST", "/auth/" + entity + "/password-reset/request", {{"email", email}});
}

nlohmann::json Client::confirmPasswordReset(const std::string& entity, const std::string& token, const std::string& password) {
    return send("POST", "/auth/" + entity + "/password-reset", {{"token", token}, {"password", password}});
}

std::string Client::passwordResetUrl(const std::string& entity, const std::string& token) const {
    return baseUrl_ + apiPath("/auth/" + entity + "/password-reset") + "?token=" + urlEncode(token);
}

std::string Client::oauthAuthorizeUrl(const std::string& entity, const std::string& provider, const std::string& redirectUri) const {
    auto url = baseUrl_ + apiPath("/auth/" + entity + "/oauth/authorize/" + provider);
    if (!redirectUri.empty()) url += "?redirect_uri=" + urlEncode(redirectUri);
    return url;
}

nlohmann::json Client::oauthProviders(const std::string& entity) {
    return send("GET", "/auth/" + entity + "/oauth/providers");
}

nlohmann::json Client::oauthAccounts(const std::string& entity) {
    return send("GET", "/auth/" + entity + "/oauth/accounts");
}

nlohmann::json Client::oauthLink(const std::string& entity, const std::string& provider) {
    return send("POST", "/auth/" + entity + "/oauth/link/" + provider);
}

void Client::oauthUnlink(const std::string& entity, const std::string& provider) {
    send("DELETE", "/auth/" + entity + "/oauth/link/" + provider);
}

nlohmann::json Client::refresh(const std::string& entity) {
    auto data = send("POST", "/auth/" + entity + "/refresh");
    saveTokenFrom(data);
    rememberAuth("user", entity);
    return data;
}

void Client::logout(const std::string& entity) {
    try {
        send("POST", "/auth/" + entity + "/logout");
    } catch (...) {
        token_.clear();
        refreshPath_.clear();
        throw;
    }
    token_.clear();
    refreshPath_.clear();
}

nlohmann::json Client::listEntityApiKeys(const std::string& entity) {
    return send("GET", "/auth/" + entity + "/api-keys");
}

nlohmann::json Client::createEntityApiKey(const std::string& entity, const nlohmann::json& body) {
    return send("POST", "/auth/" + entity + "/api-keys", body);
}

void Client::deleteEntityApiKey(const std::string& entity, const std::string& id) {
    send("DELETE", "/auth/" + entity + "/api-keys/" + id);
}

nlohmann::json Client::refreshAdmin() {
    auto data = send("POST", "/sys/admins/refresh");
    saveTokenFrom(data);
    rememberAuth("admin");
    return data;
}

void Client::logoutAdmin() {
    try {
        send("POST", "/sys/admins/logout");
    } catch (...) {
        token_.clear();
        refreshPath_.clear();
        throw;
    }
    token_.clear();
    refreshPath_.clear();
}

nlohmann::json Client::setupAdmin(const nlohmann::json& body) {
    return send("POST", "/sys/admins/setup", body);
}

nlohmann::json Client::listAdmins() { return send("GET", "/sys/admins"); }

nlohmann::json Client::getAdmin(const std::string& id) { return send("GET", "/sys/admins/" + id); }

nlohmann::json Client::createAdmin(const nlohmann::json& body) { return send("POST", "/sys/admins", body); }

nlohmann::json Client::updateAdmin(const std::string& id, const nlohmann::json& body) {
    return send("PATCH", "/sys/admins/" + id, body);
}

void Client::deleteAdmin(const std::string& id) { send("DELETE", "/sys/admins/" + id); }

}  // namespace mantisbase::sdk
