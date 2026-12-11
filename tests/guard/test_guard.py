#!/usr/bin/env python3
"""Checks that the pull request guard rejects EA files and passes clean changes.

Usage: test_guard.py <path to tools/guard/guard.py>

Each case builds a throwaway git repository with a base commit and a head
commit, then runs the guard on it the way the guard workflow does.
"""
import hashlib, json, os, subprocess, sys, tempfile

GUARD = os.path.abspath(sys.argv[1])
# Stand-in bytes for a game file. Its hash goes in the throwaway repository's
# ea-sha256.txt; no real EA content is involved.
FAKE_EA_BYTES = b"stand-in for an original game file\n"


def git(repo, *args):
    subprocess.run(["git", "-C", repo, "-c", "user.name=test", "-c", "user.email=test@example.invalid",
                    "-c", "commit.gpgsign=false", *args], check=True, capture_output=True)


def run_guard(head_files, body="Closes #1"):
    """Returns (exit code, output) of the guard for a PR that adds head_files."""
    with tempfile.TemporaryDirectory() as repo:
        git(repo, "init", "-q", "-b", "main")
        os.makedirs(os.path.join(repo, "tools", "guard"))
        with open(os.path.join(repo, "tools", "guard", "ea-sha256.txt"), "w") as f:
            f.write(hashlib.sha256(FAKE_EA_BYTES).hexdigest() + "\n")
        git(repo, "add", "-A")
        git(repo, "commit", "-q", "-m", "base")
        base = subprocess.run(["git", "-C", repo, "rev-parse", "HEAD"], check=True, capture_output=True,
                              text=True).stdout.strip()
        for path, data in head_files.items():
            full = os.path.join(repo, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "wb") as f:
                f.write(data)
        git(repo, "add", "-A", "-f")
        git(repo, "commit", "-q", "-m", "head")
        event = os.path.join(repo, ".git", "event.json")
        with open(event, "w") as f:
            json.dump({"pull_request": {"labels": [], "body": body, "head": {"ref": "claude/T1-test"}}}, f)
        env = {**os.environ, "BASE_SHA": base, "HEAD_REF": "HEAD", "PRIVATE_PATTERNS": ""}
        out = subprocess.run([sys.executable, GUARD, event], cwd=repo, env=env, capture_output=True, text=True)
        return out.returncode, out.stdout + out.stderr


CASES = [
    # (name, files added by the PR, expected exit code, text the output must contain)
    ("clean source file passes", {"src/a.cpp": b"int a() { return 1; }\n"}, 0, "0 errors"),
    ("game package is blocked by type", {"content/Spore_Game.package": b"not a real package\n"}, 1,
     "content/Spore_Game.package: file type is not allowed"),
    ("game executable is blocked by type", {"SporeApp.exe": b"not a real executable\n"}, 1,
     "SporeApp.exe: file type is not allowed"),
    ("renamed game file is blocked by hash", {"docs/notes.txt": FAKE_EA_BYTES}, 1,
     "docs/notes.txt: matches a file from the original game"),
    ("decomp folder is blocked", {"decomp/func.c": b"int f(void);\n"}, 1, "decomp/func.c: private material"),
]


def main():
    failed = 0
    for name, files, want_code, want_text in CASES:
        code, output = run_guard(files)
        ok = code == want_code and want_text in output
        print(f"{'ok  ' if ok else 'FAIL'} {name}")
        if not ok:
            failed += 1
            print(f"     wanted exit {want_code} with {want_text!r}; got exit {code}:\n{output}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
