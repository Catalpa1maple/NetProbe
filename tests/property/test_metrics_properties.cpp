/**
 * Property 12: Metrics Collection Accuracy
 * Validates: Requirements 8.1, 8.2, 8.3, 8.4
 *
 * For any network operation performed, the metrics collector should accurately
 * record timing, throughput, and error statistics with microsecond precision
 * for timing measurements.
 *
 * Property 13: Metrics Export Consistency
 * Validates: Requirements 8.6
 *
 * For any collected metrics data, exporting to different formats (JSON, CSV)
 * should preserve all data accuracy and completeness with format-appropriate
 * structure.
 */

#include <gtest/gtest.h>
#include <rapidcheck.h>
#include "netprobe/metrics_collector.hpp"
#include "netprobe/core/types.hpp"

#include <algorithm>
#include <numeric>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace netprobe::test {

using namespace std::chrono_literals;

class MetricsPropertiesTest : public ::testing::Test {};

// ---------------------------------------------------------------------------
// Property 12a: min <= average <= max
// Validates: Requirements 8.2 (microsecond precision timing)
// ---------------------------------------------------------------------------
TEST_F(MetricsPropertiesTest, LatencyMinLessThanOrEqualAverageLessThanOrEqualMax) {
    rc::check(
        "For any latency samples, min <= average <= max",
        [](std::vector<int64_t> rawSamples) {
            RC_PRE(!rawSamples.empty());
            RC_PRE(rawSamples.size() <= 500u);
            for (auto v : rawSamples) {
                RC_PRE(v > 0 && v <= 1'000'000LL);
            }

            MetricsCollector collector;
            for (auto v : rawSamples) {
                collector.recordLatency(std::chrono::microseconds(v));
            }

            auto snap = collector.getSnapshot();
            RC_ASSERT(snap.latency.min <= snap.latency.average);
            RC_ASSERT(snap.latency.average <= snap.latency.max);
        });
}

// ---------------------------------------------------------------------------
// Property 12b: p95 <= p99 <= max
// Validates: Requirements 8.2 (microsecond precision timing)
// ---------------------------------------------------------------------------
TEST_F(MetricsPropertiesTest, LatencyPercentilesMonotonicallyNonDecreasing) {
    rc::check(
        "For any latency samples, p95 <= p99 <= max",
        [](std::vector<int64_t> rawSamples) {
            RC_PRE(!rawSamples.empty());
            RC_PRE(rawSamples.size() <= 500u);
            for (auto v : rawSamples) {
                RC_PRE(v > 0 && v <= 1'000'000LL);
            }

            MetricsCollector collector;
            for (auto v : rawSamples) {
                collector.recordLatency(std::chrono::microseconds(v));
            }

            auto snap = collector.getSnapshot();
            RC_ASSERT(snap.latency.p95 <= snap.latency.p99);
            RC_ASSERT(snap.latency.p99 <= snap.latency.max);
        });
}

// ---------------------------------------------------------------------------
// Property 12c: sample count equals number recorded
// Validates: Requirements 8.1 (packet transmission rates and timing statistics)
// ---------------------------------------------------------------------------
TEST_F(MetricsPropertiesTest, LatencySampleCountMatchesRecordedCount) {
    rc::check(
        "For any latency samples, sampleCount == number recorded",
        [](std::vector<int64_t> rawSamples) {
            RC_PRE(rawSamples.size() <= 500u);
            for (auto v : rawSamples) {
                RC_PRE(v > 0 && v <= 1'000'000LL);
            }

            MetricsCollector collector;
            for (auto v : rawSamples) {
                collector.recordLatency(std::chrono::microseconds(v));
            }

            auto snap = collector.getSnapshot();
            RC_ASSERT(snap.latency.sampleCount == rawSamples.size());
        });
}

// ---------------------------------------------------------------------------
// Property 12d: total bytes and packets are exactly the sum of recorded values
// Validates: Requirements 8.1 (packet transmission rates)
// ---------------------------------------------------------------------------
TEST_F(MetricsPropertiesTest, ThroughputTotalsAreExactSum) {
    rc::check(
        "For any throughput recordings, totalBytes and totalPackets are exact sums",
        [](std::vector<uint32_t> byteCounts) {
            RC_PRE(!byteCounts.empty());
            RC_PRE(byteCounts.size() <= 300u);
            for (auto b : byteCounts) {
                RC_PRE(b > 0u && b <= 65536u);
            }

            MetricsCollector collector;
            size_t expectedBytes = 0;
            for (auto b : byteCounts) {
                collector.recordThroughput(static_cast<size_t>(b), 100ms);
                expectedBytes += b;
            }

            auto snap = collector.getSnapshot();
            RC_ASSERT(snap.throughput.totalBytes == expectedBytes);
            RC_ASSERT(snap.throughput.totalPackets == byteCounts.size());
        });
}

