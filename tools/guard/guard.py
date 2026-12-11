#!/usr/bin/env python3
"""Pull request guard for Spode. See AGENTS.md for the rules it enforces.

Reads the pull request's files with git plumbing only; never runs them.
"""
import fnmatch, hashlib, json, os, re, subprocess, sys

BLOCKED_EXT = {
    ".exe", ".dll", ".package", ".pak", ".bin", ".iso", ".cab", ".bik", ".dds", ".rw4", ".raster",
    ".bnk", ".snr", ".sns", ".wav", ".ogg", ".mp3", ".pdr", ".prop", ".locale", ".sporemaster",
    ".gpr", ".rep", ".gzf", ".idb", ".i64", ".pdb", ".tape", ".golden",
}
BLOCKED_DIRS = {"decomp", "disasm", "ghidra", "recordings", "tapes", "goldens", "oracle-data"}
MAX_BYTES = 1024 * 1024
PROTECTED = (".github/", "tools/guard/", "gates/", "AGENTS.md", "CLAUDE.md", "LICENSE")
GATE_PREFIX = "gates/"
SIZE_WARN, SIZE_FAIL = 400, 800
SIZE_EXEMPT = ("*.lock", "package-lock.json", "tests/fixtures/*", "LICENSE")
BUILTIN_PATTERNS = [r"[A-Za-z]:\\+Users\\+", r"/home/[a-z_][a-z0-9_-]*/", r"-----BEGIN [A-Z ]*PRIVATE KEY-----",
                    r"gh[pousr]_[A-Za-z0-9]{36,}"]

def git(*args, binary=False):
    out = subprocess.run(["git", *args], capture_output=True, check=True)
    return out.stdout if binary else out.stdout.decode("utf-8", "replace")

def main():
    event = json.load(open(sys.argv[1]))
    pr = event["pull_request"]
    labels = {l["name"] for l in pr.get("labels", [])}
    base, head = os.environ["BASE_SHA"], os.environ["HEAD_REF"]
    merge_base = git("merge-base", base, head).strip()
    errors, warnings = [], []

    changes = []  # (status, path)
    for line in git("diff", "--name-status", "--no-renames", merge_base, head).splitlines():
        status, path = line.split("\t", 1)
        changes.append((status[0], path))
    live = [p for s, p in changes if s != "D"]
    every = [p for _, p in changes]

    # 1. Nothing private.
    ea_hashes = set()
    if os.path.exists("tools/guard/ea-sha256.txt"):
        ea_hashes = {l.split()[0].lower() for l in open("tools/guard/ea-sha256.txt") if l.strip() and not l.startswith("#")}
    patterns = BUILTIN_PATTERNS + [p for p in os.environ.get("PRIVATE_PATTERNS", "").splitlines() if p.strip()]
    rx = [re.compile(p, re.IGNORECASE) for p in patterns]
    for path in live:
        low = path.lower()
        if os.path.splitext(low)[1] in BLOCKED_EXT:
            errors.append(f"{path}: file type is not allowed in this public repository")
        if any(part in BLOCKED_DIRS for part in low.split("/")[:-1]):
            errors.append(f"{path}: private material (decomp, disassembly, recordings) belongs outside this repository")
        size = int(git("cat-file", "-s", f"{head}:{path}").strip())
        if size > MAX_BYTES:
            errors.append(f"{path}: {size} bytes is over the 1 MiB limit")
            continue
        blob = git("show", f"{head}:{path}", binary=True)
        if hashlib.sha256(blob).hexdigest() in ea_hashes:
            errors.append(f"{path}: matches a file from the original game")
        if path.startswith("tools/guard/") or b"\0" in blob[:8000]:
            continue
        text = blob.decode("utf-8", "replace")
        for k, r in enumerate(rx):
            if r.search(text):
                # Never print the pattern: custom ones name private machines and paths, and logs are public.
                errors.append(f"{path}: contains a local path, machine name or credential (rule {k + 1})")
                break

    # 2. Protected paths need the operator.
    touched = [p for p in every if p.startswith(PROTECTED) or p in PROTECTED]
    if touched and "operator-approved" not in labels:
        errors.append("protected paths changed, which needs the operator-approved label: " + ", ".join(touched))

    # 3. Never change code and its gate together.
    gate = [p for p in every if p.startswith(GATE_PREFIX)]
    if gate and len(gate) != len(every):
        errors.append("a pull request may change gates/ or other code, not both")

    # 4. Size.
    generated = []
    for spec in (f"{merge_base}:.gitattributes", f"{head}:.gitattributes"):
        try:
            for line in git("show", spec).splitlines():
                bits = line.split()
                if len(bits) > 1 and not line.startswith("#") and any(b in ("linguist-generated", "linguist-generated=true") for b in bits[1:]):
                    generated.append(bits[0])
        except subprocess.CalledProcessError:
            pass
    def exempt(p):
        return any(fnmatch.fnmatch(p, g) or fnmatch.fnmatch(p, g.rstrip("*") + "*") for g in (*SIZE_EXEMPT, *generated))
    total = 0
    for line in git("diff", "--numstat", "--no-renames", merge_base, head).splitlines():
        add, rem, path = line.split("\t", 2)
        if add != "-" and not exempt(path):
            total += int(add) + int(rem)
    if total > SIZE_FAIL and "large-pr-ok" not in labels:
        errors.append(f"{total} changed lines is over {SIZE_FAIL}; split the work into a sequence of PRs, or the reviewer adds large-pr-ok with a reason")
    elif total > SIZE_WARN:
        warnings.append(f"{total} changed lines is over the {SIZE_WARN}-line target")

    # 5. Linked issue and branch name.
    if not re.search(r"\b(close[sd]?|fix(e[sd])?|resolve[sd]?|refs?)\s+#\d+", pr.get("body") or "", re.IGNORECASE):
        errors.append("the PR body must say Closes #<n> or Refs #<n>")
    if not re.match(r"claude/T\d+-", pr["head"]["ref"]):
        warnings.append(f"branch {pr['head']['ref']} does not follow claude/T<n>-short-name")

    for w in warnings:
        print(f"::warning::{w}")
    for e in errors:
        print(f"::error::{e}")
    print(f"guard: {len(every)} files, {total} counted lines, {len(errors)} errors, {len(warnings)} warnings")
    sys.exit(1 if errors else 0)

if __name__ == "__main__":
    main()
