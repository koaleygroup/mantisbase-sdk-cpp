#include <mantisbase/sdk/client.hpp>

#include <httplib.h>

#include <atomic>
#include <chrono>
#include <cctype>
#include <mutex>
#include <sstream>
#include <thread>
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

struct Client::Realtime {
    std::mutex mu;
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<bool> running{false};
    std::string clientId;
    std::map<std::string, std::vector<Client::SseCallback>> handlers;
    std::shared_ptr<httplib::Client> cli;
    std::mutex wsMu;
    std::thread wsThread;
    std::atomic<bool> wsStop{false};
    std::atomic<bool> wsRunning{false};
    std::map<std::string, std::vector<Client::WsCallback>> wsHandlers;
    std::shared_ptr<httplib::ws::WebSocketClient> ws;
};

Client::Client(std::string baseUrl) : baseUrl_(std::move(baseUrl)) {
    while (!baseUrl_.empty() && baseUrl_.back() == '/') baseUrl_.pop_back();
}

Client::~Client() { closeRealtime(); }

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

std::string Client::listQuery(const ListOptions& opts) const {
    std::string q;
    auto add = [&](const std::string& key, const std::string& value) {
        if (value.empty()) return;
        q += q.empty() ? "" : "&";
        q += key + "=" + urlEncode(value);
    };
    if (opts.limit > 0) add("limit", std::to_string(opts.limit));
    add("after", opts.after);
    add("sort", opts.sort);
    add("fields", opts.fields);
    add("expand", opts.expand);
    if (!opts.filter.is_null()) {
        add("filter", opts.filter.is_string() ? opts.filter.get<std::string>() : opts.filter.dump());
    }
    return q;
}

nlohmann::json Client::list(const std::string& entity, const ListOptions& opts) {
    return list(entity, listQuery(opts));
}

