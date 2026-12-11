// Tests for the judge. No golden files are stored in the repository; every
// golden here is built in code from made-up data.
#include "judge.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "tape.h"

using namespace spode::judge;
using spode::golden::Bytes;
using spode::golden::Call;
using spode::golden::Frame;
using spode::golden::Golden;
using Kind = CallDiff::Kind;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

static const std::size_t kTicks = 6;
static const std::size_t kCallsPerTick = 3;

static Bytes tape_with_ticks(std::size_t count, std::uint64_t seed = 7) {
    spode::tape::Tape t;
    t.initial.rng_seed = seed;
    for (std::size_t i = 0; i < count; ++i) t.ticks.push_back({1000, {}});
    Bytes bytes;
    std::string error;
    CHECK(spode::tape::encode(t, bytes, error));
    return bytes;
}

// A run of kTicks ticks, each with two state hashes, three calls and a frame.
// Every value depends on its tick and position, so no two records are alike.
static Golden base_golden() {
    Golden g;
    g.recorder = "test";
    g.tape = tape_with_ticks(kTicks);
    g.state_names = {"rng", "world"};
    g.functions = {"alpha", "beta", "gamma"};
    for (std::size_t t = 0; t < kTicks; ++t) {
        spode::golden::Tick tick;
        tick.state = {100 + t, 200 + t};
        for (std::size_t i = 0; i < kCallsPerTick; ++i) {
            auto b = static_cast<std::uint8_t>(t * 16 + i);
            tick.calls.push_back(Call{static_cast<std::uint32_t>((t + i) % 3), {b, 1, 2}, {b, 3, 4, 5}});
        }
        tick.frame = Frame{static_cast<std::uint32_t>(10 + t), 5, 2, 64, 0x1000 + t, 0x2000 + t, 0x3000 + t};
        g.ticks.push_back(tick);
    }
    return g;
}

static std::string name_of(const Golden& g, std::size_t tick, std::size_t call) {
    return g.functions[g.ticks[tick].calls[call].function];
}

static void test_identical_goldens_pass() {
    Report r = compare(base_golden(), base_golden());
    CHECK(r.error.empty());
    CHECK(r.state_compared && r.commands_compared && r.calls_compared);
    CHECK(!r.state && !r.commands && !r.call);
    CHECK(!r.first_divergent_tick());
    CHECK(r.exit_code() == 0);
}

// The issue's "Done when": alter a golden at a known tick and function and
// the judge names both. Tried at every tick and every call position.
static void test_names_the_altered_tick_and_function() {
    const Golden g = base_golden();
    for (std::size_t t = 0; t < kTicks; ++t) {
        for (std::size_t i = 0; i < kCallsPerTick; ++i) {
            Golden c = g;
            c.ticks[t].calls[i].output[2] ^= 0x40;
            // What a real fault does: everything after it differs as well.
            for (std::size_t later = t; later < kTicks; ++later) {
                c.ticks[later].state[1] ^= 0xBAD;
                c.ticks[later].frame->data_hash ^= 0xBAD;
            }
            for (std::size_t later = t + 1; later < kTicks; ++later) c.ticks[later].calls[0].input[0] ^= 1;

            Report r = compare(g, c);
            CHECK(r.exit_code() == 1);
            CHECK(r.first_divergent_tick() && *r.first_divergent_tick() == t);
            CHECK(r.state && r.state->tick == t && r.state->index == 1 && r.state->name == "world");
            CHECK(r.state && r.state->golden == 200 + t && r.state->candidate == ((200 + t) ^ 0xBAD));
            CHECK(r.commands && r.commands->tick == t && r.commands->field == "data_hash");
            CHECK(r.call && r.call->tick == t && r.call->index == i && r.call->kind == Kind::Output);
            CHECK(r.call && r.call->golden_function == name_of(g, t, i));
            CHECK(r.call && r.call->offset == 2 && r.call->golden_size == 4 && r.call->candidate_size == 4);
        }
    }
}

