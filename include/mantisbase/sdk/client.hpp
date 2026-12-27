#pragma once

#include <nlohmann/json.hpp>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace mantisbase::sdk {

class ClientError : public std::runtime_error {
public:
    ClientError(std::string message, int status = 0, std::string url = {}, nlohmann::json response = {})
        : std::runtime_error(std::move(message)), status_(status), url_(std::move(url)), response_(std::move(response)) {}
    int status() const { return status_; }
    const std::string& url() const { return url_; }
    const nlohmann::json& response() const { return response_; }

private:
    int status_;
    std::string url_;
    nlohmann::json response_;
};

bool tokenExpiresSoon(const std::string& token, int skewSec = 30);

struct ListOptions {
    int limit = 0;
    std::string after;
    nlohmann::json filter = nullptr;
    std::string sort;
    std::string fields;
    std::string expand;
};

struct FilePart {
    std::string filename;
    std::string content;
    std::string contentType = "application/octet-stream";
};

class Client {
public:
    explicit Client(std::string baseUrl = "http://localhost:7070");
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    void setToken(std::string token);
    const std::string& token() const { return token_; }

    nlohmann::json health();
    nlohmann::json send(const std::string& method, const std::string& path, const nlohmann::json& body = nullptr, bool raw = false);

    nlohmann::json loginAdmin(const std::string& identity, const std::string& password);
    nlohmann::json login(const std::string& entity, const std::string& identity, const std::string& password);
    nlohmann::json list(const std::string& entity, const std::string& query = "");
    nlohmann::json list(const std::string& entity, const ListOptions& opts);
    nlohmann::json getFullList(const std::string& entity, ListOptions opts = {});
    nlohmann::json get(const std::string& entity, const std::string& id);
    nlohmann::json create(const std::string& entity, const nlohmann::json& body);
    nlohmann::json update(const std::string& entity, const std::string& id, const nlohmann::json& body);
    nlohmann::json remove(const std::string& entity, const std::string& id);
    nlohmann::json batchCreate(const std::string& entity, const nlohmann::json& records);
    nlohmann::json batchUpdate(const std::string& entity, const nlohmann::json& records);
    nlohmann::json batchDelete(const std::string& entity, const nlohmann::json& ids);
    nlohmann::json createMultipart(const std::string& entity, const std::map<std::string, std::string>& fields,
                                  const std::map<std::string, FilePart>& files);
    nlohmann::json updateMultipart(const std::string& entity, const std::string& id,
                                  const std::map<std::string, std::string>& fields,
                                  const std::map<std::string, FilePart>& files);
    std::string fileUrl(const std::string& entity, const std::string& filename) const;
    std::string getFile(const std::string& entity, const std::string& filename);
    nlohmann::json patchFileRules(const std::string& entity, const std::string& filename, const nlohmann::json& body);
    nlohmann::json listCustomFiles();
    nlohmann::json uploadCustomFile(const std::string& filename, const std::string& content,
                                    const std::string& contentType = "application/octet-stream");
    std::string getCustomFile(const std::string& file);
    nlohmann::json patchCustomFile(const std::string& file, const nlohmann::json& body);
    void deleteCustomFile(const std::string& file);
    nlohmann::json createSchema(const nlohmann::json& body);
    nlohmann::json listSchemas();
    nlohmann::json getSchema(const std::string& nameOrId);
    nlohmann::json updateSchema(const std::string& nameOrId, const nlohmann::json& body);
    void deleteSchema(const std::string& nameOrId);
    std::string metrics();
    nlohmann::json listBackups();
    nlohmann::json createBackup(const nlohmann::json& body = nlohmann::json::object());
    nlohmann::json getBackup(const std::string& id);
    nlohmann::json logs(const std::string& query = "");
    nlohmann::json checkUpdate();
    nlohmann::json applyUpdate();
    nlohmann::json listApiKeys();
    nlohmann::json createApiKey(const nlohmann::json& body);
    void deleteApiKey(const std::string& id);
    nlohmann::json listOAuthProviders();
    nlohmann::json createOAuthProvider(const nlohmann::json& body);
    nlohmann::json patchOAuthProvider(const std::string& id, const nlohmann::json& body);
    void deleteOAuthProvider(const std::string& id);
    nlohmann::json enableEntityOAuth(const nlohmann::json& body);
    void disableEntityOAuth(const nlohmann::json& body);
    nlohmann::json getSettings();
    nlohmann::json updateSettings(const nlohmann::json& patch);
    nlohmann::json getSetting(const std::string& key);
    nlohmann::json setSetting(const std::string& key, const nlohmann::json& value);
    nlohmann::json smtpTest(const std::string& email);

