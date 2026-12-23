#include "httpclient/ThroughputTracker.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace http_client;
using namespace std::chrono_literals;

static void expectNear(double actual, double expected, const char* label) {
    if (std::fabs(actual - expected) > 1e-6) {
        throw std::runtime_error(std::string(label) + ": expected " +
                                 std::to_string(expected) + ", got " +
                                 std::to_string(actual));
    }
}

static void testZeroWindowRejected() {
    bool threw = false;
    try {
        ThroughputTracker tracker(0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    if (!threw)
        throw std::runtime_error("zero windowSeconds did not throw std::invalid_argument");
}

static void testCumulativeCounter() {
    CumulativeCounter counter;
    if (counter.update(100) != 100)
        throw std::runtime_error("initial delta mismatch");
    if (counter.update(250) != 150)
        throw std::runtime_error("incremental delta mismatch");
    if (counter.update(250) != 0)
        throw std::runtime_error("zero delta mismatch");
    if (counter.update(40) != 40)
        throw std::runtime_error("monotonic reset delta mismatch");
    counter.reset();
    if (counter.update(60) != 60)
        throw std::runtime_error("explicit reset delta mismatch");
}

static void testAverageAndPeakWindow() {
    const ThroughputTracker::TimePoint t0{};
    ThroughputTracker tracker(10, t0 + 5s);
    const auto start = t0 + 5s;

    // Timestamps prior to startedAt must be ignored.
    tracker.record(500, 500, start - 1s);
    expectNear(tracker.uplinkSpeed(start - 1s), 0.0, "pre-start uplink");
    expectNear(tracker.downlinkSpeed(start), 0.0, "initial downlink");

    // Sub-second elapsed window clamps denominator to 1.0s.
    tracker.record(500, 1000, start + 400ms);
    expectNear(tracker.uplinkSpeed(start + 400ms), 500.0, "sub-second uplink");
    expectNear(tracker.downlinkSpeed(start + 400ms), 1000.0, "sub-second downlink");
    // Current active bucket (0) must not count toward completed-bucket peak yet.
    expectNear(tracker.peakUplinkSpeed(start + 400ms), 0.0, "active bucket peak uplink");

    // Partial window (< 10s): divide by elapsedSeconds (2.0s).
    tracker.record(1500, 3000, start + 1200ms);
    expectNear(tracker.uplinkSpeed(start + 2s), 1000.0, "2s partial uplink");
    expectNear(tracker.downlinkSpeed(start + 2s), 2000.0, "2s partial downlink");
    // Bucket 0 (500 / 1000) and Bucket 1 (1500 / 3000) are both completed at t = start + 2s (bucket 2).
    expectNear(tracker.peakUplinkSpeed(start + 2s), 1500.0, "2s peak uplink");
    expectNear(tracker.peakDownlinkSpeed(start + 2s), 3000.0, "2s peak downlink");

    // Full window and expiry: at start + 11.5s, oldest = start + 1.5s, so 400ms and 1200ms expire.
    tracker.record(4000, 8000, start + 3s);
    expectNear(tracker.uplinkSpeed(start + 11500ms), 400.0, "expired window uplink");
    expectNear(tracker.downlinkSpeed(start + 11500ms), 800.0, "expired window downlink");
    expectNear(tracker.peakUplinkSpeed(start + 11500ms), 4000.0, "retained peak uplink");

    // After start + 13s, all samples have expired.
    expectNear(tracker.uplinkSpeed(start + 14s), 0.0, "fully expired uplink");
    expectNear(tracker.peakUplinkSpeed(start + 14s), 0.0, "fully expired peak");
}

static void testSaturatingAddition() {
    const ThroughputTracker::TimePoint t0{};
    ThroughputTracker tracker(2, t0);
    const uint64_t maxVal = std::numeric_limits<uint64_t>::max();
    tracker.record(maxVal - 10, 0, t0 + 100ms);
    tracker.record(100, 0, t0 + 200ms);
    if (!std::isfinite(tracker.uplinkSpeed(t0 + 1s)) || tracker.uplinkSpeed(t0 + 1s) <= 0.0)
        throw std::runtime_error("saturating addition produced non-finite speed");
}

int main() {
    try {
        testZeroWindowRejected();
        testCumulativeCounter();
        testAverageAndPeakWindow();
        testSaturatingAddition();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
