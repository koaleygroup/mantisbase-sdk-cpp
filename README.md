# MantisBase C++ HTTP SDK

HTTP client for a running MantisBase server. This is **not** the embeddable engine (`#include <mantisbase/mantisbase.h>`).

C++20, cpp-httplib, nlohmann/json.

```cmake
include(FetchContent)
FetchContent_Declare(mantisbase_sdk
    GIT_REPOSITORY https://github.com/koaleygroup/mantisbase-sdk-cpp.git
    GIT_TAG master
)
FetchContent_MakeAvailable(mantisbase_sdk)
target_link_libraries(app PRIVATE mantisbase-sdk::mantisbase-sdk)
```

```cpp
#include <mantisbase/sdk/client.hpp>

mantisbase::sdk::Client mb("http://localhost:7070");
mb.loginAdmin("admin@example.com", "secret");
mb.login("users", "user@example.com", "secret");
mb.refresh("users");

mantisbase::sdk::ListOptions opts;
opts.limit = 20;
opts.filter = {{"status", "published"}};
opts.expand = "author";
auto page = mb.list("posts", opts);

auto created = mb.createMultipart("posts", {{"title", "Hello"}}, {{"image", {"hello.txt", "hello", "text/plain"}}});
auto body = mb.getFile("posts", created["image"]);

auto settings = mb.getSettings();
mb.setSetting("orgName", settings.value("orgName", "Acme"));

mb.subscribe("posts", [](const std::string& event, const nlohmann::json& data) {});
mb.subscribeWs("posts", [](const nlohmann::json& data) {});
mb.createChannel({{"name", "room"}, {"subscribe", "public"}});
mb.subscribe("ch:room", [](const std::string&, const nlohmann::json& data) {});
mb.publishChannel("room", {{"text", "hello"}});

// Admin only
auto channels = mb.listChannels();
auto check = mb.checkRule("@auth.id == @req.body.owner");
auto keys = mb.listEntityApiKeys("users", "USER_ID");

auto script = mb.send("GET", "/api/v1/custom/health", nullptr, true);
```

Tokens that expire within 30 seconds refresh automatically. Custom script routes should call `send` with `raw=true`. WebSocket uses cpp-httplib 0.33.

## Docs

```bash
doxygen Doxyfile
```

## Build and tests

```bash
cmake -B build && cmake --build build
ctest --test-dir build --output-on-failure -E integration
MB_INTEGRATION=1 ctest --test-dir build --output-on-failure -R integration
```

`MB_TEST_VERSION` pins the GitHub Release tag (default `v0.5.0-alpha.2`). `MB_TEST_BIN` can point at a local binary. Unit tests mock HTTP and cover each public method with a success case and a main HTTP failure. Integration tests download a release unless `MB_TEST_BIN` is set.

## License

MIT