nlohmann::json Client::getFullList(const std::string& entity, ListOptions opts) {
    nlohmann::json items = nlohmann::json::array();
    while (true) {
        auto page = list(entity, opts);
        if (page.contains("items") && page["items"].is_array()) {
            for (const auto& item : page["items"]) items.push_back(item);
        }
        if (!page.value("has_more", false)) break;
        if (!page.contains("cursor") || page["cursor"].is_null()) break;
        opts.after = page["cursor"].is_string() ? page["cursor"].get<std::string>() : page["cursor"].dump();
        if (opts.after.empty()) break;
    }
    return items;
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

nlohmann::json Client::batchCreate(const std::string& entity, const nlohmann::json& records) {
    return send("POST", "/batch/entities/" + entity, records);
}

nlohmann::json Client::batchUpdate(const std::string& entity, const nlohmann::json& records) {
    return send("PATCH", "/batch/entities/" + entity, records);
}

nlohmann::json Client::batchDelete(const std::string& entity, const nlohmann::json& ids) {
    return send("DELETE", "/batch/entities/" + entity, ids);
}

nlohmann::json Client::sendMultipart(const std::string& method, const std::string& path,
                                     const std::map<std::string, std::string>& fields,
                                     const std::map<std::string, FilePart>& files) {
    maybeRefresh(path);
    const std::string boundary = "----mbSdkBoundary7MA4YWxkTrZu0gW";
    std::string payload;
    for (const auto& [name, value] : fields) {
        payload += "--" + boundary + "\r\n";
        payload += "Content-Disposition: form-data; name=\"" + name + "\"\r\n\r\n";
        payload += value + "\r\n";
    }
    for (const auto& [name, part] : files) {
        payload += "--" + boundary + "\r\n";
        payload += "Content-Disposition: form-data; name=\"" + name + "\"; filename=\"" +
                   (part.filename.empty() ? name : part.filename) + "\"\r\n";
        payload += "Content-Type: " + part.contentType + "\r\n\r\n";
        payload += part.content + "\r\n";
    }
    payload += "--" + boundary + "--\r\n";

    auto parsed = parseBase(baseUrl_);
    httplib::Client cli(parsed.schemeHost);
    cli.set_connection_timeout(10, 0);
    cli.set_read_timeout(30, 0);
    httplib::Headers headers;
    if (!token_.empty()) headers.emplace("Authorization", "Bearer " + token_);
    const auto full = parsed.pathPrefix + apiPath(path);
    httplib::Result res;
    auto ctype = "multipart/form-data; boundary=" + boundary;
    if (method == "POST") res = cli.Post(full, headers, payload, ctype);
    else if (method == "PATCH") res = cli.Patch(full, headers, payload, ctype);
    else throw ClientError("unsupported multipart method " + method);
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
    if (parsedBody.is_object() && parsedBody.contains("data") && parsedBody.contains("status")) {
        return parsedBody["data"];
    }
    return parsedBody;
}

nlohmann::json Client::createMultipart(const std::string& entity, const std::map<std::string, std::string>& fields,
                                       const std::map<std::string, FilePart>& files) {
    return sendMultipart("POST", "/entities/" + entity, fields, files);
}

nlohmann::json Client::updateMultipart(const std::string& entity, const std::string& id,
                                       const std::map<std::string, std::string>& fields,
                                       const std::map<std::string, FilePart>& files) {
    return sendMultipart("PATCH", "/entities/" + entity + "/" + id, fields, files);
}

std::string Client::fileUrl(const std::string& entity, const std::string& filename) const {
    return baseUrl_ + apiPath("/files/" + urlEncode(entity) + "/" + urlEncode(filename));
}

std::string Client::getBytes(const std::string& path) {
    maybeRefresh(path);
    auto parsed = parseBase(baseUrl_);
    httplib::Client cli(parsed.schemeHost);
    cli.set_connection_timeout(10, 0);
    cli.set_read_timeout(30, 0);
    httplib::Headers headers;
    if (!token_.empty()) headers.emplace("Authorization", "Bearer " + token_);
    const auto full = parsed.pathPrefix + apiPath(path);
    auto res = cli.Get(full, headers);
    if (!res) throw ClientError("connection failed", 0, baseUrl_ + full);
    if (res->status < 200 || res->status >= 300) {
        nlohmann::json parsedBody = nlohmann::json::parse(res->body, nullptr, false);
        std::string msg = "status " + std::to_string(res->status);
        if (parsedBody.is_object() && parsedBody.contains("error") && parsedBody["error"].is_string()) {
            msg = parsedBody["error"].get<std::string>();
        }
        throw ClientError(msg, res->status, baseUrl_ + full, parsedBody);
    }
    return res->body;
}

std::string Client::getFile(const std::string& entity, const std::string& filename) {
    return getBytes("/files/" + entity + "/" + filename);
}

nlohmann::json Client::patchFileRules(const std::string& entity, const std::string& filename, const nlohmann::json& body) {
    return send("PATCH", "/files/" + entity + "/" + filename, body);
}

nlohmann::json Client::listCustomFiles() { return send("GET", "/files"); }

nlohmann::json Client::uploadCustomFile(const std::string& filename, const std::string& content, const std::string& contentType) {
    FilePart part{filename, content, contentType};
    return sendMultipart("POST", "/files", {}, {{"file", part}});
}

std::string Client::getCustomFile(const std::string& file) {
    return getBytes("/files/@scripts/" + file);
}

nlohmann::json Client::patchCustomFile(const std::string& file, const nlohmann::json& body) {
    return send("PATCH", "/files/@scripts/" + file, body);
}

void Client::deleteCustomFile(const std::string& file) {
    send("DELETE", "/files/@scripts/" + file);
}

nlohmann::json Client::createSchema(const nlohmann::json& body) {
    return send("POST", "/schemas", body);
}

nlohmann::json Client::listSchemas() { return send("GET", "/schemas"); }

nlohmann::json Client::getSchema(const std::string& nameOrId) {
    return send("GET", "/schemas/" + nameOrId);
}

nlohmann::json Client::updateSchema(const std::string& nameOrId, const nlohmann::json& body) {
    return send("PATCH", "/schemas/" + nameOrId, body);
}

void Client::deleteSchema(const std::string& nameOrId) {
    send("DELETE", "/schemas/" + nameOrId);
}

nlohmann::json Client::checkRule(const std::string& expr, bool record, const nlohmann::json& fields,
                                 const nlohmann::json& userFields) {
    return send("POST", "/rules/check", {{"expr", expr}, {"record", record}, {"fields", fields}, {"userFields", userFields}});
}

std::string Client::metrics() {
    auto body = send("GET", "/metrics", nullptr, true);
    return body.is_string() ? body.get<std::string>() : body.dump();
}

nlohmann::json Client::listBackups() { return send("GET", "/sys/backups"); }

nlohmann::json Client::createBackup(const nlohmann::json& body) {
    return send("POST", "/sys/backups", body.is_null() ? nlohmann::json::object() : body);
}

nlohmann::json Client::getBackup(const std::string& id) {
    return send("GET", "/sys/backups/" + id);
}

nlohmann::json Client::logs(const std::string& query) {
    auto path = std::string("/sys/logs");
    if (!query.empty()) path += "?" + query;
    return send("GET", path);
}

nlohmann::json Client::checkUpdate() { return send("GET", "/sys/update"); }

nlohmann::json Client::applyUpdate() { return send("POST", "/sys/update"); }

nlohmann::json Client::listApiKeys() { return send("GET", "/sys/api-keys"); }

nlohmann::json Client::createApiKey(const nlohmann::json& body) {
    return send("POST", "/sys/api-keys", body);
}

void Client::deleteApiKey(const std::string& id) {
    send("DELETE", "/sys/api-keys/" + id);
}

nlohmann::json Client::listOAuthProviders() { return send("GET", "/sys/oauth/providers"); }

nlohmann::json Client::createOAuthProvider(const nlohmann::json& body) {
    return send("POST", "/sys/oauth/providers", body);
}

nlohmann::json Client::patchOAuthProvider(const std::string& id, const nlohmann::json& body) {
    return send("PATCH", "/sys/oauth/providers/" + id, body);
}

void Client::deleteOAuthProvider(const std::string& id) {
    send("DELETE", "/sys/oauth/providers/" + id);
}

nlohmann::json Client::enableEntityOAuth(const nlohmann::json& body) {
    return send("POST", "/sys/oauth/entity-config", body);
}

void Client::disableEntityOAuth(const nlohmann::json& body) {
    send("DELETE", "/sys/oauth/entity-config", body);
}

nlohmann::json Client::getSettings() { return send("GET", "/sys/settings/config"); }

nlohmann::json Client::updateSettings(const nlohmann::json& patch) {
    return send("PATCH", "/sys/settings/config", patch);
}

nlohmann::json Client::getSetting(const std::string& key) {
    auto cfg = getSettings();
    return cfg.contains(key) ? cfg[key] : nullptr;
}

nlohmann::json Client::setSetting(const std::string& key, const nlohmann::json& value) {
    return updateSettings({{key, value}});
}

nlohmann::json Client::smtpTest(const std::string& email) {
    return send("POST", "/sys/settings/smtp/test", {{"email", email}});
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

nlohmann::json Client::listEntityApiKeys(const std::string& entity, const std::string& userId) {
    auto path = "/auth/" + entity + "/api-keys";
    if (!userId.empty()) path += "?user_id=" + urlEncode(userId);
    return send("GET", path);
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

nlohmann::json Client::listChannels() { return send("GET", "/realtime/channels"); }

nlohmann::json Client::createChannel(const nlohmann::json& body) {
    return send("POST", "/realtime/channels", body);
}

nlohmann::json Client::publishChannel(const std::string& name, const nlohmann::json& data) {
    return send("POST", "/realtime/channels/" + name, {{"data", data}});
}

void Client::deleteChannel(const std::string& name) {
    send("DELETE", "/realtime/channels/" + name);
}

void Client::subscribe(const std::string& topic, SseCallback cb) {
    if (!rt_) rt_ = std::make_unique<Realtime>();
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        rt_->handlers[topic].push_back(std::move(cb));
    }
    ensureSse();
    syncSseTopics();
}

void Client::unsubscribe(const std::string& topic) {
    if (!rt_) return;
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        rt_->handlers.erase(topic);
    }
    syncSseTopics();
}

void Client::ensureSse() {
    if (!rt_) rt_ = std::make_unique<Realtime>();
    if (rt_->running) return;
    rt_->stop = false;
    rt_->running = true;
    rt_->thread = std::thread([this] { sseLoop(); });
}

void Client::sseLoop() {
    auto parsed = parseBase(baseUrl_);
    auto cli = std::make_shared<httplib::Client>(parsed.schemeHost);
    cli->set_connection_timeout(10, 0);
    cli->set_read_timeout(300, 0);
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        rt_->cli = cli;
    }
    httplib::Headers headers;
    if (!token_.empty()) headers.emplace("Authorization", "Bearer " + token_);
    auto path = parsed.pathPrefix + apiPath("/realtime");
    if (!token_.empty()) path += "?token=" + urlEncode(token_);
    std::string buf;
    cli->Get(path, headers, [&](const char* data, size_t len) {
        if (rt_->stop) return false;
        buf.append(data, len);
        std::string norm;
        norm.reserve(buf.size());
        for (size_t i = 0; i < buf.size(); ++i) {
            if (buf[i] == '\r') continue;
            norm.push_back(buf[i]);
        }
        buf.swap(norm);
        while (true) {
            auto idx = buf.find("\n\n");
            if (idx == std::string::npos) break;
            auto chunk = buf.substr(0, idx);
            buf.erase(0, idx + 2);
            std::string event = "message";
            std::string raw;
            std::istringstream in(chunk);
            std::string line;
            while (std::getline(in, line)) {
                if (line.rfind("event:", 0) == 0) event = line.substr(6);
                else if (line.rfind("data:", 0) == 0) {
                    auto piece = line.substr(5);
                    if (!piece.empty() && piece.front() == ' ') piece.erase(piece.begin());
                    if (!raw.empty()) raw.push_back('\n');
                    raw += piece;
                }
            }
            while (!event.empty() && event.front() == ' ') event.erase(event.begin());
            while (!event.empty() && event.back() == ' ') event.pop_back();
            nlohmann::json dataJson = nullptr;
            if (!raw.empty()) {
                dataJson = nlohmann::json::parse(raw, nullptr, false);
                if (dataJson.is_discarded()) dataJson = raw;
            }
            dispatchSse(event, dataJson);
        }
        return !rt_->stop.load();
    });
    rt_->running = false;
}

