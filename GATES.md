# Gates: shell parsing and completion

Scope: repair command-list completion and shell/C discrimination, audit Bash compatibility, add real-parser regressions and update Org documentation on master without commits.

- [x] G1: completion and C-discrimination regressions pass
  CHECK: make build/release/test-bash-completion build/release/test-shell-compat CFLAGS_BUILD='-O2 -DNDEBUG -Werror' && build/release/test-bash-completion && build/release/test-shell-compat
  EXPECT: End of shell-compat tests
  EVIDENCE: exit=0; shell=/bin/sh; cwd=/var/home/zach/source/projects/bacon; path=dc632b097ef3/14 entries; EXPECT=matched; output-sha256=4bd6b250fc9bef9c57e2b7ab3eb45b1023324a2146dac1a7cdb5acd4471ce3dc; output-bytes=4125

- [x] G2: all release tests pass with warning-free compilation
  CHECK: make tests CFLAGS_BUILD='-O2 -DNDEBUG -Werror'
  EXPECT: suites passed
  EVIDENCE: exit=0; shell=/bin/sh; cwd=/var/home/zach/source/projects/bacon; path=dc632b097ef3/14 entries; EXPECT=matched; output-sha256=ceb59e757eece9fb2454dfdd436014e6314fe5de9090980d553d1faf507a338c; output-bytes=12346

- [x] G3: Bash differential cases cover confirmed parser audit findings
  EVIDENCE: Reviewed test-shell-compat.c stdout/status comparisons, successful-command stderr comparisons, production-token assertions, Readline/REPL regressions and the completion marker positive control. The audit explicitly distinguishes fixed findings from remaining unverified compatibility limits. Final test inventory: 890 cases across 38 suites; G2 passed.

- [x] G4: Org documentation describes fixes, ambiguity policy and remaining compatibility limits
  EVIDENCE: Reviewed docs/parser-audit.org against the final diff; completion.org, shell-language.org, architecture.org, README.org and CLAUDE.md reflect provider context and expansion ordering. Audit records C namespace, mixed-glob, compound-command and assignment/array-context limitations rather than claiming full Bash compatibility.

- [x] G5: master remains checked out, no commits made, final diff reviewed
  EVIDENCE: Branch master; HEAD remains 936557c33d89a4eb0e037f2787cac6a8df38ce37. git diff --check passed. Clean all build and final rebuild used GCC with -Werror; build logs contain no compiler warnings/errors. Changes remain unstaged and uncommitted.