static void test_each_layer_alone() {
    const Golden g = base_golden();
    {
        Golden c = g;
        c.ticks[3].state[0] += 1;
        c.ticks[4].state[1] += 1;
        Report r = compare(g, c);
        CHECK(r.state && r.state->tick == 3 && r.state->index == 0 && r.state->name == "rng");
        CHECK(!r.commands && !r.call);
        CHECK(r.first_divergent_tick() && *r.first_divergent_tick() == 3);
        CHECK(r.exit_code() == 1);
    }
    {
        Golden c = g;
        c.ticks[2].frame->call_hash += 1;
        c.ticks[2].frame->data_hash += 1;
        c.ticks[5].frame->calls += 1;
        Report r = compare(g, c);
        CHECK(r.commands && r.commands->tick == 2 && r.commands->field == "call_hash");
        CHECK(r.commands && r.commands->golden == 0x2002 && r.commands->candidate == 0x2003);
        CHECK(!r.state && !r.call);
        CHECK(r.first_divergent_tick() && *r.first_divergent_tick() == 2);
        CHECK(r.exit_code() == 1);
    }
    {
        // Function records can differ before any hash does.
        Golden c = g;
        c.ticks[1].calls[2].input.push_back(9);
        c.ticks[4].state[0] += 1;
        Report r = compare(g, c);
        CHECK(r.call && r.call->tick == 1 && r.call->index == 2 && r.call->kind == Kind::Input);
        CHECK(r.call && r.call->offset == 3 && r.call->golden_size == 3 && r.call->candidate_size == 4);
        CHECK(r.first_divergent_tick() && *r.first_divergent_tick() == 4);
    }
    {
        Golden c = g;
        c.ticks[1].calls[1].input[0] ^= 1;
        Report r = compare(g, c);
        CHECK(r.call && !r.state && !r.commands);
        CHECK(!r.first_divergent_tick());
        CHECK(r.exit_code() == 1);
    }
}

// The earlier of the state and command differences is the first divergence.
static void test_first_divergence_is_the_earlier_layer() {
    const Golden g = base_golden();
    Golden c = g;
    c.ticks[4].state[0] += 1;
    c.ticks[2].frame->shape_hash += 1;
    CHECK(*compare(g, c).first_divergent_tick() == 2);
    c = g;
    c.ticks[1].state[0] += 1;
    c.ticks[2].frame->shape_hash += 1;
    CHECK(*compare(g, c).first_divergent_tick() == 1);
}

static void test_every_frame_field() {
    const Golden g = base_golden();
    struct Case {
        const char* field;
        void (*alter)(Frame&);
    };
    const Case cases[] = {
        {"calls", [](Frame& f) { f.calls += 1; }},
        {"draws", [](Frame& f) { f.draws += 1; }},
        {"writes", [](Frame& f) { f.writes += 1; }},
        {"bytes", [](Frame& f) { f.bytes += 1; }},
        {"shape_hash", [](Frame& f) { f.shape_hash += 1; }},
        {"call_hash", [](Frame& f) { f.call_hash += 1; }},
        {"data_hash", [](Frame& f) { f.data_hash += 1; }},
    };
    for (const Case& k : cases) {
        Golden c = g;
        k.alter(*c.ticks[3].frame);
        Report r = compare(g, c);
        CHECK(r.commands && r.commands->tick == 3 && r.commands->field == k.field);
        CHECK(r.commands && r.commands->candidate == r.commands->golden + 1);
    }
    Golden c = g;
    c.ticks[3].frame.reset();
    Report r = compare(g, c);
    CHECK(r.commands && r.commands->tick == 3 && r.commands->field == "missing");
    r = compare(c, g);
    CHECK(r.commands && r.commands->tick == 3 && r.commands->field == "extra");
}

static void test_call_kinds() {
    const Golden g = base_golden();
    {
        // Tick 2 calls gamma, alpha, beta; make the second one gamma too.
        Golden c = g;
        c.ticks[2].calls[1].function = 2;
        Report r = compare(g, c);
        CHECK(r.call && r.call->tick == 2 && r.call->index == 1 && r.call->kind == Kind::Function);
        CHECK(r.call && r.call->golden_function == "alpha" && r.call->candidate_function == "gamma");
    }
    {
        Golden c = g;
        c.ticks[4].calls.pop_back();
        Report r = compare(g, c);
        CHECK(r.call && r.call->tick == 4 && r.call->index == 2 && r.call->kind == Kind::Missing);
        CHECK(r.call && r.call->golden_function == name_of(g, 4, 2) && r.call->candidate_function.empty());
        r = compare(c, g);
        CHECK(r.call && r.call->tick == 4 && r.call->index == 2 && r.call->kind == Kind::Extra);
        CHECK(r.call && r.call->candidate_function == name_of(g, 4, 2) && r.call->golden_function.empty());
    }
    {
        // An input difference is reported before an output difference of the
        // same call, and a shorter output differs at its length.
        Golden c = g;
        c.ticks[0].calls[0].output.pop_back();
        Report r = compare(g, c);
        CHECK(r.call && r.call->kind == Kind::Output && r.call->offset == 3);
        CHECK(r.call && r.call->golden_size == 4 && r.call->candidate_size == 3);
        c.ticks[0].calls[0].input[1] ^= 1;
        r = compare(g, c);
        CHECK(r.call && r.call->kind == Kind::Input && r.call->offset == 1);
    }
    {
        // Calls are matched by function name, so the candidate's table may be
        // in another order.
        Golden c = g;
        c.functions = {"gamma", "beta", "alpha"};
        for (auto& tick : c.ticks)
            for (Call& call : tick.calls) call.function = 2 - call.function;
        CHECK(compare(g, c).exit_code() == 0);
        c.functions[0] = "delta";
        Report r = compare(g, c);
        // The first call of the run that was gamma is tick 0, call 2.
        CHECK(r.call && r.call->tick == 0 && r.call->index == 2 && r.call->kind == Kind::Function);
        CHECK(r.call && r.call->golden_function == "gamma" && r.call->candidate_function == "delta");
    }
}

