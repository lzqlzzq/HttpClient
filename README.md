# HttpClient

`HttpClient` is a C++17 HTTP client library built on top of libcurl multi/easy APIs.

It provides:

- blocking requests via `HttpTransfer`
- async/concurrent requests via pooled `HttpClient`
- runtime transfer control (`cancel`, `pause`, `resume`)
- pluggable retry condition + backoff scheduling

## Requirements

- C++17 compiler
- CMake >= 3.14
- libcurl >= 8.10.0

## Build

### Library only

```bash
cmake -S . -B build
cmake --build build
```

### Build example

```bash
cmake -S . -B build -DHTTPCLIENT_BUILD_EXAMPLES=ON
cmake --build build
./build/example
```

### Build and run tests

```bash
cmake -S . -B build -DHTTPCLIENT_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Notes:

- `HTTPCLIENT_BUILD_EXAMPLES` controls only `examples/example.cpp`.
- CMake resolves `libcurl` via `find_package(CURL 8.10.0 REQUIRED)`. Pass `-DCMAKE_PREFIX_PATH=<curl-prefix>` if your libcurl >= 8.10.0 installation is in a non-standard prefix.

## Integrate In Your Project

### Option 1: `add_subdirectory`

```cmake
add_subdirectory(path/to/HttpClient)
target_link_libraries(your_target PRIVATE HttpClient::HttpClient)
```

### Option 2: CMake `FetchContent`

```cmake
include(FetchContent)

FetchContent_Declare(
  HttpClient
  GIT_REPOSITORY https://github.com/lzqlzzq/HttpClient.git
  GIT_TAG main
)
FetchContent_MakeAvailable(HttpClient)

target_link_libraries(your_target PRIVATE HttpClient::HttpClient)
```

### Option 3: Installed package (`find_package`)

```cmake
find_package(HttpClient REQUIRED)
target_link_libraries(your_target PRIVATE HttpClient::HttpClient)
```

## Usage

### Request concurrency and connection caching

`maxConcurrentRequests` limits admitted requests (default 12), independently of
`maxConnections`, the libcurl connection cache size (default 24).
`send_request` blocks when all request slots are occupied until an active transfer
finishes, pauses, or enters retry backoff.
`maxHostConnections` and `maxTotalConnections` limit active connections, not
requests; zero means unlimited for these two libcurl settings.
Both client constructors use the same defaults. Settings must outlive the client.

```cpp
http_client::HttpClientSettings settings;
settings.maxConcurrentRequests = 6;
settings.maxConnections = 24;
settings.maxHostConnections = 8;
settings.maxTotalConnections = 24;
http_client::HttpClient client(settings);
```

Migration: custom clients previously also used `maxConnections` as their request
limit. Set `maxConcurrentRequests` explicitly to preserve that concurrency while
sizing the connection cache separately. Rebuild dependents after updating the
library because the settings layout changes.

### Blocking request (`HttpTransfer`)

```cpp
#include "httpclient/HttpClient.hpp"

int main() {
    http_client::HttpRequest req;
    req.url = "https://httpbin.org/get";
    req.methodName = "GET";

    http_client::HttpTransfer transfer(req);
    transfer.perform_blocking();

    const auto& resp = transfer.getResponse();
    // resp.status / resp.headers / resp.body / resp.error
}
```

### Async request (`HttpClient`)

```cpp
#include "httpclient/HttpClient.hpp"

auto& client = http_client::HttpClient::getDefault();

http_client::HttpRequest req;
req.url = "https://httpbin.org/get";
req.methodName = "GET";

auto state = client.send_request(req);
auto resp = state->future.get();
```

Static convenience API:

```cpp
auto resp = http_client::HttpClient::Request(req);
```

### Cancel / pause / resume

`pause()` and `resume()` are processed asynchronously on the worker thread.
Wait until `get_state()` transitions from `Pause` to `Paused` before calling `resume()`.
Calling `cancel()` rejects `future.get()` with `std::runtime_error`.

```cpp
auto state = http_client::HttpClient::SendRequest(req);
state->pause();
while (state->get_state() == http_client::HttpClient::TransferState::Pause) {
    std::this_thread::yield();
}
state->resume();
// state->cancel();
auto resp = state->future.get();
```

### Retry policy

```cpp
#include "httpclient/HttpClient.hpp"
#include "httpclient/RetryStrategies.hpp"

http_client::RetryPolicy retry;
retry.maxRetries = 3;
retry.totalTimeout = 30.0f;
retry.shouldRetry = http_client::retry::httpStatusCondition({500, 502, 503, 504});
retry.getNextRetryTime = http_client::retry::exponentialBackoff(1.0, 10.0, 2.0, 0.2);

auto resp = http_client::HttpClient::Request(req, http_client::RequestPolicy(), retry);
```

Default `RetryPolicy()`:

- `maxRetries = 3`
- `totalTimeout = 0` (unbounded total time)
- `shouldRetry = retry::defaultCondition()`
- `getNextRetryTime = retry::exponentialBackoff()`

## API Summary

### `HttpRequest`

- `url`
- `methodName` (e.g. `GET`, `POST`, `PATCH`, `PUT`, `DELETE`, `HEAD`)
- `headers`
- `body`

### `RequestPolicy`

- `timeout` (seconds)
- `connTimeout` (seconds)
- `lowSpeedLimit`, `lowSpeedTime`
- `sendSpeedLimit`, `recvSpeedLimit`
- `curlBufferSize`

### `HttpResponse`

- `status`
- `headers`
- `body`
- `error` (curl error buffer)
- `transferInfo` (timing breakdown)

### `HttpClient::TransferState`

- `future`
- `pause()`, `resume()`, `cancel()`
- `get_state()`
- `hasRetry()`, `getAttempt()`, `getRetryContext()`

State values:

- `Pending`, `Ongoing`, `Completed`, `Pause`, `Paused`, `Resume`, `Failed`, `Cancel`

### Retry helpers (`namespace http_client::retry`)

Conditions:

- `defaultCondition()`
- `httpStatusCondition(codes)`
- `anyOf(...)`
- `allOf(...)`

Backoff:

- `exponentialBackoff(baseDelay, maxDelay, multiplier, jitterFactor)`
- `linearBackoff(initialDelay, increment, maxDelay)`
- `fixedDelay(delay)`
- `immediate()`
- `maxOf(...)`
- `minOf(...)`

## Runtime Notes

- Set `HTTPCLIENT_CURL_VERBOSE=1` to enable libcurl verbose output for requests.
- `HttpClientSettings` can be subclassed to override curl easy/multi options.
- If you construct `HttpClient` with a custom `HttpClientSettings` reference, ensure the settings object outlives the client.
- `examples/example.cpp` requires internet access (`https://httpbin.org`).

## License

See [LICENSE](LICENSE).
