#!/usr/bin/env bash
# End-to-end tests for the simplified file manager.
#
# Usage (from the project folder, on Linux or WSL):
#     make && bash tests/run_tests.sh
#
# Each test starts a fresh ./project, pipes commands into it, and checks the
# output with a regular expression. A test can also check only the output
# after a marker line, written as the unknown command "mark".
#
# Tests are grouped by the module that has to work for them to pass, so a
# failure points at whose code to look at.

cd "$(dirname "$0")/.." || exit 1

if [[ ! -x ./project ]]; then
    echo "Build first: run make" >&2
    exit 1
fi

pass=0
fail=0
failed_names=()

# Runs the commands (one per line) and stores the output in $output.
run() {
    output=$(printf '%s\n' "$@" | timeout 10 ./project 2>&1)
    status=$?
}

# expect NAME REGEX COMMAND...
# Passes if the output matches REGEX and the program exited normally.
expect() {
    local name=$1 regex=$2
    shift 2
    run "$@"
    if [[ $status -eq 0 ]] && grep -Eq -- "$regex" <<<"$output"; then
        report PASS "$name"
    else
        report FAIL "$name" "expected /$regex/ (exit status $status)"
    fi
}

# expect_after NAME REGEX COMMAND...
# Like expect, but only looks at output after the line "mark".
expect_after() {
    local name=$1 regex=$2
    shift 2
    run "$@"
    local tail
    tail=$(sed -n "/unknown command 'mark'/,\$p" <<<"$output" | tail -n +2)
    if [[ $status -eq 0 ]] && grep -Eq -- "$regex" <<<"$tail"; then
        report PASS "$name"
    else
        report FAIL "$name" "expected /$regex/ after mark (exit status $status)"
    fi
}

# reject_after NAME REGEX COMMAND...
# Passes if the output after "mark" does NOT match REGEX.
reject_after() {
    local name=$1 regex=$2
    shift 2
    run "$@"
    local tail
    tail=$(sed -n "/unknown command 'mark'/,\$p" <<<"$output" | tail -n +2)
    if [[ $status -eq 0 ]] && ! grep -Eq -- "$regex" <<<"$tail"; then
        report PASS "$name"
    else
        report FAIL "$name" "did not expect /$regex/ after mark (exit status $status)"
    fi
}

report() {
    if [[ $1 == PASS ]]; then
        pass=$((pass + 1))
        printf '  PASS  %s\n' "$2"
    else
        fail=$((fail + 1))
        failed_names+=("$2")
        printf '  FAIL  %s  -- %s\n' "$2" "$3"
    fi
}

# A directory listing row for NAME, in the format printed by dir.
row() { printf '\\| %s +\\| %s +\\|' "$1" "$2"; }

# Commands that create NAME1..NAMEn of the given type.
many() {
    local type=$1 prefix=$2 count=$3
    for ((i = 1; i <= count; i++)); do
        echo "create $type $prefix$i"
    done
}

repeat() { printf "%${2}s" '' | tr ' ' "$1"; }

# Split $(many ...) output on newlines only, so each generated command stays
# one line instead of being broken into words.
IFS=$'\n'

# ---------------------------------------------------------------------------
echo "Command parser (commands.c)"

expect "unknown command" "Error: unknown command 'foo'" "foo"
expect "commands ignore case" "$(row U A)" "CREATE u A" "DIR"
expect "ls is an alias for dir" "$(row U A)" "create u A" "ls"
expect "create needs two arguments" "Error: usage: create" "create u"
expect "invalid create type" "Error: invalid type 'x'" "create x A"
expect "name longer than 8" "Error: name 'NINECHARS' must be 1 to 8" "create u NINECHARS"
expect "name of exactly 8 is allowed" "$(row U EIGHTCHR)" "create u EIGHTCHR" "dir"
expect "invalid open mode" "Error: invalid mode 'r'" "create u A" "open r A"
expect "read 0 rejected" "Error: byte count must be greater than 0" "read 0"
expect "negative read rejected" "Error: byte count '-5' must be a non-negative" "read -5"
expect "non-numeric read rejected" "Error: byte count '12abc'" "read 12abc"
expect "huge read rejected" "Error: byte count '.*' is too large" "read 99999999999999"
expect "non-numeric seek rejected" "Error: position 'x'" "seek x"
expect "write without data" "Error: usage: write" "write 5"
expect "write count mismatch" "Error: byte count 5 does not match data length 2" "write 5 HI"
expect "write count zero" "Error: byte count must be greater than 0" "write 0 x"
expect "exit with extra argument" "Error: usage: exit" "exit now" "exit"
expect "dir with extra argument" "Error: usage: dir" "dir extra"
expect "too many arguments" "Error: too many arguments" \
    "a b c d e f g h i j k l m n o p q"