static void test_layers_missing_on_one_side_are_skipped() {
    const Golden g = base_golden();
    Golden c = g;
    c.state_names.clear();
    for (auto& tick : c.ticks) {
        tick.state.clear();
        tick.calls.clear();
        tick.frame->data_hash += 1;
    }
    Report r = compare(g, c);
    CHECK(!r.state_compared && !r.calls_compared && r.commands_compared);
    CHECK(!r.state && !r.call && r.commands && r.commands->tick == 0);

    for (auto& tick : c.ticks) tick.frame.reset();
    r = compare(g, c);
    CHECK(r.error.empty());
    CHECK(!r.state_compared && !r.calls_compared && !r.commands_compared);
    CHECK(r.exit_code() == 2);  // a candidate that recorded nothing does not pass

    // A layer counts as recorded when any tick has it, not only the first.
    Golden late = g, late_altered;
    for (std::size_t t = 0; t + 1 < kTicks; ++t) {
        late.ticks[t].calls.clear();
        late.ticks[t].frame.reset();
    }
    late_altered = late;
    late_altered.ticks[kTicks - 1].frame->draws += 1;
    late_altered.ticks[kTicks - 1].calls[0].input[0] ^= 1;
    r = compare(late, late_altered);
    CHECK(r.commands_compared && r.commands && r.commands->tick == kTicks - 1);
    CHECK(r.calls_compared && r.call && r.call->tick == kTicks - 1 && r.call->index == 0);

    // The recorder string is not compared: a candidate names its own.
    c = g;
    c.recorder = "another recorder";
    CHECK(compare(g, c).exit_code() == 0);
}

static void test_runs_that_cannot_be_compared() {
    const Golden g = base_golden();
    Golden c = g;
    c.tape = tape_with_ticks(kTicks, 8);
    Report r = compare(g, c);
    CHECK(!r.error.empty() && r.exit_code() == 2);
    CHECK(!r.state_compared && !r.commands_compared && !r.calls_compared);

    c = g;
    c.tape = tape_with_ticks(kTicks - 1);
    c.ticks.pop_back();
    CHECK(compare(g, c).exit_code() == 2);

    c = g;
    c.state_names[1] = "other";
    r = compare(g, c);
    CHECK(!r.error.empty() && r.exit_code() == 2);
}

static std::string text(const Golden& g, const Golden& c) {
    std::ostringstream out;
    print(compare(g, c), out);
    return out.str();
}

static bool has_line(const std::string& report, const std::string& line) {
    return ("\n" + report).find("\n" + line + "\n") != std::string::npos;
}

static void test_report_verdicts() {
    const Golden g = base_golden();
    {
        // Commands differ first, state later, calls at yet another tick.
        Golden c = g;
        c.ticks[1].frame->call_hash += 1;
        c.ticks[4].state[1] += 1;
        c.ticks[2].calls[0].input[0] ^= 1;
        const std::string s = text(g, c);
        CHECK(has_line(s, "state: first difference at tick 4: \"world\" (hash 1) golden 0x00000000000000cc "
                          "candidate 0x00000000000000cd"));
        CHECK(has_line(s, "commands: first difference at tick 1: call_hash golden 0x0000000000002001 "
                          "candidate 0x0000000000002002"));
        CHECK(has_line(s, "calls: first difference at tick 2, call 0: \"gamma\" input differs at byte 0 "
                          "(golden 3 bytes, candidate 3 bytes)"));
        CHECK(s.ends_with("\nverdict: diverged, first at tick 1\n"));
    }
    {
        Golden c = g;
        c.ticks[5].calls[2].output.push_back(1);  // tick 5 calls gamma, alpha, beta
        CHECK(text(g, c) ==
              "state: match\ncommands: match\n"
              "calls: first difference at tick 5, call 2: \"beta\" output differs at byte 4 (golden 4 bytes, "
              "candidate 5 bytes)\n"
              "verdict: diverged, in function records only\n");
    }
    {
        Golden c = g;
        c.state_names.clear();
        for (auto& tick : c.ticks) tick.state.clear(), tick.calls.clear();
        CHECK(text(g, c) ==
              "state: skipped, not recorded on both sides\ncommands: match\n"
              "calls: skipped, not recorded on both sides\nverdict: match\n");
        for (auto& tick : c.ticks) tick.frame.reset();
        CHECK(text(g, c) ==
              "state: skipped, not recorded on both sides\ncommands: skipped, not recorded on both sides\n"
              "calls: skipped, not recorded on both sides\n"
              "verdict: nothing to compare, no layer is recorded on both sides\n");
    }
    {
        Golden c = g;
        c.tape = tape_with_ticks(kTicks, 8);
        CHECK(text(g, c) == "error: the candidate ran another tape than the golden\n");
        c = g;
        c.state_names[0] = "other";
        CHECK(text(g, c) == "error: the candidate's state hash names differ from the golden's\n");
    }
}

