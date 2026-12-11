// Tests for the judge. No golden files are stored in the repository; every
// golden here is built in code from made-up data.
#include "judge.h"

#include <cstdio>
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

int main() {
    test_identical_goldens_pass();
    test_names_the_altered_tick_and_function();
    test_each_layer_alone();
    test_first_divergence_is_the_earlier_layer();
    test_every_frame_field();
    test_call_kinds();
    test_layers_missing_on_one_side_are_skipped();
    test_runs_that_cannot_be_compared();
    if (failures == 0) std::printf("judge: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
