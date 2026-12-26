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
auto health = mb.health();
mb.loginAdmin("admin@example.com", "secret");
auto page = mb.list("posts", "limit=20");
```

## Build

```bash
cmake -B build && cmake --build build
ctest --test-dir build --output-on-failure
```

## License

MIT
