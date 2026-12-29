/**
 * @file client.hpp
 * @brief Official C++ HTTP SDK for a running MantisBase server.
 */
#pragma once

#include <nlohmann/json.hpp>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace mantisbase::sdk {

/// HTTP error with status, URL, and parsed response body.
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

/// True when a JWT exp claim is within skewSec seconds.
bool tokenExpiresSoon(const std::string& token, int skewSec = 30);

/// Query parameters for entity list calls.
struct ListOptions {
    int limit = 0;
    std::string after;
    nlohmann::json filter = nullptr;
    std::string sort;
    std::string fields;
    std::string expand;
};

/// One multipart file field.
struct FilePart {
    std::string filename;
    std::string content;
    std::string contentType = "application/octet-stream";
};

/// HTTP client for MantisBase REST, files, settings, SSE, and WebSocket realtime.
class Client {
public:
    /// Create a client. Default origin is http://localhost:7070.
    explicit Client(std::string baseUrl = "http://localhost:7070");
    /// Stops realtime sessions.
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    /// Store a bearer JWT or API key.
    void setToken(std::string token);
    /// Current bearer token.
    const std::string& token() const { return token_; }

    /// GET /health without unwrapping an envelope.
    nlohmann::json health();
    /// Perform an HTTP request. When raw is false, unwrap {status,data,error}.
    nlohmann::json send(const std::string& method, const std::string& path, const nlohmann::json& body = nullptr, bool raw = false);

