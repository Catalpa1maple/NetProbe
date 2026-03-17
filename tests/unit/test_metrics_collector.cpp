#include <gtest/gtest.h>
#include "netprobe/metrics_collector.hpp"
#include "netprobe/core/types.hpp"
#include <thread>
#include <vector>
#include <filesystem>
#include <fstream>

namespace netprobe::test {

using namespace std::chrono_literals;

class MetricsCollectorTest : public ::testing::Test {
protected:
    MetricsCollector collector;
};

// ---------------------------------------------------------------------------
// Latency tests
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, InitialSnapshotHasZeroSamples) {
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.latency.sampleCount, 0u);
    EXPECT_EQ(snap.latency.min, std::chrono::microseconds::zero());
}

TEST_F(MetricsCollectorTest, SingleLatencySampleSetsAllStats) {
    collector.recordLatency(500us);
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.latency.sampleCount, 1u);
    EXPECT_EQ(snap.latency.min, 500us);
    EXPECT_EQ(snap.latency.max, 500us);
    EXPECT_EQ(snap.latency.average, 500us);
    EXPECT_EQ(snap.latency.p95, 500us);
    EXPECT_EQ(snap.latency.p99, 500us);
}

TEST_F(MetricsCollectorTest, MultipleLatencySamplesComputeCorrectStats) {
    for (int i = 1; i <= 5; ++i) {
        collector.recordLatency(std::chrono::microseconds(i * 100));
    }
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.latency.sampleCount, 5u);
    EXPECT_EQ(snap.latency.min, 100us);
    EXPECT_EQ(snap.latency.max, 500us);
    EXPECT_EQ(snap.latency.average, 300us);
}

TEST_F(MetricsCollectorTest, LatencyPercentilesAreMonotonicallyNonDecreasing) {
    for (int i = 1; i <= 100; ++i) {
        collector.recordLatency(std::chrono::microseconds(i));
    }
    auto snap = collector.getSnapshot();
    EXPECT_LE(snap.latency.min, snap.latency.p95);
    EXPECT_LE(snap.latency.p95, snap.latency.p99);
    EXPECT_LE(snap.latency.p99, snap.latency.max);
}

TEST_F(MetricsCollectorTest, P99IsHigherThanP95ForSkewedData) {
    // 94 samples at 1µs, 5 at 500µs, 1 at 1000µs (100 total)
    // p95 = index 94 (0-based) = 500µs, p99 = index 98 = 500µs... use clearer split:
    // 90 at 1µs, 5 at 100µs, 5 at 1000µs
    // sorted: [1]*90, [100]*5, [1000]*5
    // p95 = ceil(0.95*100)-1 = 94 → 100µs
    // p99 = ceil(0.99*100)-1 = 98 → 1000µs
    for (int i = 0; i < 90; ++i) collector.recordLatency(1us);
    for (int i = 0; i < 5; ++i)  collector.recordLatency(100us);
    for (int i = 0; i < 5; ++i)  collector.recordLatency(1000us);
    auto snap = collector.getSnapshot();
    EXPECT_LT(snap.latency.p95, snap.latency.p99);
}

// ---------------------------------------------------------------------------
// Throughput tests
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, InitialThroughputIsZero) {
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.throughput.totalBytes, 0u);
    EXPECT_EQ(snap.throughput.totalPackets, 0u);
    EXPECT_DOUBLE_EQ(snap.throughput.bytesPerSecond, 0.0);
    EXPECT_DOUBLE_EQ(snap.throughput.packetsPerSecond, 0.0);
}

TEST_F(MetricsCollectorTest, ThroughputAccumulatesTotals) {
    collector.recordThroughput(1024, 100ms);
    collector.recordThroughput(2048, 200ms);
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.throughput.totalBytes, 3072u);
    EXPECT_EQ(snap.throughput.totalPackets, 2u);
}

TEST_F(MetricsCollectorTest, ThroughputRateIsCalculatedCorrectly) {
    collector.recordThroughput(1000, 1000ms);
    auto snap = collector.getSnapshot();
    EXPECT_NEAR(snap.throughput.bytesPerSecond, 1000.0, 0.01);
    EXPECT_NEAR(snap.throughput.packetsPerSecond, 1.0, 0.001);
}

TEST_F(MetricsCollectorTest, ThroughputRateAveragesAcrossMultipleCalls) {
    collector.recordThroughput(500, 500ms);
    collector.recordThroughput(500, 500ms);
    auto snap = collector.getSnapshot();
    EXPECT_NEAR(snap.throughput.bytesPerSecond, 1000.0, 0.01);
}