void Client::dispatchSse(const std::string& event, const nlohmann::json& data) {
    if (event == "connected" && data.is_object()) {
        {
            std::lock_guard<std::mutex> lock(rt_->mu);
            rt_->clientId = data.value("client_id", "");
        }
        syncSseTopics();
    }
    std::vector<SseCallback> cbs;
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        for (auto& [_, list] : rt_->handlers) {
            cbs.insert(cbs.end(), list.begin(), list.end());
        }
    }
    for (auto& cb : cbs) cb(event, data);
}

void Client::syncSseTopics() {
    if (!rt_) return;
    std::string id;
    nlohmann::json topics = nlohmann::json::array();
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        id = rt_->clientId;
        for (const auto& [topic, _] : rt_->handlers) {
            if (topic != "*") topics.push_back(topic);
        }
    }
    if (id.empty()) return;
    nlohmann::json body = {{"client_id", id}, {"topics", topics}};
    if (!token_.empty()) body["token"] = token_;
    try {
        send("POST", "/realtime", body);
    } catch (...) {
    }
}

void Client::closeRealtime() {
    if (!rt_) return;
    rt_->stop = true;
    std::shared_ptr<httplib::Client> cli;
    {
        std::lock_guard<std::mutex> lock(rt_->mu);
        cli = rt_->cli;
        rt_->handlers.clear();
        rt_->clientId.clear();
    }
    if (cli) cli->stop();
    if (rt_->thread.joinable()) rt_->thread.join();
    rt_->running = false;
    closeWs();
}

