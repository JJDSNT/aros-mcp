#!/bin/sh
# aros-build-id.sh CC SDK - prints what binaries built with this compiler and SDK are for:
# target/task layout/library-base convention, e.g. x86_64-aros/task-nospinlock/base-last.
# An AROS binary runs only on a system whose SDK matches: struct Task with tc_SpinLock at its end
# moves every struct Process field (a program crashes in its C startup reading pr_CLI), and on
# x86_64 older headers pass the library base in r12, current ones as the last C argument. Both
# link fine and break at run time. The stamp makes a mismatch visible ("Version FILE FULL").
set -eu
target=$($1 -dumpmachine)
if grep -q tc_SpinLock "$2/include/exec/tasks.h"; then task=task-spinlock; else task=task-nospinlock; fi
case $target in
x86_64*) if grep -q "library base is mapped to the last argument" "$2/include/aros/x86_64/cpu.h"; then call=base-last; else call=base-r12; fi ;;
*) call=base-regs ;;
esac
echo "$target/$task/$call"
