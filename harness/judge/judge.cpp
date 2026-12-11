#include "judge.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <sstream>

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

std::string hex(std::uint64_t v) {
    std::ostringstream s;
    s << "0x" << std::hex << std::setw(16) << std::setfill('0') << v;
    return s.str();
}

bool read_golden(const std::string& path, const char* role, Golden& out, std::ostream& log) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        log << "error: cannot open " << role << " file\n";
        return false;
    }
    Bytes bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string error;
    if (!golden::decode(bytes.data(), bytes.size(), out, error)) {
        log << "error: " << role << " is not a valid golden: " << error << "\n";
        return false;
    }
    return true;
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

void print(const Report& r, std::ostream& out) {
    if (!r.error.empty()) {
        out << "error: " << r.error << "\n";
        return;
    }
    out << "state: ";
    if (!r.state_compared) {
        out << "skipped, not recorded on both sides\n";
    } else if (!r.state) {
        out << "match\n";
    } else {
        out << "first difference at tick " << r.state->tick << ": \"" << r.state->name << "\" (hash "
            << r.state->index << ") golden " << hex(r.state->golden) << " candidate " << hex(r.state->candidate)
            << "\n";
    }
    out << "commands: ";
    if (!r.commands_compared) {
        out << "skipped, not recorded on both sides\n";
    } else if (!r.commands) {
        out << "match\n";
    } else if (r.commands->field == "missing") {
        out << "first difference at tick " << r.commands->tick << ": the candidate has no FRAME\n";
    } else if (r.commands->field == "extra") {
        out << "first difference at tick " << r.commands->tick << ": only the candidate has a FRAME\n";
    } else {
        const bool is_hash = r.commands->field.ends_with("_hash");
        out << "first difference at tick " << r.commands->tick << ": " << r.commands->field << " golden ";
        if (is_hash) {
            out << hex(r.commands->golden) << " candidate " << hex(r.commands->candidate) << "\n";
        } else {
            out << r.commands->golden << " candidate " << r.commands->candidate << "\n";
        }
    }
    out << "calls: ";
    if (!r.calls_compared) {
        out << "skipped, not recorded on both sides\n";
    } else if (!r.call) {
        out << "match\n";
    } else {
        const CallDiff& d = *r.call;
        out << "first difference at tick " << d.tick << ", call " << d.index << ": ";
        switch (d.kind) {
            case CallDiff::Kind::Function:
                out << "golden called \"" << d.golden_function << "\", candidate called \"" << d.candidate_function
                    << "\"\n";
                break;
            case CallDiff::Kind::Missing:
                out << "golden called \"" << d.golden_function << "\", candidate has no more calls in this tick\n";
                break;
            case CallDiff::Kind::Extra:
                out << "candidate called \"" << d.candidate_function << "\", golden has no more calls in this tick\n";
                break;
            case CallDiff::Kind::Input:
            case CallDiff::Kind::Output:
                out << "\"" << d.golden_function << "\" " << (d.kind == CallDiff::Kind::Input ? "input" : "output")
                    << " differs at byte " << d.offset << " (golden " << d.golden_size << " bytes, candidate "
                    << d.candidate_size << " bytes)\n";
                break;
        }
    }
    if (r.exit_code() == 0) {
        out << "verdict: match\n";
    } else if (r.exit_code() == 2) {
        out << "verdict: nothing to compare, no layer is recorded on both sides\n";
    } else if (auto tick = r.first_divergent_tick()) {
        out << "verdict: diverged, first at tick " << *tick << "\n";
    } else {
        out << "verdict: diverged, in function records only\n";
    }
}

int judge_files(const std::string& golden_path, const std::string& candidate_path, std::ostream& out) {
    Golden g, c;
    if (!read_golden(golden_path, "golden", g, out) || !read_golden(candidate_path, "candidate", c, out)) return 2;
    Report r = compare(g, c);
    print(r, out);
    return r.exit_code();
}

}  // namespace spode::judge
