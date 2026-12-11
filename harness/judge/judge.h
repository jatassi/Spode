// Judge layers 1 and 2: compares a candidate run with a golden by the state
// hashes, the graphics command hashes and the function records of every tick.
// README.md describes the command-line tool.
#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

#include "golden.h"

namespace spode::judge {

// The first state hash that differs.
struct StateDiff {
    std::uint64_t tick = 0;
    std::uint32_t index = 0;  // into state_names
    std::string name;
    std::uint64_t golden = 0, candidate = 0;
};

// The first tick whose FRAME records differ.
struct CommandDiff {
    std::uint64_t tick = 0;
    // The first FRAME field that differs, by its name in the format, or
    // "missing" / "extra" when only the golden / only the candidate has a
    // FRAME in this tick (golden and candidate are then zero).
    std::string field;
    std::uint64_t golden = 0, candidate = 0;
};

// The first CALL record that differs.
struct CallDiff {
    enum class Kind {
        Function,  // another function returned here
        Input,
        Output,
        Missing,  // the candidate's tick has no call at this position
        Extra,    // the golden's tick has no call at this position
    };
    std::uint64_t tick = 0;
    std::size_t index = 0;  // position of the call within its tick
    Kind kind = Kind::Function;
    std::string golden_function, candidate_function;  // empty for the side without a call
    // For Input and Output: the first byte that differs, which is the shorter
    // length when one is a prefix of the other, and both lengths.
    std::size_t offset = 0, golden_size = 0, candidate_size = 0;
};

struct Report {
    // Set when the two runs cannot be compared at all; nothing else is filled.
    std::string error;
    // False when a layer was skipped because one side did not record it.
    bool state_compared = false, commands_compared = false, calls_compared = false;
    std::optional<StateDiff> state;
    std::optional<CommandDiff> commands;
    std::optional<CallDiff> call;

    // The first tick at which state hashes or command hashes differ.
    std::optional<std::uint64_t> first_divergent_tick() const;
    // 0: every compared layer matches. 1: a difference was found.
    // 2: not comparable, or no layer could be compared.
    int exit_code() const;
};

// Compares two runs of one tape. Both must be goldens that encode, such as
// decode returns. The candidate is a golden too, written by whatever ran the
// tape; its recorder string is not compared.
//
// - The tapes must be byte-equal, or the runs are not comparable.
// - State hashes are compared when both sides have some. Their names must
//   then be equal, or the runs are not comparable.
// - Command hashes are compared when both sides have a FRAME in some tick. A
//   tick where only one side has a FRAME is then a difference.
// - Function records are compared when both sides have a CALL in some tick,
//   in order within each tick, by function name (so the two function tables
//   may differ), then input, then output.
//
// Each layer reports its first difference over the whole run. Both files hold
// every record, so the first differing function record is found by reading
// them in order; no re-run is needed to narrow it down.
Report compare(const golden::Golden& golden, const golden::Golden& candidate);

// Writes the report as text, one line per layer and a closing verdict.
void print(const Report& report, std::ostream& out);

// Reads and compares two golden files and prints the report (or why a file
// could not be read). Returns the exit code.
int judge_files(const std::string& golden_path, const std::string& candidate_path, std::ostream& out);

}  // namespace spode::judge