    nlohmann::json verify();
    nlohmann::json authMethods(const std::string& entity);
    nlohmann::json requestOtp(const std::string& entity, const std::string& email);
    nlohmann::json loginOtp(const std::string& entity, const std::string& email, const std::string& otp);
    nlohmann::json requestVerification(const std::string& entity, const std::string& email);
    nlohmann::json confirmVerification(const std::string& entity, const std::string& token);
    std::string confirmVerificationGet(const std::string& entity, const std::string& token);
    nlohmann::json requestPasswordReset(const std::string& entity, const std::string& email);
    nlohmann::json confirmPasswordReset(const std::string& entity, const std::string& token, const std::string& password);
    std::string passwordResetUrl(const std::string& entity, const std::string& token) const;
    std::string oauthAuthorizeUrl(const std::string& entity, const std::string& provider, const std::string& redirectUri = "") const;
    nlohmann::json oauthProviders(const std::string& entity);
    nlohmann::json oauthAccounts(const std::string& entity);
    nlohmann::json oauthLink(const std::string& entity, const std::string& provider);
    void oauthUnlink(const std::string& entity, const std::string& provider);
    nlohmann::json refresh(const std::string& entity);
    void logout(const std::string& entity);
    nlohmann::json listEntityApiKeys(const std::string& entity);
    nlohmann::json createEntityApiKey(const std::string& entity, const nlohmann::json& body);
    void deleteEntityApiKey(const std::string& entity, const std::string& id);

    nlohmann::json refreshAdmin();
    void logoutAdmin();
    nlohmann::json setupAdmin(const nlohmann::json& body);
    nlohmann::json listAdmins();
    nlohmann::json getAdmin(const std::string& id);
    nlohmann::json createAdmin(const nlohmann::json& body);
    nlohmann::json updateAdmin(const std::string& id, const nlohmann::json& body);
    void deleteAdmin(const std::string& id);

    using SseCallback = std::function<void(const std::string& event, const nlohmann::json& data)>;
    void subscribe(const std::string& topic, SseCallback cb);
    void unsubscribe(const std::string& topic);
    nlohmann::json createChannel(const nlohmann::json& body);
    nlohmann::json publishChannel(const std::string& name, const nlohmann::json& data);
    void deleteChannel(const std::string& name);
    void closeRealtime();

    using WsCallback = std::function<void(const nlohmann::json& data)>;
    void subscribeWs(const std::string& topic, WsCallback cb);
    void unsubscribeWs(const std::string& topic);
    void wsAuth(const std::string& token);
    void wsCreateChannel(const nlohmann::json& body);
    void wsPublish(const std::string& name, const nlohmann::json& data);
    void wsDeleteChannel(const std::string& name);

private:
    std::string baseUrl_;
    std::string token_;
    std::string refreshPath_;
    std::string apiPath(const std::string& path) const;
    void rememberAuth(const std::string& kind, const std::string& entity = "");
    void maybeRefresh(const std::string& path);
    void saveTokenFrom(const nlohmann::json& data);
    std::string listQuery(const ListOptions& opts) const;
    nlohmann::json sendMultipart(const std::string& method, const std::string& path,
                                 const std::map<std::string, std::string>& fields,
                                 const std::map<std::string, FilePart>& files);
    std::string getBytes(const std::string& path);
    struct Realtime;
    std::unique_ptr<Realtime> rt_;
    void ensureSse();
    void sseLoop();
    void dispatchSse(const std::string& event, const nlohmann::json& data);
    void syncSseTopics();
    void ensureWs();
    void wsLoop();
    void syncWsTopics();
    void sendWs(const nlohmann::json& msg);
    void closeWs();
};

}  // namespace mantisbase::sdk