void Client::subscribeWs(const std::string& topic, WsCallback cb) {
    if (!rt_) rt_ = std::make_unique<Realtime>();
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        rt_->wsHandlers[topic].push_back(std::move(cb));
    }
    ensureWs();
    syncWsTopics();
}

void Client::unsubscribeWs(const std::string& topic) {
    if (!rt_) return;
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        rt_->wsHandlers.erase(topic);
    }
    syncWsTopics();
}

void Client::ensureWs() {
    if (!rt_) rt_ = std::make_unique<Realtime>();
    if (rt_->wsRunning) return;
    auto url = baseUrl_;
    if (url.rfind("https://", 0) == 0) url.replace(0, 5, "wss");
    else if (url.rfind("http://", 0) == 0) url.replace(0, 4, "ws");
    url += "/api/v1/realtime/ws";
    if (!token_.empty()) url += "?token=" + urlEncode(token_);
    httplib::Headers headers;
    if (!token_.empty()) headers.emplace("Authorization", "Bearer " + token_);
    auto ws = std::make_shared<httplib::ws::WebSocketClient>(url, headers);
    ws->set_read_timeout(300, 0);
    if (!ws->connect()) throw ClientError("websocket upgrade failed", 0, url);
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        rt_->ws = ws;
    }
    rt_->wsStop = false;
    rt_->wsRunning = true;
    rt_->wsThread = std::thread([this] { wsLoop(); });
}

