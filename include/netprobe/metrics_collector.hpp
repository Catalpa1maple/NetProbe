#pragma once

#include "netprobe/core/interfaces.hpp"
#include "netprobe/core/types.hpp"
#include <mutex>
#include <shared_mutex>
#include <vector>
#include <algorithm>
#include <atomic>

namespace netprobe {

/**
 * @brief Thread-safe MetricsCollector implementation.
 *
 * Tracks:
 *  - Latency (min, max, average, p95, p99) with microsecond precision
 *  - Throughput (bytes/sec, packets/sec, totals)
 *  - Error counts by type
 *
 * All public methods are thread-safe.
 */
class MetricsCollector : public core::IMetricsCollector {
public:
    MetricsCollector();
    ~MetricsCollector() override = default;

    // Non-copyable, non-movable (mutexes are not movable)
    MetricsCollector(const MetricsCollector&) = delete;
    MetricsCollector& operator=(const MetricsCollector&) = delete;
    MetricsCollector(MetricsCollector&&) = delete;
    MetricsCollector& operator=(MetricsCollector&&) = delete;

    /**
     * @brief Record a latency sample (microsecond precision).
     */
    void recordLatency(std::chrono::microseconds latency) override;

    /**
     * @brief Record a throughput measurement.
     * @param bytes    Number of bytes transferred.
     * @param duration Time taken for the transfer.
     */
    void recordThroughput(size_t bytes, std::chrono::milliseconds duration) override;

    /**
     * @brief Increment the error counter for the given error type.
     */
    void recordError(const std::string& errorType) override;

    /**
     * @brief Return a consistent snapshot of all current metrics.
     *
     * Computes derived statistics (average, p95, p99) at snapshot time
     * to avoid storing them redundantly.
     */
    core::MetricsSnapshot getSnapshot() const override;

    /**
     * @brief Export metrics to a file in the requested format.
     * @param outputPath Destination file path.
     * @param format     JSON or CSV.
     */
    core::expected<void, core::MetricsError> exportToFile(
        const std::filesystem::path& outputPath,
        core::MetricsFormat format) const override;

    /**
     * @brief Reset all collected metrics to their initial state.
     */
    void reset();

private:
    // Latency samples – protected by latencyMutex_
    mutable std::mutex latencyMutex_;
    std::vector<std::chrono::microseconds> latencySamples_;

    // Throughput accumulators – protected by throughputMutex_
    mutable std::mutex throughputMutex_;
    size_t totalBytes_{0};
    size_t totalPackets_{0};
    double totalDurationMs_{0.0};  // sum of all reported durations

    // Error counts – protected by errorMutex_
    mutable std::mutex errorMutex_;
    std::map<std::string, size_t> errorCounts_;

    // Helpers
    core::LatencyMetrics computeLatencyMetrics() const;  // caller holds latencyMutex_
    core::ThroughputMetrics computeThroughputMetrics() const; // caller holds throughputMutex_

    static std::string buildJson(const core::MetricsSnapshot& snap);
    static std::string buildCsv(const core::MetricsSnapshot& snap);
};

} // namespace netprobe
