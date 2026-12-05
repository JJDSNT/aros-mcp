#!/bin/sh
# build-master.sh - builds hosted x86_64 and amiga-m68k AROS from a worktree of upstream/master,
# one after the other (docs/test-benches.md). SRC, PORTS and the toolchains below may be overridden.
# Logs in ~/aros-build-mcpmaster-*.log. Toolchains as in AI_context/research/2026-11-30-environments.md.
SRC=${SRC:-$HOME/AROS-mcpmaster}
PORTS=${PORTS:-$HOME/aros-build-ipv6-hosted-claude/bin/Sources}
cd $SRC && git submodule status --recursive | grep -q '^-' && { echo "submodules not checked out"; exit 1; }
# An interrupted update leaves a submodule initialised but empty (only its .git file): the build
# then fails much later (rom/dos: MSG_STRING_* undeclared). Refuse to start.
empty=$(git submodule foreach --quiet --recursive 'n=$(ls -A | grep -v "^.git$" | wc -l); [ $n -eq 0 ] && echo "$displaypath"; true')
[ -n "$empty" ] && { echo "empty submodules (git -C <path> checkout -f HEAD):"; echo "$empty"; exit 1; }
b() {  # name target toolchain-options...
  n=$1; d=$HOME/aros-build-mcpmaster-$1; t=$2; shift 2
  mkdir -p $d && cd $d || exit 1
  if [ ! -f config.status ]; then
    echo "== $n configure $(date)"
    $SRC/configure --target=$t "$@" --with-portssources=$PORTS > configure.log 2>&1 || { echo "configure failed"; tail -20 configure.log; return 1; }
  fi
  # A parallel build of a fresh tree loses generated headers now and then (aros-matter
  # followup H1): resume up to three times, then once with -j1.
  for j in 8 8 8 1; do
    echo "== $n make -j$j $(date)"
    make -j$j >> make.log 2>&1; rc=$?
    echo "== $n make -j$j rc $rc $(date)"
    [ $rc = 0 ] && break
  done
  grep -E "error:|Error [0-9]|undefined reference" make.log | head -20
  return $rc
}
b hosted linux-x86_64 --with-aros-toolchain=yes --with-aros-toolchain-install=$HOME/aros-midihub/build-aros-linux/bin/linux-x86_64/tools/crosstools > $HOME/aros-build-mcpmaster-hosted.log 2>&1
b m68k amiga-m68k --with-aros-toolchain-install=$HOME/aros-toolchain-b35/crosstools > $HOME/aros-build-mcpmaster-m68k.log 2>&1
echo done