// ---------------------------------------------------------------------------
// Property 12e: each error type count equals the number of times it was recorded
// Validates: Requirements 8.3 (thread pool utilization), 8.4 (resource tracking)
// ---------------------------------------------------------------------------
TEST_F(MetricsPropertiesTest, ErrorCountsAreExactlyTheNumberRecorded) {
    rc::check(
        "For any error recordings, each error type count is exactly the number recorded",
        [](std::vector<uint8_t> errorIndices) {
            RC_PRE(!errorIndices.empty());
            RC_PRE(errorIndices.size() <= 300u);

            const std::vector<std::string> errorTypes = {
                "timeout", "connection_refused", "send_failure", "recv_failure"
            };

            MetricsCollector collector;
            std::map<std::string, size_t> expectedCounts;

            for (auto idx : errorIndices) {
                const auto& type = errorTypes[idx % errorTypes.size()];
                collector.recordError(type);
                ++expectedCounts[type];
            }

            auto snap = collector.getSnapshot();
            for (const auto& [type, count] : expectedCounts) {
                RC_ASSERT(snap.errorCounts.count(type) == 1u);
                RC_ASSERT(snap.errorCounts.at(type) == count);
            }
        });
}

// ===========================================================================
// Property 13: Metrics Export Consistency
// Validates: Requirements 8.6
// ===========================================================================

