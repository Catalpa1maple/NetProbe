#include "netprobe/metrics_collector.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <sstream>
#include <iomanip>

namespace netprobe {

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

MetricsCollector::MetricsCollector() {
    latencySamples_.reserve(1024);
}

// ---------------------------------------------------------------------------
// IMetricsCollector interface
// ---------------------------------------------------------------------------

void MetricsCollector::recordLatency(std::chrono::microseconds latency) {
    std::lock_guard lock(latencyMutex_);
    latencySamples_.push_back(latency);
}

void MetricsCollector::recordThroughput(size_t bytes,
                                        std::chrono::milliseconds duration) {
    std::lock_guard lock(throughputMutex_);
    totalBytes_ += bytes;
    ++totalPackets_;
    totalDurationMs_ += static_cast<double>(duration.count());
}

void MetricsCollector::recordError(const std::string& errorType) {
    std::lock_guard lock(errorMutex_);
    ++errorCounts_[errorType];
}

core::MetricsSnapshot MetricsCollector::getSnapshot() const {
    core::MetricsSnapshot snap;
    snap.timestamp = std::chrono::system_clock::now();

    {
        std::lock_guard lock(latencyMutex_);
        snap.latency = computeLatencyMetrics();
    }
    {
        std::lock_guard lock(throughputMutex_);
        snap.throughput = computeThroughputMetrics();
    }
    {
        std::lock_guard lock(errorMutex_);
        snap.errorCounts = errorCounts_;
    }

    return snap;
}

core::expected<void, core::MetricsError>
MetricsCollector::exportToFile(const std::filesystem::path& outputPath,
                               core::MetricsFormat format) const {
    const auto snap = getSnapshot();

    std::string content;
    switch (format) {
        case core::MetricsFormat::JSON:
            content = buildJson(snap);
            break;
        case core::MetricsFormat::CSV:
            content = buildCsv(snap);
            break;
        default:
            return core::unexpected(core::MetricsError{
                .code = core::MetricsErrorCode::INVALID_FORMAT,
                .message = "Unsupported metrics format"
            });
    }

    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return core::unexpected(core::MetricsError{
            .code = core::MetricsErrorCode::FILE_WRITE_ERROR,
            .message = "Cannot open output file: " + outputPath.string()
        });
    }
    out << content;
    if (!out.good()) {
        return core::unexpected(core::MetricsError{
            .code = core::MetricsErrorCode::FILE_WRITE_ERROR,
            .message = "Write error for file: " + outputPath.string()
        });
    }
    return {};
}

void MetricsCollector::reset() {
    {
        std::lock_guard lock(latencyMutex_);
        latencySamples_.clear();
    }
    {
        std::lock_guard lock(throughputMutex_);
        totalBytes_ = 0;
        totalPackets_ = 0;
        totalDurationMs_ = 0.0;
    }
    {
        std::lock_guard lock(errorMutex_);
        errorCounts_.clear();
    }
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

core::LatencyMetrics MetricsCollector::computeLatencyMetrics() const {
    // Caller must hold latencyMutex_
    core::LatencyMetrics m;
    if (latencySamples_.empty()) {
        m.min = std::chrono::microseconds::zero();
        return m;
    }

    m.sampleCount = latencySamples_.size();

    // Sort a copy for percentile computation
    std::vector<std::chrono::microseconds> sorted = latencySamples_;
    std::sort(sorted.begin(), sorted.end());

    m.min = sorted.front();
    m.max = sorted.back();

    // Average
    const auto total = std::accumulate(
        sorted.begin(), sorted.end(),
        std::chrono::microseconds::zero());
    m.average = total / static_cast<long long>(m.sampleCount);

    // Percentiles (nearest-rank method)
    auto percentile = [&](double pct) -> std::chrono::microseconds {
        if (sorted.size() == 1) return sorted[0];
        const size_t idx = static_cast<size_t>(
            std::ceil(pct / 100.0 * static_cast<double>(sorted.size()))) - 1;
        return sorted[std::min(idx, sorted.size() - 1)];
    };

    m.p95 = percentile(95.0);
    m.p99 = percentile(99.0);

    return m;
}

core::ThroughputMetrics MetricsCollector::computeThroughputMetrics() const {
    // Caller must hold throughputMutex_
    core::ThroughputMetrics t;
    t.totalBytes = totalBytes_;
    t.totalPackets = totalPackets_;

    if (totalDurationMs_ > 0.0) {
        const double durationSec = totalDurationMs_ / 1000.0;
        t.bytesPerSecond = static_cast<double>(totalBytes_) / durationSec;
        t.packetsPerSecond = static_cast<double>(totalPackets_) / durationSec;
    }

    return t;
}

// ---------------------------------------------------------------------------
// Export helpers
// ---------------------------------------------------------------------------

static std::string microsToString(std::chrono::microseconds us) {
    return std::to_string(us.count());
}

std::string MetricsCollector::buildJson(const core::MetricsSnapshot& snap) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(3);
    o << "{\n";
    o << "  \"latency\": {\n";
    o << "    \"min_us\": "     << microsToString(snap.latency.min)     << ",\n";
    o << "    \"max_us\": "     << microsToString(snap.latency.max)     << ",\n";
    o << "    \"average_us\": " << microsToString(snap.latency.average) << ",\n";
    o << "    \"p95_us\": "     << microsToString(snap.latency.p95)     << ",\n";
    o << "    \"p99_us\": "     << microsToString(snap.latency.p99)     << ",\n";
    o << "    \"sample_count\": " << snap.latency.sampleCount           << "\n";
    o << "  },\n";
    o << "  \"throughput\": {\n";
    o << "    \"bytes_per_sec\": "   << snap.throughput.bytesPerSecond   << ",\n";
    o << "    \"packets_per_sec\": " << snap.throughput.packetsPerSecond << ",\n";
    o << "    \"total_bytes\": "     << snap.throughput.totalBytes       << ",\n";
    o << "    \"total_packets\": "   << snap.throughput.totalPackets     << "\n";
    o << "  },\n";
    o << "  \"errors\": {\n";
    bool first = true;
    for (const auto& [type, count] : snap.errorCounts) {
        if (!first) o << ",\n";
        o << "    \"" << type << "\": " << count;
        first = false;
    }
    if (!snap.errorCounts.empty()) o << "\n";
    o << "  }\n";
    o << "}\n";
    return o.str();
}

std::string MetricsCollector::buildCsv(const core::MetricsSnapshot& snap) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(3);

    // Latency section
    o << "metric,value\n";
    o << "latency_min_us,"     << snap.latency.min.count()     << "\n";
    o << "latency_max_us,"     << snap.latency.max.count()     << "\n";
    o << "latency_average_us," << snap.latency.average.count() << "\n";
    o << "latency_p95_us,"     << snap.latency.p95.count()     << "\n";
    o << "latency_p99_us,"     << snap.latency.p99.count()     << "\n";
    o << "latency_samples,"    << snap.latency.sampleCount     << "\n";

    // Throughput section
    o << "throughput_bytes_per_sec,"   << snap.throughput.bytesPerSecond   << "\n";
    o << "throughput_packets_per_sec," << snap.throughput.packetsPerSecond << "\n";
    o << "throughput_total_bytes,"     << snap.throughput.totalBytes       << "\n";
    o << "throughput_total_packets,"   << snap.throughput.totalPackets     << "\n";

    // Error section
    for (const auto& [type, count] : snap.errorCounts) {
        o << "error_" << type << "," << count << "\n";
    }

    return o.str();
}

} // namespace netprobe
