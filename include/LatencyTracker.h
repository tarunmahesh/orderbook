#pragma once
#include <chrono>
#include <vector>
#include <algorithm>
#include <numeric>
#include <iostream>
#include <iomanip>
#include <string>

class LatencyTracker {
public:
    explicit LatencyTracker(std::string name, size_t reserve = 100000)
        : name_(std::move(name)) {
        samples_.reserve(reserve);
    }

    struct ScopedTimer {
        LatencyTracker& tracker;
        std::chrono::high_resolution_clock::time_point start;

        explicit ScopedTimer(LatencyTracker& t)
            : tracker(t), start(std::chrono::high_resolution_clock::now()) {}

        ~ScopedTimer() {
            auto end = std::chrono::high_resolution_clock::now();
            auto ns  = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            tracker.record(static_cast<double>(ns));
        }
    };

    ScopedTimer measure() { return ScopedTimer(*this); }
    void record(double ns) { samples_.push_back(ns); }

    void report() const {
        if (samples_.empty()) { std::cout << name_ << ": no data\n"; return; }

        std::vector<double> sorted = samples_;
        std::sort(sorted.begin(), sorted.end());

        double mean = std::accumulate(sorted.begin(), sorted.end(), 0.0) / sorted.size();
        double p50  = sorted[sorted.size() * 50  / 100];
        double p90  = sorted[sorted.size() * 90  / 100];
        double p99  = sorted[sorted.size() * 99  / 100];
        double p999 = sorted[sorted.size() * 999 / 1000];
        double min  = sorted.front();
        double max  = sorted.back();

        std::cout << "\n-- Latency: " << name_ << " (" << sorted.size() << " samples) --\n"
                  << std::fixed << std::setprecision(1)
                  << "  min:   " << min   << " ns\n"
                  << "  mean:  " << mean  << " ns\n"
                  << "  p50:   " << p50   << " ns\n"
                  << "  p90:   " << p90   << " ns\n"
                  << "  p99:   " << p99   << " ns\n"
                  << "  p99.9: " << p999  << " ns\n"
                  << "  max:   " << max   << " ns\n";
    }

    size_t count() const { return samples_.size(); }

private:
    std::string          name_;
    std::vector<double>  samples_;
};
