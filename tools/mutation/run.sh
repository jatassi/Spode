#!/usr/bin/env bash
# Mutation testing with Mull (https://mull-project.com). For each target named in targets.txt it
# builds the target's test program with Mull's compiler plugin, which plants every mutant of the
# target's source files in the program, runs the program once per mutant, and reports the kill
# rate: the share of mutants that made the test program fail, crash or hang.
#
# usage: run.sh [--min PERCENT] [--workers N] [--memory MB] [--out DIR] TARGET...
#   --min PERCENT  exit with status 1 if any target's kill rate is below PERCENT
#   --workers N    mutants to run side by side (default: one per processor)
#   --memory MB    address space each run of the test program may use (default: 4096). Some
#                  mutants allocate without end, and the limit stops them before the machine
#                  runs out of memory.
#   --out DIR      where builds and reports go (default: build/mutation in the repository)
# env: MULL_PLUGIN=<path of mull-ir-frontend-N> and CXX=<the clang++ of the same LLVM version N>.
#      Without them the newest installed pair of /usr/lib/mull-ir-frontend-N and clang++-N is used.
#
# Each target gets DIR/<target>/ with its build, report.txt (the surviving mutants, one per
# source position) and report.sqlite (every mutant). The result line for a target reads
#   <target>: kill rate <percent>% (<killed> of <total> mutants) ...
# A mutant no test reaches counts as a survivor. Exit status: 0, 1 for a rate below --min, 2 for
# anything that kept a rate from being measured.
set -u -o pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
die() { echo "run.sh: $*" >&2; exit 2; }

MIN="" WORKERS="$(nproc)" MEMORY_MB=4096 OUT="$ROOT/build/mutation"
TARGETS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --min|--workers|--memory|--out)
      [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"
      case "$1" in
        --min) MIN="$2" ;;
        --workers) WORKERS="$2" ;;
        --memory) MEMORY_MB="$2" ;;
        --out) OUT="$2" ;;
      esac
      shift 2 ;;
    -h|--help) sed -n '2,22s/^# \{0,1\}//p' "$0"; exit 0 ;;
    -*) die "unknown option $1" ;;
    *) TARGETS+=("$1"); shift ;;
  esac
