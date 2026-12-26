#pragma once

#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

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

class Client {
public:
    explicit Client(std::string baseUrl = "http://localhost:7070");

    void setToken(std::string token);
    const std::string& token() const { return token_; }

    nlohmann::json health();
    nlohmann::json send(const std::string& method, const std::string& path, const nlohmann::json& body = nullptr, bool raw = false);

    nlohmann::json loginAdmin(const std::string& identity, const std::string& password);
    nlohmann::json login(const std::string& entity, const std::string& identity, const std::string& password);
    nlohmann::json list(const std::string& entity, const std::string& query = "");
    nlohmann::json get(const std::string& entity, const std::string& id);
    nlohmann::json create(const std::string& entity, const nlohmann::json& body);
    nlohmann::json update(const std::string& entity, const std::string& id, const nlohmann::json& body);
    nlohmann::json remove(const std::string& entity, const std::string& id);
    nlohmann::json createSchema(const nlohmann::json& body);

private:
    std::string baseUrl_;
    std::string token_;
    std::string apiPath(const std::string& path) const;
};

}  // namespace mantisbase::sdk