class MetricsExportConsistencyTest : public ::testing::Test {
protected:
    // Helper: read a temp file into a string, then delete it.
    static std::string readAndRemove(const std::filesystem::path& p) {
        std::ifstream f(p);
        std::string content((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
        std::filesystem::remove(p);
        return content;
    }

    // Helper: count non-overlapping occurrences of needle in haystack.
    static size_t countOccurrences(const std::string& haystack,
                                   const std::string& needle) {
        size_t count = 0;
        size_t pos = 0;
        while ((pos = haystack.find(needle, pos)) != std::string::npos) {
            ++count;
            pos += needle.size();
        }
        return count;
    }

    // Helper: extract the numeric value after a JSON key like "sample_count": N
    static std::optional<size_t> extractJsonSizeT(const std::string& json,
                                                   const std::string& key) {
        const std::string search = "\"" + key + "\": ";
        auto pos = json.find(search);
        if (pos == std::string::npos) return std::nullopt;
        pos += search.size();
        size_t end = pos;
        while (end < json.size() && std::isdigit(static_cast<unsigned char>(json[end])))
            ++end;
        if (end == pos) return std::nullopt;
        return static_cast<size_t>(std::stoull(json.substr(pos, end - pos)));
    }

    // Helper: extract the numeric value from a CSV row like "key,VALUE\n"
    static std::optional<size_t> extractCsvSizeT(const std::string& csv,
                                                  const std::string& key) {
        const std::string search = key + ",";
        auto pos = csv.find(search);
        if (pos == std::string::npos) return std::nullopt;
        pos += search.size();
        size_t end = pos;
        while (end < csv.size() && std::isdigit(static_cast<unsigned char>(csv[end])))
            ++end;
        if (end == pos) return std::nullopt;
        return static_cast<size_t>(std::stoull(csv.substr(pos, end - pos)));
    }
};

// ---------------------------------------------------------------------------
// Property 13a: JSON export contains the exact latency sample count
// Validates: Requirements 8.6
// ---------------------------------------------------------------------------
TEST_F(MetricsExportConsistencyTest, JsonExportContainsExactSampleCount) {
    rc::check(
        "For any latency samples, JSON export contains the exact sample count",
        [](std::vector<int64_t> rawSamples) {
            RC_PRE(rawSamples.size() <= 200u);
            for (auto v : rawSamples) {
                RC_PRE(v > 0 && v <= 1'000'000LL);
            }

            MetricsCollector collector;
            for (auto v : rawSamples) {
                collector.recordLatency(std::chrono::microseconds(v));
            }

            const auto path = std::filesystem::temp_directory_path() /
                              ("prop13a_" + std::to_string(
                                  std::chrono::steady_clock::now().time_since_epoch().count()) +
                               ".json");
            auto result = collector.exportToFile(path, core::MetricsFormat::JSON);
            RC_ASSERT(result.has_value());

            const auto content = readAndRemove(path);
            auto count = extractJsonSizeT(content, "sample_count");
            RC_ASSERT(count.has_value());
            RC_ASSERT(*count == rawSamples.size());
        });
}

// ---------------------------------------------------------------------------
// Property 13b: JSON and CSV export the same total_bytes for any throughput data
// Validates: Requirements 8.6
// ---------------------------------------------------------------------------
TEST_F(MetricsExportConsistencyTest, JsonAndCsvExportSameTotalBytes) {
    rc::check(
        "For any throughput recordings, JSON and CSV export the same total bytes",
        [](std::vector<uint32_t> byteCounts) {
            RC_PRE(!byteCounts.empty());
            RC_PRE(byteCounts.size() <= 200u);
            for (auto b : byteCounts) {
                RC_PRE(b > 0u && b <= 65536u);
            }

            MetricsCollector collector;
            size_t expectedBytes = 0;
            for (auto b : byteCounts) {
                collector.recordThroughput(static_cast<size_t>(b), std::chrono::milliseconds(100));
                expectedBytes += b;
            }

            const auto base = std::filesystem::temp_directory_path();
            const auto ts = std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count());
            const auto jsonPath = base / ("prop13b_" + ts + ".json");
            const auto csvPath  = base / ("prop13b_" + ts + ".csv");

            RC_ASSERT(collector.exportToFile(jsonPath, core::MetricsFormat::JSON).has_value());
            RC_ASSERT(collector.exportToFile(csvPath,  core::MetricsFormat::CSV).has_value());

            const auto jsonContent = readAndRemove(jsonPath);
            const auto csvContent  = readAndRemove(csvPath);

            auto jsonBytes = extractJsonSizeT(jsonContent, "total_bytes");
            auto csvBytes  = extractCsvSizeT(csvContent,  "throughput_total_bytes");

            RC_ASSERT(jsonBytes.has_value());
            RC_ASSERT(csvBytes.has_value());
            RC_ASSERT(*jsonBytes == expectedBytes);
            RC_ASSERT(*csvBytes  == expectedBytes);
            RC_ASSERT(*jsonBytes == *csvBytes);
        });
}

// ---------------------------------------------------------------------------
// Property 13c: JSON and CSV export the same error counts
// Validates: Requirements 8.6
// ---------------------------------------------------------------------------
TEST_F(MetricsExportConsistencyTest, JsonAndCsvExportSameErrorCounts) {
    rc::check(
        "For any error recordings, JSON and CSV export the same error counts",
        [](std::vector<uint8_t> errorIndices) {
            RC_PRE(!errorIndices.empty());
            RC_PRE(errorIndices.size() <= 200u);

            const std::vector<std::string> errorTypes = {
                "timeout", "conn_refused", "send_fail", "recv_fail"
            };

            MetricsCollector collector;
            std::map<std::string, size_t> expectedCounts;
            for (auto idx : errorIndices) {
                const auto& type = errorTypes[idx % errorTypes.size()];
                collector.recordError(type);
                ++expectedCounts[type];
            }

            const auto base = std::filesystem::temp_directory_path();
            const auto ts = std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count());
            const auto jsonPath = base / ("prop13c_" + ts + ".json");
            const auto csvPath  = base / ("prop13c_" + ts + ".csv");

            RC_ASSERT(collector.exportToFile(jsonPath, core::MetricsFormat::JSON).has_value());
            RC_ASSERT(collector.exportToFile(csvPath,  core::MetricsFormat::CSV).has_value());

            const auto jsonContent = readAndRemove(jsonPath);
            const auto csvContent  = readAndRemove(csvPath);

            // Verify each error type count matches in both formats
            for (const auto& [type, count] : expectedCounts) {
                // JSON: "type": COUNT
                const std::string jsonKey = "\"" + type + "\": ";
                auto jsonPos = jsonContent.find(jsonKey);
                RC_ASSERT(jsonPos != std::string::npos);
                auto jsonValStart = jsonPos + jsonKey.size();
                auto jsonValEnd = jsonValStart;
                while (jsonValEnd < jsonContent.size() &&
                       std::isdigit(static_cast<unsigned char>(jsonContent[jsonValEnd])))
                    ++jsonValEnd;
                size_t jsonCount = std::stoull(
                    jsonContent.substr(jsonValStart, jsonValEnd - jsonValStart));

                // CSV: error_type,COUNT
                auto csvBytes = extractCsvSizeT(csvContent, "error_" + type);
                RC_ASSERT(csvBytes.has_value());

                RC_ASSERT(jsonCount == count);
                RC_ASSERT(*csvBytes == count);
                RC_ASSERT(jsonCount == *csvBytes);
            }
        });
}