// ---------------------------------------------------------------------------
// Error tracking tests
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, InitialErrorCountsAreEmpty) {
    auto snap = collector.getSnapshot();
    EXPECT_TRUE(snap.errorCounts.empty());
}

TEST_F(MetricsCollectorTest, RecordErrorIncrementsCount) {
    collector.recordError("timeout");
    collector.recordError("timeout");
    collector.recordError("connection_refused");
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.errorCounts.at("timeout"), 2u);
    EXPECT_EQ(snap.errorCounts.at("connection_refused"), 1u);
}

TEST_F(MetricsCollectorTest, DifferentErrorTypesTrackedSeparately) {
    collector.recordError("type_a");
    collector.recordError("type_b");
    collector.recordError("type_a");
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.errorCounts.size(), 2u);
    EXPECT_EQ(snap.errorCounts.at("type_a"), 2u);
    EXPECT_EQ(snap.errorCounts.at("type_b"), 1u);
}

// ---------------------------------------------------------------------------
// Reset tests
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, ResetClearsAllMetrics) {
    collector.recordLatency(100us);
    collector.recordThroughput(512, 100ms);
    collector.recordError("err");
    collector.reset();
    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.latency.sampleCount, 0u);
    EXPECT_EQ(snap.throughput.totalBytes, 0u);
    EXPECT_TRUE(snap.errorCounts.empty());
}

// ---------------------------------------------------------------------------
// Snapshot timestamp test
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, SnapshotTimestampIsRecent) {
    auto before = std::chrono::system_clock::now();
    auto snap = collector.getSnapshot();
    auto after = std::chrono::system_clock::now();
    EXPECT_GE(snap.timestamp, before);
    EXPECT_LE(snap.timestamp, after);
}

// ---------------------------------------------------------------------------
// Export tests
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, ExportJsonCreatesFile) {
    collector.recordLatency(200us);
    collector.recordThroughput(1024, 500ms);
    collector.recordError("test_error");

    const auto path = std::filesystem::temp_directory_path() / "metrics_test.json";
    auto result = collector.exportToFile(path, core::MetricsFormat::JSON);

    ASSERT_TRUE(result.has_value()) << result.error().message;
    ASSERT_TRUE(std::filesystem::exists(path));

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("latency"), std::string::npos);
    EXPECT_NE(content.find("throughput"), std::string::npos);
    EXPECT_NE(content.find("errors"), std::string::npos);

    std::filesystem::remove(path);
}

TEST_F(MetricsCollectorTest, ExportCsvCreatesFile) {
    collector.recordLatency(300us);
    collector.recordThroughput(2048, 1000ms);

    const auto path = std::filesystem::temp_directory_path() / "metrics_test.csv";
    auto result = collector.exportToFile(path, core::MetricsFormat::CSV);

    ASSERT_TRUE(result.has_value()) << result.error().message;
    ASSERT_TRUE(std::filesystem::exists(path));

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("latency_min_us"), std::string::npos);
    EXPECT_NE(content.find("throughput_total_bytes"), std::string::npos);

    std::filesystem::remove(path);
}

TEST_F(MetricsCollectorTest, ExportToInvalidPathReturnsError) {
    const auto path = std::filesystem::path("/nonexistent_dir/metrics.json");
    auto result = collector.exportToFile(path, core::MetricsFormat::JSON);
    EXPECT_FALSE(result.has_value());
}

TEST_F(MetricsCollectorTest, ExportJsonContainsAllRequiredFields) {
    collector.recordLatency(100us);
    collector.recordLatency(200us);
    collector.recordThroughput(1000, 1000ms);
    collector.recordError("timeout");

    const auto path = std::filesystem::temp_directory_path() / "metrics_fields.json";
    auto result = collector.exportToFile(path, core::MetricsFormat::JSON);
    ASSERT_TRUE(result.has_value());

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());

    // Latency fields
    EXPECT_NE(content.find("min_us"), std::string::npos);
    EXPECT_NE(content.find("max_us"), std::string::npos);
    EXPECT_NE(content.find("average_us"), std::string::npos);
    EXPECT_NE(content.find("p95_us"), std::string::npos);
    EXPECT_NE(content.find("p99_us"), std::string::npos);
    EXPECT_NE(content.find("sample_count"), std::string::npos);

    // Throughput fields
    EXPECT_NE(content.find("bytes_per_sec"), std::string::npos);
    EXPECT_NE(content.find("packets_per_sec"), std::string::npos);
    EXPECT_NE(content.find("total_bytes"), std::string::npos);
    EXPECT_NE(content.find("total_packets"), std::string::npos);

    // Errors section
    EXPECT_NE(content.find("errors"), std::string::npos);
    EXPECT_NE(content.find("timeout"), std::string::npos);

    std::filesystem::remove(path);
}