done
[ ${#TARGETS[@]} -gt 0 ] || die "name at least one target from $HERE/targets.txt"
[ -z "$MIN" ] || [[ "$MIN" =~ ^[0-9]+(\.[0-9]+)?$ ]] || die "--min takes a number, not '$MIN'"
[[ "$WORKERS" =~ ^[1-9][0-9]*$ ]] || die "--workers takes a positive number, not '$WORKERS'"
[[ "$MEMORY_MB" =~ ^[1-9][0-9]*$ ]] || die "--memory takes a positive number, not '$MEMORY_MB'"

if [ -z "${MULL_PLUGIN:-}" ]; then
  for plugin in $(ls /usr/lib/mull-ir-frontend-* 2>/dev/null | sort -t- -k4 -n -r); do
    if command -v "clang++-${plugin##*-}" >/dev/null; then
      MULL_PLUGIN="$plugin"
      : "${CXX:=clang++-${plugin##*-}}"
      break
    fi
  done
fi
[ -n "${MULL_PLUGIN:-}" ] || die "found no Mull plugin with a matching clang++; install mull and mull-<N>, or set MULL_PLUGIN and CXX"
[ -e "$MULL_PLUGIN" ] || die "MULL_PLUGIN=$MULL_PLUGIN does not exist"
[ -n "${CXX:-}" ] || die "set CXX to the clang++ that matches MULL_PLUGIN"
for tool in mull-runner cmake ninja python3 "$CXX"; do
  command -v "$tool" >/dev/null || die "$tool is not installed"
done
export CXX
# The repository's path as a regular expression that matches only itself, for Mull and for YAML.
ROOT_PATTERN="$(printf '%s' "$ROOT" | sed -e 's/[][\\.^$*+?(){}|]/\\&/g' -e "s/'/''/g")"
# The plugin reads its configuration by path from inside the build directory.
mkdir -p "$OUT" && OUT="$(cd "$OUT" && pwd)" || die "cannot create the output directory $OUT"

status=0
for target in "${TARGETS[@]}"; do
  line="$(awk -v t="$target" '$1 == t' "$HERE/targets.txt")"
  [ -n "$line" ] || die "no target '$target' in $HERE/targets.txt"
  read -r _ test_program sources <<<"$line"
  [ -n "$sources" ] || die "target '$target' names no source files"
  dir="$OUT/$target"
  mkdir -p "$dir" || die "cannot create $dir"

  # The plugin reads this file while it compiles, so a change to it, or to the compiler or the
  # plugin, must rebuild everything.
  config="$dir/mull.yml"
  {
    echo "# built with $CXX and $MULL_PLUGIN"
    echo "mutators:"
    echo "  - cxx_all"
    echo "includePaths:"
    for source in $sources; do echo "  - '^$ROOT_PATTERN/${source//\'/\'\'}\$'"; done
  } >"$config.new"
  if cmp -s "$config.new" "$config"; then
    rm -f "$config.new"
  else
    rm -rf "$dir/build"
    mv "$config.new" "$config"
  fi
  export MULL_CONFIG="$config"

  echo "== $target: building $test_program with $(basename "$MULL_PLUGIN")"
  CXXFLAGS="-fpass-plugin=$MULL_PLUGIN -g -grecord-command-line" \
    cmake -S "$ROOT" -B "$dir/build" -G Ninja -DCMAKE_BUILD_TYPE=Debug >"$dir/build.log" 2>&1 &&
    cmake --build "$dir/build" --target "$test_program" >>"$dir/build.log" 2>&1 ||
    { tail -n 20 "$dir/build.log" >&2; die "$target: the build failed; the whole log is $dir/build.log"; }
  # When the plugin cannot read its configuration or a pattern in it, it only warns and mutates
  # something else. The build is removed so that the next run compiles, and warns, again.
  if grep -q -F "[warning]" "$dir/build.log"; then
    grep -F "[warning]" "$dir/build.log" | sort -u | head -n 5 >&2
    rm -rf "$dir/build"
    die "$target: the Mull plugin warned while it compiled; the whole log is $dir/build.log"
  fi
  program="$(find "$dir/build" -type f -name "$test_program" -perm -u+x | head -n 1)"
  [ -n "$program" ] || die "$target: the build produced no $test_program"

  # With no mutant switched on the tests must pass. That run also sets the time limit, ten times
  # its length and at least 10 seconds. Mull's own limits are 3 seconds for its first run, which
  # is less than some of these programs take once the plugin is in them, and ten times its own
  # timing for a mutant, which for a quick program is so short that a busy machine kills mutants.
  start=$(date +%s%N)
  (ulimit -v $((MEMORY_MB * 1024)) && "$program") >"$dir/baseline.log" 2>&1 ||
    { tail -n 20 "$dir/baseline.log" >&2; die "$target: $test_program fails before any mutation"; }
  baseline_ms=$(( ($(date +%s%N) - start) / 1000000 ))
  timeout_ms=$(( baseline_ms * 10 > 10000 ? baseline_ms * 10 : 10000 ))
  echo "== $target: unmutated run took $baseline_ms ms; each mutant gets $timeout_ms ms"

  rm -f "$dir/report.txt" "$dir/report.sqlite"
  (ulimit -v $((MEMORY_MB * 1024)) &&
    mull-runner --workers "$WORKERS" --timeout "$timeout_ms" --minimum-timeout "$timeout_ms" \
      --no-cache --include-not-covered --allow-surviving --reporters IDE --reporters SQLite \
      --report-dir "$dir" --report-name report "$program") >"$dir/mull.log" 2>&1 ||
    { tail -n 20 "$dir/mull.log" >&2; die "$target: mull-runner failed; the whole log is $dir/mull.log"; }
  [ -s "$dir/report.sqlite" ] || die "$target: mull-runner wrote no report; see $dir/mull.log"

  python3 - "$target" "$dir/report.sqlite" "$MIN" "$ROOT" $sources <<'PY'
import re
import sqlite3
import sys

target, report, minimum, root = sys.argv[1:5]
sources = [re.compile(re.escape(root) + "/" + pattern) for pattern in sys.argv[5:]]
# The execution_status codes Mull 0.39 writes for a mutant that was run: 1 when the test program
# exited with a nonzero status or died from a signal, 2 when it passed, 3 when it ran out of time.
KILLED = {1: "failed or crashed", 3: "timed out"}
SURVIVED = {2: "survived"}
database = sqlite3.connect(report)
counts = dict(database.execute("SELECT execution_status, COUNT(*) FROM mutant GROUP BY 1"))
# The rate is only the target's if every mutant is in one of the target's source files.
stray = sorted(name for (name,) in database.execute("SELECT DISTINCT filename FROM mutant")
               if not any(source.fullmatch(name or "") for source in sources))
unknown = sorted(set(counts) - set(KILLED) - set(SURVIVED))
total = sum(counts.values())
problem = ""
if stray:
    problem = f"the report has mutants outside the target's source files, in {', '.join(stray)}"
elif unknown:
    problem = f"the report has mutants with unexpected status codes {unknown}"
elif total == 0:
    problem = "Mull found no mutants; check the source patterns in targets.txt"
if problem:
    print(f"run.sh: {target}: {problem}", file=sys.stderr)
    sys.exit(2)
killed = sum(counts.get(code, 0) for code in KILLED)
rate = 100 * killed / total
parts = [f"{counts[code]} {name}" for code, name in (KILLED | SURVIVED).items() if counts.get(code)]
print(f"{target}: kill rate {rate:.1f}% ({killed} of {total} mutants): {', '.join(parts)}")
if minimum and rate < float(minimum):
    print(f"{target}: below the minimum of {minimum}%")
    sys.exit(3)
PY
  # 3 is a rate below --min. Anything else that is not 0, an uncaught Python error included,
  # means no rate was measured.
  case $? in
    0) ;;
    3) status=1 ;;
    *) exit 2 ;;
  esac
  echo "   survivors are listed in $dir/report.txt"
done
exit $status