    /// Admin login; saves the returned token.
    nlohmann::json loginAdmin(const std::string& identity, const std::string& password);
    /// Entity password login; saves the returned token.
    nlohmann::json login(const std::string& entity, const std::string& identity, const std::string& password);
    /// List records with a raw query string.
    nlohmann::json list(const std::string& entity, const std::string& query = "");
    /// List records with typed query options.
    nlohmann::json list(const std::string& entity, const ListOptions& opts);
    /// Follow list cursors until every matching record is loaded.
    nlohmann::json getFullList(const std::string& entity, ListOptions opts = {});
    /// Fetch one record by id.
    nlohmann::json get(const std::string& entity, const std::string& id);
    /// Create a record from JSON.
    nlohmann::json create(const std::string& entity, const nlohmann::json& body);
    /// Patch a record by id.
    nlohmann::json update(const std::string& entity, const std::string& id, const nlohmann::json& body);
    /// Delete a record by id.
    nlohmann::json remove(const std::string& entity, const std::string& id);
    /// Batch-create records. May return HTTP 207.
    nlohmann::json batchCreate(const std::string& entity, const nlohmann::json& records);
    /// Batch-update records. May return HTTP 207.
    nlohmann::json batchUpdate(const std::string& entity, const nlohmann::json& records);
    /// Batch-delete records. May return HTTP 207.
    nlohmann::json batchDelete(const std::string& entity, const nlohmann::json& ids);
    /// Create a record with multipart fields and files.
    nlohmann::json createMultipart(const std::string& entity, const std::map<std::string, std::string>& fields,
                                  const std::map<std::string, FilePart>& files);
    /// Patch a record with multipart fields and files.
    nlohmann::json updateMultipart(const std::string& entity, const std::string& id,
                                  const std::map<std::string, std::string>& fields,
                                  const std::map<std::string, FilePart>& files);
    /// Build the download URL for an entity file.
    std::string fileUrl(const std::string& entity, const std::string& filename) const;
    /// Download an entity file body.
    std::string getFile(const std::string& entity, const std::string& filename);
    /// Update per-file access rules.
    nlohmann::json patchFileRules(const std::string& entity, const std::string& filename, const nlohmann::json& body);
    /// List the custom @scripts file catalog.
    nlohmann::json listCustomFiles();
    /// Upload a file into the custom catalog.
    nlohmann::json uploadCustomFile(const std::string& filename, const std::string& content,
                                    const std::string& contentType = "application/octet-stream");
    /// Download a custom catalog file.
    std::string getCustomFile(const std::string& file);
    /// Patch custom catalog file metadata or rules.
    nlohmann::json patchCustomFile(const std::string& file, const nlohmann::json& body);
    /// Delete a custom catalog file.
    void deleteCustomFile(const std::string& file);
    /// Create an entity schema. Admin token required.
    nlohmann::json createSchema(const nlohmann::json& body);
    /// List entity schemas.
    nlohmann::json listSchemas();
    /// Fetch one schema by name or id.
    nlohmann::json getSchema(const std::string& nameOrId);
    /// Patch an entity schema.
    nlohmann::json updateSchema(const std::string& nameOrId, const nlohmann::json& body);
    /// Delete an entity schema.
    void deleteSchema(const std::string& nameOrId);
    /// Check a custom access rule expression. Admin token required. Invalid expressions return valid=false with
    /// diagnostics instead of throwing. Set record to allow @record. fields and userFields are arrays of {name, type}.
    nlohmann::json checkRule(const std::string& expr, bool record = false,
                             const nlohmann::json& fields = nlohmann::json::array(),
                             const nlohmann::json& userFields = nlohmann::json::array());
    /// GET /metrics as raw Prometheus text.
    std::string metrics();
    /// List backup jobs.
    nlohmann::json listBackups();
    /// Start a backup job.
    nlohmann::json createBackup(const nlohmann::json& body = nlohmann::json::object());
    /// Fetch one backup job.
    nlohmann::json getBackup(const std::string& id);
    /// Fetch system logs.
    nlohmann::json logs(const std::string& query = "");
    /// Check for a server update.
    nlohmann::json checkUpdate();
    /// Apply a pending server update.
    nlohmann::json applyUpdate();
    /// List system API keys.
    nlohmann::json listApiKeys();
    /// Create a system API key.
    nlohmann::json createApiKey(const nlohmann::json& body);
    /// Delete a system API key.
    void deleteApiKey(const std::string& id);
    /// List registered OAuth providers.
    nlohmann::json listOAuthProviders();
    /// Register an OAuth provider.
    nlohmann::json createOAuthProvider(const nlohmann::json& body);
    /// Update an OAuth provider.
    nlohmann::json patchOAuthProvider(const std::string& id, const nlohmann::json& body);
    /// Delete an OAuth provider.
    void deleteOAuthProvider(const std::string& id);
    /// Enable a provider on an auth entity.
    nlohmann::json enableEntityOAuth(const nlohmann::json& body);
    /// Disable a provider on an auth entity.
    void disableEntityOAuth(const nlohmann::json& body);
    /// GET admin settings. SMTP password is masked as ********.
    nlohmann::json getSettings();
    /// PATCH admin settings. Omit smtp.password or send ******** to keep the stored secret.
    nlohmann::json updateSettings(const nlohmann::json& patch);
    /// Read one settings field from the fetched config.
    nlohmann::json getSetting(const std::string& key);
    /// PATCH a single settings field.
    nlohmann::json setSetting(const std::string& key, const nlohmann::json& value);
    /// POST an SMTP test message.
    nlohmann::json smtpTest(const std::string& email);

