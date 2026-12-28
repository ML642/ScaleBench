#include "Strategy.hpp"

#include <algorithm>
#include <numeric>
#include <random>
#include <vector>
#include <stdexcept>

namespace scalebench {
namespace {

class RoundRobin final : public ILoadBalancingStrategy {
    std::size_t next_ = 0;
public:
    std::size_t choose(std::span<const unsigned> active) override {
        return next_++ % active.size();
    }
};

// Rotate ties so an idle cluster does not always select replica zero.
class LowestScore : public ILoadBalancingStrategy {
    std::size_t next_ = 0;
protected:
    std::size_t lowest(std::size_t n, auto score) {
        auto best = next_ % n;
        for (std::size_t offset = 1; offset < n; ++offset) {
            const auto i = (next_ + offset) % n;
            if (score(i) < score(best)) best = i;
        }
        next_ = best + 1;
        return best;
    }
};

class LeastRequests final : public LowestScore {
    std::size_t choose(std::span<const unsigned> active) override {
        return lowest(active.size(), [&](auto i) { return active[i]; });
    }
};

class Random final : public ILoadBalancingStrategy {
    std::mt19937 random_;
public:
    explicit Random(unsigned seed) : random_(seed) {}

    std::size_t choose(std::span<const unsigned> active) override {
        return std::uniform_int_distribution<std::size_t>(0, active.size() - 1)(random_);
    }
};

class Shuffle final : public ILoadBalancingStrategy {
    std::mt19937 random_;
    std::vector<std::size_t> order_;
    std::size_t next_ = 0;
public:
    explicit Shuffle(unsigned seed) : random_(seed) {}

    std::size_t choose(std::span<const unsigned> active) override {
        if (order_.size() != active.size() || next_ == order_.size()) {
            order_.resize(active.size());
            std::iota(order_.begin(), order_.end(), 0);
            std::shuffle(order_.begin(), order_.end(), random_);
            next_ = 0;
        }
        return order_[next_++];
    }
};

class LatencyEwma final : public LowestScore {
    std::vector<double> latency_;
    std::size_t sent_ = 0;
    std::size_t probe_ = 0;
public:
    void observe(std::size_t replica, double ms) override {
        double& previous = latency_.at(replica);
        ms = std::max(ms, 0.001);
        previous = previous == 0 ? ms : 0.8 * previous + 0.2 * ms;
    }

    std::size_t choose(std::span<const unsigned> active) override {
        const auto n = active.size();
        latency_.resize(n);
        // Sample each replica, then periodically recheck slow ones for recovery.
        const auto sequence = sent_++;
        if (sequence < n) return sequence;
        if ((sequence - n + 1) % 16 == 0) return probe_++ % n;
        const double fallback = *std::max_element(latency_.begin(), latency_.end());
        if (fallback == 0) return lowest(n, [&](auto i) { return active[i]; });
        return lowest(n, [&](auto i) {
            return (active[i] + 1.0) * (latency_[i] > 0 ? latency_[i] : fallback);
        });
    }
};

// Smooth weighted round robin, optionally restricted to the least loaded replicas.
class Weighted final : public ILoadBalancingStrategy {
    std::vector<unsigned> weights_;
    std::vector<long long> credit_;
    bool least_;

public:
    Weighted(std::span<const unsigned> weights, bool least)
        : weights_(weights.begin(), weights.end()), credit_(weights.size()), least_(least) {
        if (weights.empty() || std::any_of(weights.begin(), weights.end(),
                [](unsigned w) { return w == 0 || w > 1000; }))
            throw std::invalid_argument("Expected replica weights in 1..1000");
    }

    std::size_t choose(std::span<const unsigned> active) override {
        if (weights_.size() != active.size())
            throw std::invalid_argument("Expected one weight per replica");

        // Compare active / weight exactly, without floating-point ties.
        auto load = [&](std::size_t i, std::size_t j) {
            return static_cast<long long>(active[i]) * weights_[j];
        };
        std::size_t first = 0;
        if (least_) {
            for (std::size_t i = 1; i < active.size(); ++i)
                if (load(i, first) < load(first, i)) first = i;
        }

        auto best = first;
        long long total = 0;
        for (std::size_t i = 0; i < active.size(); ++i) {
            if (least_ && load(i, first) != load(first, i)) continue;
            total += weights_[i];
            credit_[i] += weights_[i];
            if (credit_[i] > credit_[best]) best = i;
        }
        credit_[best] -= total;
        return best;
    }
};

class PowerOfTwo final : public ILoadBalancingStrategy {
    std::mt19937 random_;
public:
    explicit PowerOfTwo(unsigned seed) : random_(seed) {}

    std::size_t choose(std::span<const unsigned> active) override {
        if (active.size() == 1) return 0;
        using Pick = std::uniform_int_distribution<std::size_t>;
        auto a = Pick(0, active.size() - 1)(random_);
        auto b = Pick(0, active.size() - 2)(random_);
        if (b >= a) ++b;
        return active[a] <= active[b] ? a : b;
    }
};

}

std::unique_ptr<ILoadBalancingStrategy> make_strategy(
    Strategy strategy, unsigned seed, std::span<const unsigned> weights) {
    switch (strategy) {
        case Strategy::Random: return std::make_unique<Random>(seed);
        case Strategy::Shuffle: return std::make_unique<Shuffle>(seed);
        case Strategy::LatencyEwma: return std::make_unique<LatencyEwma>();
        case Strategy::WeightedRoundRobin: return std::make_unique<Weighted>(weights, false);
        case Strategy::WeightedLeastRequests: return std::make_unique<Weighted>(weights, true);
        case Strategy::RoundRobin: return std::make_unique<RoundRobin>();
        case Strategy::LeastRequests: return std::make_unique<LeastRequests>();
        case Strategy::PowerOfTwo: return std::make_unique<PowerOfTwo>(seed);
    }
    throw std::invalid_argument("Unknown strategy");
}

}