TEST_F(MetricsCollectorTest, ExportJsonValuesMatchRecordedData) {
    collector.recordLatency(100us);
    collector.recordLatency(200us);
    collector.recordLatency(300us);
    collector.recordThroughput(2000, 1000ms);
    collector.recordError("conn_error");
    collector.recordError("conn_error");

    const auto path = std::filesystem::temp_directory_path() / "metrics_accuracy.json";
    auto result = collector.exportToFile(path, core::MetricsFormat::JSON);
    ASSERT_TRUE(result.has_value());

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());

    // min=100, max=300, average=200, sample_count=3
    EXPECT_NE(content.find("\"min_us\": 100"), std::string::npos);
    EXPECT_NE(content.find("\"max_us\": 300"), std::string::npos);
    EXPECT_NE(content.find("\"average_us\": 200"), std::string::npos);
    EXPECT_NE(content.find("\"sample_count\": 3"), std::string::npos);

    // total_bytes=2000, total_packets=1
    EXPECT_NE(content.find("\"total_bytes\": 2000"), std::string::npos);
    EXPECT_NE(content.find("\"total_packets\": 1"), std::string::npos);

    // error count=2
    EXPECT_NE(content.find("\"conn_error\": 2"), std::string::npos);

    std::filesystem::remove(path);
}

TEST_F(MetricsCollectorTest, ExportCsvContainsAllRequiredHeaders) {
    collector.recordLatency(150us);
    collector.recordThroughput(512, 500ms);
    collector.recordError("read_error");

    const auto path = std::filesystem::temp_directory_path() / "metrics_headers.csv";
    auto result = collector.exportToFile(path, core::MetricsFormat::CSV);
    ASSERT_TRUE(result.has_value());

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());

    // Latency rows
    EXPECT_NE(content.find("latency_min_us"), std::string::npos);
    EXPECT_NE(content.find("latency_max_us"), std::string::npos);
    EXPECT_NE(content.find("latency_average_us"), std::string::npos);
    EXPECT_NE(content.find("latency_p95_us"), std::string::npos);
    EXPECT_NE(content.find("latency_p99_us"), std::string::npos);
    EXPECT_NE(content.find("latency_samples"), std::string::npos);

    // Throughput rows
    EXPECT_NE(content.find("throughput_bytes_per_sec"), std::string::npos);
    EXPECT_NE(content.find("throughput_packets_per_sec"), std::string::npos);
    EXPECT_NE(content.find("throughput_total_bytes"), std::string::npos);
    EXPECT_NE(content.find("throughput_total_packets"), std::string::npos);

    // Error row
    EXPECT_NE(content.find("error_read_error"), std::string::npos);

    std::filesystem::remove(path);
}

TEST_F(MetricsCollectorTest, ExportCsvValuesMatchRecordedData) {
    collector.recordLatency(400us);
    collector.recordThroughput(3000, 1000ms);

    const auto path = std::filesystem::temp_directory_path() / "metrics_csv_accuracy.csv";
    auto result = collector.exportToFile(path, core::MetricsFormat::CSV);
    ASSERT_TRUE(result.has_value());

    std::ifstream f(path);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());

    // Single sample: min=max=average=p95=p99=400
    EXPECT_NE(content.find("latency_min_us,400"), std::string::npos);
    EXPECT_NE(content.find("latency_max_us,400"), std::string::npos);
    EXPECT_NE(content.find("latency_average_us,400"), std::string::npos);
    EXPECT_NE(content.find("latency_samples,1"), std::string::npos);
    EXPECT_NE(content.find("throughput_total_bytes,3000"), std::string::npos);
    EXPECT_NE(content.find("throughput_total_packets,1"), std::string::npos);

    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// Thread-safety test
// ---------------------------------------------------------------------------

TEST_F(MetricsCollectorTest, ConcurrentRecordingIsThreadSafe) {
    constexpr int kThreads = 8;
    constexpr int kOpsPerThread = 500;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < kOpsPerThread; ++i) {
                collector.recordLatency(std::chrono::microseconds(t * 10 + i));
                collector.recordThroughput(64, std::chrono::milliseconds(10));
                collector.recordError("concurrent_error");
            }
        });
    }

    for (auto& th : threads) th.join();

    auto snap = collector.getSnapshot();
    EXPECT_EQ(snap.latency.sampleCount,
              static_cast<size_t>(kThreads * kOpsPerThread));
    EXPECT_EQ(snap.throughput.totalPackets,
              static_cast<size_t>(kThreads * kOpsPerThread));
    EXPECT_EQ(snap.errorCounts.at("concurrent_error"),
              static_cast<size_t>(kThreads * kOpsPerThread));
}

} // namespace netprobe::test