    /// Verify the current token.
    nlohmann::json verify();
    /// List enabled auth methods for an entity.
    nlohmann::json authMethods(const std::string& entity);
    /// Request a one-time login code.
    nlohmann::json requestOtp(const std::string& entity, const std::string& email);
    /// Complete OTP login and save the token.
    nlohmann::json loginOtp(const std::string& entity, const std::string& email, const std::string& otp);
    /// Request an email verification message.
    nlohmann::json requestVerification(const std::string& entity, const std::string& email);
    /// Confirm email verification with a POST token.
    nlohmann::json confirmVerification(const std::string& entity, const std::string& token);
    /// Confirm email verification with GET ?token= and return the HTML body.
    std::string confirmVerificationGet(const std::string& entity, const std::string& token);
    /// Request a password-reset email.
    nlohmann::json requestPasswordReset(const std::string& entity, const std::string& email);
    /// Set a new password from a reset token.
    nlohmann::json confirmPasswordReset(const std::string& entity, const std::string& token, const std::string& password);
    /// Build the GET password-reset URL for a token.
    std::string passwordResetUrl(const std::string& entity, const std::string& token) const;
    /// Build the OAuth authorize URL, optionally with redirect_uri.
    std::string oauthAuthorizeUrl(const std::string& entity, const std::string& provider, const std::string& redirectUri = "") const;
    /// List providers enabled for an auth entity.
    nlohmann::json oauthProviders(const std::string& entity);
    /// List OAuth accounts linked to the current user.
    nlohmann::json oauthAccounts(const std::string& entity);
    /// Start linking an OAuth provider.
    nlohmann::json oauthLink(const std::string& entity, const std::string& provider);
    /// Unlink an OAuth provider.
    void oauthUnlink(const std::string& entity, const std::string& provider);
    /// Refresh the entity JWT and save the new token.
    nlohmann::json refresh(const std::string& entity);
    /// Logout the entity session and clear the token.
    void logout(const std::string& entity);
    /// List API keys for the current entity user. Admins see every key for the entity, or one user's with userId.
    nlohmann::json listEntityApiKeys(const std::string& entity, const std::string& userId = "");
    /// Create an API key for the current entity user. Admins must pass user_id in body.
    nlohmann::json createEntityApiKey(const std::string& entity, const nlohmann::json& body);
    /// Delete an entity-user API key.
    void deleteEntityApiKey(const std::string& entity, const std::string& id);

    /// Refresh the admin JWT and save the new token.
    nlohmann::json refreshAdmin();
    /// Logout the admin session and clear the token.
    void logoutAdmin();
    /// Create the first admin when the server is empty.
    nlohmann::json setupAdmin(const nlohmann::json& body);
    /// List system admins.
    nlohmann::json listAdmins();
    /// Fetch one admin by id.
    nlohmann::json getAdmin(const std::string& id);
    /// Create a system admin.
    nlohmann::json createAdmin(const nlohmann::json& body);
    /// Patch a system admin.
    nlohmann::json updateAdmin(const std::string& id, const nlohmann::json& body);
    /// Delete a system admin.
    void deleteAdmin(const std::string& id);

    using SseCallback = std::function<void(const std::string& event, const nlohmann::json& data)>;
    /// Subscribe to an SSE topic such as posts or ch:room.
    void subscribe(const std::string& topic, SseCallback cb);
    /// Remove SSE callbacks for a topic.
    void unsubscribe(const std::string& topic);
    /// List every in-memory channel with its owner, modes, and subscriber count. Admin token required.
    nlohmann::json listChannels();
    /// Create a custom realtime channel.
    nlohmann::json createChannel(const nlohmann::json& body);
    /// Publish a message to a custom channel.
    nlohmann::json publishChannel(const std::string& name, const nlohmann::json& data);
    /// Delete a custom realtime channel.
    void deleteChannel(const std::string& name);
    /// Stop SSE and WebSocket sessions.
    void closeRealtime();

    using WsCallback = std::function<void(const nlohmann::json& data)>;
    /// Subscribe to a WebSocket topic.
    void subscribeWs(const std::string& topic, WsCallback cb);
    /// Remove WebSocket callbacks for a topic.
    void unsubscribeWs(const std::string& topic);
    /// Send a WebSocket auth message.
    void wsAuth(const std::string& token);
    /// Create a custom channel over WebSocket.
    void wsCreateChannel(const nlohmann::json& body);
    /// Publish a custom-channel message over WebSocket.
    void wsPublish(const std::string& name, const nlohmann::json& data);
    /// Delete a custom channel over WebSocket.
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