// ---------------------------------------------------------------------------
// Property 13d: JSON export is valid (contains all expected top-level keys)
// Validates: Requirements 8.6
// ---------------------------------------------------------------------------
TEST_F(MetricsExportConsistencyTest, JsonExportContainsAllExpectedKeys) {
    rc::check(
        "For any metrics data, JSON export contains all expected top-level keys",
        [](std::vector<int64_t> latencies,
           std::vector<uint32_t> byteCounts,
           std::vector<uint8_t> errorIndices) {
            RC_PRE(latencies.size() <= 100u);
            RC_PRE(byteCounts.size() <= 100u);
            RC_PRE(errorIndices.size() <= 100u);
            for (auto v : latencies)   { RC_PRE(v > 0 && v <= 1'000'000LL); }
            for (auto b : byteCounts)  { RC_PRE(b > 0u && b <= 65536u); }

            MetricsCollector collector;
            for (auto v : latencies)
                collector.recordLatency(std::chrono::microseconds(v));
            for (auto b : byteCounts)
                collector.recordThroughput(static_cast<size_t>(b), std::chrono::milliseconds(100));
            for (auto idx : errorIndices)
                collector.recordError(idx % 2 == 0 ? "err_a" : "err_b");

            const auto path = std::filesystem::temp_directory_path() /
                              ("prop13d_" + std::to_string(
                                  std::chrono::steady_clock::now().time_since_epoch().count()) +
                               ".json");
            RC_ASSERT(collector.exportToFile(path, core::MetricsFormat::JSON).has_value());
            const auto content = readAndRemove(path);

            // Top-level sections
            RC_ASSERT(content.find("\"latency\"")    != std::string::npos);
            RC_ASSERT(content.find("\"throughput\"") != std::string::npos);
            RC_ASSERT(content.find("\"errors\"")     != std::string::npos);

            // Latency sub-keys
            RC_ASSERT(content.find("\"min_us\"")      != std::string::npos);
            RC_ASSERT(content.find("\"max_us\"")      != std::string::npos);
            RC_ASSERT(content.find("\"average_us\"")  != std::string::npos);
            RC_ASSERT(content.find("\"p95_us\"")      != std::string::npos);
            RC_ASSERT(content.find("\"p99_us\"")      != std::string::npos);
            RC_ASSERT(content.find("\"sample_count\"") != std::string::npos);

            // Throughput sub-keys
            RC_ASSERT(content.find("\"total_bytes\"")   != std::string::npos);
            RC_ASSERT(content.find("\"total_packets\"") != std::string::npos);
        });
}

// ---------------------------------------------------------------------------
// Property 13e: CSV export has consistent structure (header row + data rows)
// Validates: Requirements 8.6
// ---------------------------------------------------------------------------
TEST_F(MetricsExportConsistencyTest, CsvExportHasConsistentStructure) {
    rc::check(
        "For any metrics data, CSV export has header row and consistent key,value rows",
        [](std::vector<int64_t> latencies, std::vector<uint32_t> byteCounts) {
            RC_PRE(latencies.size() <= 100u);
            RC_PRE(byteCounts.size() <= 100u);
            for (auto v : latencies)  { RC_PRE(v > 0 && v <= 1'000'000LL); }
            for (auto b : byteCounts) { RC_PRE(b > 0u && b <= 65536u); }

            MetricsCollector collector;
            for (auto v : latencies)
                collector.recordLatency(std::chrono::microseconds(v));
            for (auto b : byteCounts)
                collector.recordThroughput(static_cast<size_t>(b), std::chrono::milliseconds(100));

            const auto path = std::filesystem::temp_directory_path() /
                              ("prop13e_" + std::to_string(
                                  std::chrono::steady_clock::now().time_since_epoch().count()) +
                               ".csv");
            RC_ASSERT(collector.exportToFile(path, core::MetricsFormat::CSV).has_value());
            const auto content = readAndRemove(path);

            // Must start with the header row "metric,value"
            RC_ASSERT(content.rfind("metric,value", 0) == 0);

            // Every non-empty line after the header must contain exactly one comma
            std::istringstream stream(content);
            std::string line;
            bool firstLine = true;
            while (std::getline(stream, line)) {
                if (firstLine) { firstLine = false; continue; } // skip header
                if (line.empty()) continue;
                RC_ASSERT(countOccurrences(line, ",") == 1u);
            }
        });
}

} // namespace netprobe::test