void Client::wsLoop() {
    std::shared_ptr<httplib::ws::WebSocketClient> ws;
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        ws = rt_->ws;
    }
    while (ws && !rt_->wsStop) {
        std::string msg;
        auto ret = ws->read(msg);
        if (!ret) break;
        auto parsed = nlohmann::json::parse(msg, nullptr, false);
        nlohmann::json data = parsed.is_discarded() ? nlohmann::json(msg) : parsed;
        std::vector<WsCallback> cbs;
        {
            std::lock_guard<std::mutex> lock(rt_->wsMu);
            for (auto& [_, list] : rt_->wsHandlers) cbs.insert(cbs.end(), list.begin(), list.end());
        }
        for (auto& cb : cbs) cb(data);
    }
    rt_->wsRunning = false;
}

void Client::syncWsTopics() {
    if (!rt_) return;
    nlohmann::json topics = nlohmann::json::array();
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        for (const auto& [topic, _] : rt_->wsHandlers) {
            if (topic != "*") topics.push_back(topic);
        }
    }
    nlohmann::json msg = {{"type", "subscribe"}, {"topics", topics}};
    if (!token_.empty()) msg["token"] = token_;
    sendWs(msg);
}

void Client::sendWs(const nlohmann::json& msg) {
    ensureWs();
    std::shared_ptr<httplib::ws::WebSocketClient> ws;
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        ws = rt_->ws;
    }
    if (!ws || !ws->send(msg.dump())) throw ClientError("websocket send failed");
}

void Client::wsAuth(const std::string& token) {
    sendWs({{"type", "auth"}, {"token", token}});
}

void Client::wsCreateChannel(const nlohmann::json& body) {
    auto msg = body;
    msg["type"] = "channel.create";
    sendWs(msg);
}

void Client::wsPublish(const std::string& name, const nlohmann::json& data) {
    auto topic = name.rfind("ch:", 0) == 0 ? name : "ch:" + name;
    sendWs({{"type", "channel.publish"}, {"topic", topic}, {"data", data}});
}

void Client::wsDeleteChannel(const std::string& name) {
    auto topic = name.rfind("ch:", 0) == 0 ? name : "ch:" + name;
    sendWs({{"type", "channel.delete"}, {"topic", topic}});
}

void Client::closeWs() {
    if (!rt_) return;
    rt_->wsStop = true;
    std::shared_ptr<httplib::ws::WebSocketClient> ws;
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        ws = rt_->ws;
        rt_->wsHandlers.clear();
    }
    if (ws) ws->close();
    if (rt_->wsThread.joinable()) rt_->wsThread.join();
    {
        std::lock_guard<std::mutex> lock(rt_->wsMu);
        rt_->ws.reset();
    }
    rt_->wsRunning = false;
}

}  // namespace mantisbase::sdk