static void test_report_command_and_call_lines() {
    const Golden g = base_golden();
    Golden c = g;
    c.ticks[2].frame.reset();
    CHECK(has_line(text(g, c), "commands: first difference at tick 2: the candidate has no FRAME"));
    CHECK(has_line(text(c, g), "commands: first difference at tick 2: only the candidate has a FRAME"));
    CHECK(text(g, c).ends_with("\nverdict: diverged, first at tick 2\n"));

    c = g;
    c.ticks[2].calls[1].function = 2;  // tick 2 calls gamma, alpha, beta
    CHECK(has_line(text(g, c),
                   "calls: first difference at tick 2, call 1: golden called \"alpha\", candidate called \"gamma\""));
    c = g;
    c.ticks[4].calls.pop_back();  // tick 4 calls beta, gamma, alpha
    CHECK(has_line(text(g, c), "calls: first difference at tick 4, call 2: golden called \"alpha\", candidate has "
                               "no more calls in this tick"));
    CHECK(has_line(text(c, g), "calls: first difference at tick 4, call 2: candidate called \"alpha\", golden has "
                               "no more calls in this tick"));
}

static std::string write_golden(const std::filesystem::path& path, const Golden& g) {
    Bytes bytes;
    std::string error;
    CHECK(spode::golden::encode(g, bytes, error));
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    CHECK(file.good());
    return path.string();
}

// The whole path, from files to printed report.
static void test_files_and_report_text() {
    // A directory of its own, so two runs at once do not share files.
    const auto dir = std::filesystem::temp_directory_path() /
                     ("spode_judge_test_" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir);
    const Golden g = base_golden();
    Golden c = g;
    c.ticks[3].calls[1].output[0] ^= 0xFF;  // tick 3 calls alpha, beta, gamma
    for (std::size_t t = 3; t < kTicks; ++t) c.ticks[t].state[0] = 0xABC;
    c.ticks[4].frame->draws = 6;
    const std::string golden_path = write_golden(dir / "golden.golden", g);
    const std::string candidate_path = write_golden(dir / "candidate.golden", c);

    std::ostringstream same;
    CHECK(judge_files(golden_path, golden_path, same) == 0);
    CHECK(same.str() == "state: match\ncommands: match\ncalls: match\nverdict: match\n");

    std::ostringstream diff;
    CHECK(judge_files(golden_path, candidate_path, diff) == 1);
    CHECK(diff.str() ==
          "state: first difference at tick 3: \"rng\" (hash 0) golden 0x0000000000000067 candidate "
          "0x0000000000000abc\n"
          "commands: first difference at tick 4: draws golden 5 candidate 6\n"
          "calls: first difference at tick 3, call 1: \"beta\" output differs at byte 0 (golden 4 bytes, "
          "candidate 4 bytes)\n"
          "verdict: diverged, first at tick 3\n");

    std::ostringstream missing;
    CHECK(judge_files(golden_path, (dir / "absent.golden").string(), missing) == 2);
    CHECK(missing.str() == "error: cannot open candidate file\n");

    const auto broken = dir / "broken.golden";
    std::ofstream(broken, std::ios::binary) << "not a golden";
    std::ostringstream invalid;
    CHECK(judge_files(broken.string(), golden_path, invalid) == 2);
    CHECK(invalid.str().starts_with("error: golden is not a valid golden: "));

    std::filesystem::remove_all(dir);
}

int main() {
    test_identical_goldens_pass();
    test_names_the_altered_tick_and_function();
    test_each_layer_alone();
    test_first_divergence_is_the_earlier_layer();
    test_every_frame_field();
    test_call_kinds();
    test_layers_missing_on_one_side_are_skipped();
    test_runs_that_cannot_be_compared();
    test_report_verdicts();
    test_report_command_and_call_lines();
    test_files_and_report_text();
    if (failures == 0) std::printf("judge: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
