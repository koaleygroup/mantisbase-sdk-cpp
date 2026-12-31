# C++ SDK

The C++ SDK calls a running MantisBase server over HTTP. To run the server inside your own program, see the C++ embedding guide in the MantisBase docs.

The examples use a server at `http://localhost:7070`, an entity named `posts`, and an auth entity named `users`.

## Install

You need a C++20 compiler and CMake 3.22 or later. Add the SDK to your `CMakeLists.txt`:

```cmake
include(FetchContent)
set(MB_SDK_BUILD_TESTS OFF CACHE BOOL "")
FetchContent_Declare(mantisbase_sdk
    GIT_REPOSITORY https://github.com/koaleygroup/mantisbase-sdk-cpp.git
    GIT_TAG master
)
FetchContent_MakeAvailable(mantisbase_sdk)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE mantisbase-sdk::mantisbase-sdk)
```

CMake also downloads cpp-httplib and nlohmann/json.

## Create a client

```cpp
#include <iostream>
#include <mantisbase/sdk/client.hpp>

int main() {
    mantisbase::sdk::Client mb("http://localhost:7070");
    auto page = mb.list("posts");
    std::cout << page["items"].size() << " posts\n";
}
```

Records and responses are `nlohmann::json` values.

## Sign in

The client keeps the token and sends it with every request. It refreshes tokens that are about to expire.

```cpp
mb.login("users", "user@example.com", "secret");

// Sign in as an admin to manage schemas and settings.
mb.loginAdmin("admin@example.com", "secret");
```

To use an API key, call `mb.setToken("mb_sk_...")`. Call `mb.logout("users")` to end a session.

## Work with records

```cpp
auto post = mb.create("posts", {{"title", "Hello"}, {"status", "published"}});
std::string id = post["id"];

auto same = mb.get("posts", id);
mb.update("posts", id, {{"title", "Hello again"}});
mb.remove("posts", id);
```

## List and filter records

```cpp
mantisbase::sdk::ListOptions opts;
opts.limit = 20;
opts.filter = {{"status", "published"}};
opts.sort = "-created";

auto page = mb.list("posts", opts);
for (const auto& post : page["items"]) {
    std::cout << post["title"] << "\n";
}

if (page["has_more"].get<bool>()) {
    opts.after = page["cursor"];
    auto next = mb.list("posts", opts);
}
```

`getFullList()` follows the cursor and returns every matching record.

## Upload files

```cpp
auto post = mb.createMultipart("posts", {{"title", "With a file"}},
                               {{"attachment", {"hello.txt", "hello", "text/plain"}}});
std::string name = post["attachment"];

std::string url = mb.fileUrl("posts", name);
std::string body = mb.getFile("posts", name);
```

## Listen for changes

```cpp
mb.subscribe("posts", [](const std::string& event, const nlohmann::json& data) {
    std::cout << event << " " << data.dump() << "\n";
});

// Later, to stop listening:
mb.unsubscribe("posts");
```

Callbacks run on a background thread. `subscribe()` uses server-sent events and `subscribeWs()` uses a WebSocket. Destroying the client closes its connections.

## Handle errors

Failed requests throw a `ClientError`.

```cpp
try {
    mb.get("posts", "missing");
} catch (const mantisbase::sdk::ClientError& err) {
    std::cerr << err.status() << " " << err.what() << "\n";
}
```

## Call custom routes

Pass `true` as the last argument of `send()` to read the response body as it is. This suits routes defined in server scripts.

```cpp
auto result = mb.send("GET", "/api/v1/custom/health", nullptr, true);
```