expect "overlong line rejected" "Error: command longer than" "$(repeat x 1100)"

output=$(printf 'dir\nexit\n' | ./project create u A 2>&1)
if grep -Eq "$(row U A)" <<<"$output"; then
    report PASS "startup command keeps the file system"
else
    report FAIL "startup command keeps the file system" "A missing from dir"
fi

# ---------------------------------------------------------------------------
echo "Directories (directory.c)"

expect "create file and directory" "$(row D DOCS)" "create u A" "create d DOCS" "dir"
expect "duplicate name rejected" "Error: 'A' already exists" "create u A" "create u A"
expect "duplicate across types rejected" "Error: 'A' already exists" "create d A" "create u A"
expect "more than 25 entries" "$(row U F30)" $(many u F 30) "dir"
expect_after "nested directories" "$(row U DEEP)" \
    "create d A" "cd A" "create d B" "cd B" "create u DEEP" "mark" "dir"
reject_after "nested file not shown in root" "$(row U DEEP)" \
    "create d A" "cd A" "create u DEEP" "root" "mark" "dir"
expect_after "cd .. returns to parent" "$(row D A)" \
    "create d A" "cd A" "cd .." "mark" "dir"
reject_after "cd into directory past 25 entries" "$(row U F1)|Error:" \
    $(many u F 26) "create d LATE" "mark" "cd LATE" "dir"
expect "cd to missing directory" "Error:" "cd NOPE"
expect "cd into a file" "Error:" "create u A" "cd A"
expect "disk exhaustion reported" "Error:" $(many d D 110)

# ---------------------------------------------------------------------------
echo "Files (storage.c)"

expect "open a directory as a file" "Error:" "create d DOCS" "open i DOCS"
expect "open missing file" "Error:" "open i NOPE"
expect "open while another file is open" "Error:" \
    "create u A" "create u B" "open i A" "open i B"
expect "close with nothing open" "Error:" "close"
expect "read with nothing open" "Error:" "read 5"
expect "write with nothing open" "Error:" "write 5 HELLO"
expect "seek with nothing open" "Error:" "seek 0"
expect "write in input mode" "Error:" "create u A" "open i A" "write 5 HELLO"
expect "read in output mode" "Error:" "create u A" "open o A" "read 5"
expect_after "write then read" "HELLO" \
    "create u A" "open o A" "write 5 HELLO" "close" "open i A" "mark" "read 5"
expect_after "spaces preserved" "HELLO WORLD" \
    "create u A" "open o A" "write 11 HELLO WORLD" "close" "open i A" "mark" "read 11"
expect_after "append with sequential writes" "HELLO WORLD" \
    "create u A" "open o A" "write 5 HELLO" "write 6 \" WORLD\"" "close" \
    "open i A" "mark" "read 11"
expect_after "seek then read" "WORLD" \
    "create u A" "open o A" "write 10 HELLOWORLD" "close" "open i A" \
    "seek 5" "mark" "read 5"
expect "seek past end of file" "Error:" \
    "create u A" "open o A" "write 5 HELLO" "close" "open i A" "seek 600"
big="$(repeat a 500)BOUNDARY$(repeat b 92)"
expect_after "file larger than 504 bytes, cross-sector read" "BOUNDARY" \
    "create u A" "open o A" "write 600 $big" "close" "open i A" "mark" "read 600"
expect_after "update mode: seek and overwrite" "HEJLO" \
    "create u A" "open o A" "write 5 HELLO" "close" "open u A" "seek 2" \
    "write 1 J" "seek 0" "mark" "read 5"
expect_after "file size shown in dir" "$(row U A) +[0-9]+ +\\| +5" \
    "create u A" "open o A" "write 5 HELLO" "close" "mark" "dir"

# ---------------------------------------------------------------------------
echo "Delete (directory.c + storage.c)"

reject_after "delete a file" "$(row U A)" "create u A" "delete A" "mark" "dir"
reject_after "delete an empty directory" "$(row D DOCS)" \
    "create d DOCS" "delete DOCS" "mark" "dir"
expect "delete a non-empty directory" "Error:" \
    "create d DOCS" "cd DOCS" "create u A" "root" "delete DOCS"
expect "delete a missing entry" "Error:" "delete NOPE"
reject_after "deleted sectors are reused" "Error:" \
    $(many d D 110) "delete D1" "delete D2" "mark" "create d AGAIN"

# ---------------------------------------------------------------------------
echo
echo "Passed: $pass  Failed: $fail"
if ((fail > 0)); then
    exit 1
fi
