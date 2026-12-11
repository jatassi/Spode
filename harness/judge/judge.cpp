#include "judge.h"

#include <algorithm>

namespace spode::judge {

using golden::Bytes;
using golden::Golden;

namespace {

bool has_frames(const Golden& g) {
    return std::any_of(g.ticks.begin(), g.ticks.end(), [](const golden::Tick& t) { return t.frame.has_value(); });
}

bool has_calls(const Golden& g) {
    return std::any_of(g.ticks.begin(), g.ticks.end(), [](const golden::Tick& t) { return !t.calls.empty(); });
}

std::optional<StateDiff> first_state_diff(const Golden& g, const Golden& c) {
    for (std::size_t t = 0; t < g.ticks.size(); ++t) {
        for (std::size_t i = 0; i < g.state_names.size(); ++i) {
            std::uint64_t a = g.ticks[t].state[i], b = c.ticks[t].state[i];
            if (a != b) return StateDiff{t, static_cast<std::uint32_t>(i), g.state_names[i], a, b};
        }
    }
    return std::nullopt;
}

std::optional<CommandDiff> first_command_diff(const Golden& g, const Golden& c) {
    for (std::size_t t = 0; t < g.ticks.size(); ++t) {
        const auto& a = g.ticks[t].frame;
        const auto& b = c.ticks[t].frame;
        if (!a && !b) continue;
        if (!b) return CommandDiff{t, "missing", 0, 0};
        if (!a) return CommandDiff{t, "extra", 0, 0};
        const struct {
            const char* name;
            std::uint64_t golden, candidate;
        } fields[] = {
            {"calls", a->calls, b->calls},
            {"draws", a->draws, b->draws},
            {"writes", a->writes, b->writes},
            {"bytes", a->bytes, b->bytes},
            {"shape_hash", a->shape_hash, b->shape_hash},
            {"call_hash", a->call_hash, b->call_hash},
            {"data_hash", a->data_hash, b->data_hash},
        };
        for (const auto& f : fields)
            if (f.golden != f.candidate) return CommandDiff{t, f.name, f.golden, f.candidate};
    }
    return std::nullopt;
}

// Fills offset and sizes; returns false when the two are equal.
bool bytes_differ(const Bytes& a, const Bytes& b, CallDiff& d) {
    if (a == b) return false;
    d.offset = static_cast<std::size_t>(std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first - a.begin());
    d.golden_size = a.size();
    d.candidate_size = b.size();
    return true;
}

std::optional<CallDiff> first_call_diff(const Golden& g, const Golden& c) {
    for (std::size_t t = 0; t < g.ticks.size(); ++t) {
        const auto& a = g.ticks[t].calls;
        const auto& b = c.ticks[t].calls;
        for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
            CallDiff d;
            d.tick = t;
            d.index = i;
            if (i < a.size()) d.golden_function = g.functions[a[i].function];
            if (i < b.size()) d.candidate_function = c.functions[b[i].function];
            if (i >= b.size()) {
                d.kind = CallDiff::Kind::Missing;
            } else if (i >= a.size()) {
                d.kind = CallDiff::Kind::Extra;
            } else if (d.golden_function != d.candidate_function) {
                d.kind = CallDiff::Kind::Function;
            } else if (bytes_differ(a[i].input, b[i].input, d)) {
                d.kind = CallDiff::Kind::Input;
            } else if (bytes_differ(a[i].output, b[i].output, d)) {
                d.kind = CallDiff::Kind::Output;
            } else {
                continue;
            }
            return d;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::uint64_t> Report::first_divergent_tick() const {
    if (state && commands) return std::min(state->tick, commands->tick);
    if (state) return state->tick;
    if (commands) return commands->tick;
    return std::nullopt;
}

int Report::exit_code() const {
    if (!error.empty()) return 2;
    if (state || commands || call) return 1;
    return state_compared || commands_compared || calls_compared ? 0 : 2;
}

Report compare(const Golden& g, const Golden& c) {
    Report r;
    // Equal tapes also mean equal numbers of ticks, since a golden has one
    // tick per tape tick.
    if (g.tape != c.tape || g.ticks.size() != c.ticks.size()) {
        r.error = "the candidate ran another tape than the golden";
        return r;
    }
    if (!g.state_names.empty() && !c.state_names.empty()) {
        if (g.state_names != c.state_names) {
            r.error = "the candidate's state hash names differ from the golden's";
            return r;
        }
        r.state_compared = true;
        r.state = first_state_diff(g, c);
    }
    if (has_frames(g) && has_frames(c)) {
        r.commands_compared = true;
        r.commands = first_command_diff(g, c);
    }
    if (has_calls(g) && has_calls(c)) {
        r.calls_compared = true;
        r.call = first_call_diff(g, c);
    }
    return r;
}

}  // namespace spode::judge
