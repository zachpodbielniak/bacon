/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-history.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-c-detect.h"
#include "../src/boxed/bacon-token.h"

typedef struct {
	const gchar *name;
	const gchar *command;
} ShellCase;

static const ShellCase cases[] = {
    { "escaped-backticks", "printf '%s\\n' \\`printf\\ BAD\\`" },
    { "escaped-braces", "printf '%s\\n' entry\\{a,b\\}" },
    { "escaped-double-quote", "v=ok; printf '%s\\n' entry\\\"$v" },
    { "escaped-single-quote", "v=ok; printf '%s\\n' entry\\'$v" },
    { "escaped-substitution", "printf '%s\\n' entry\\$\\(printf\\ BAD\\)" },
    { "double-quoted-escapes", "v=ok; printf '%s\\n' \"\\\"$v\" \"\\`printf BAD\\`\" \"\\$v\"" },
    { "escaped-backslash-expansion", "v=ok; printf '%s\\n' \\\\$v" },

	{ "empty-arguments", "printf '<%s>\\n' a '' \"\" b" },
	{ "quoted-concatenation", "printf '<%s>\\n' a''b c\"\"d" },
	{ "word-before-redirection", "echo file2>/dev/null" },
	{ "stdout-duplication", "echo foo 1>&2" },
	{ "explicit-input", "cat 0</dev/null" },
	{ "inline-comment", "echo hello # ignored; echo WRONG" },
	{ "comment-substitution", "echo hello # $(printf WRONG >&2)" },
	{ "literal-hashes", "printf '%s\\n' foo#bar '#quoted' \\#escaped" },
	{ "brace-before-variable", "x='{a,b}'; printf '<%s>\\n' $x" },
	{ "tilde-before-variable", "x='~'; printf '<%s>\\n' $x" },
	{ "prefix-expansion", "x=old; x=new printf '%s\\n' \"$x\"; echo \"$x\"" },
	{ "multiple-assignments", "a=one b=two; printf '%s:%s\\n' \"$a\" \"$b\"" },
	{ "repeated-prefix", "x=old; x=one x=two true; echo \"$x\"" },
	{ "missing-redirect", "echo WRONG >" },
	{ "missing-pipe-command", "echo WRONG |" },
	{ "pipe-before-semicolon", "echo WRONG | ; echo WRONG" },
	{ "missing-and-command", "echo WRONG &&" },
	{ "missing-or-command", "echo WRONG ||" },
	{ "unterminated-single", "echo 'WRONG" },
	{ "unterminated-double", "echo \"WRONG" },
	{ "option-terminator", "cat -- /dev/null; echo OK" },
	{ "expanded-operator", "x='a;b'; printf '<%s>\\n' $x" },
	{ "expanded-quotes", "x='a\"b'; printf '<%s>\\n' \"$x\"" },
	{ "expanded-backslash", "x='a\\b'; printf '<%s>\\n' \"$x\"" },
	{ "expanded-newline", "x='a\nb'; printf '<%s>\\n' $x" },
	{ "substitution-data", "printf '<%s>\\n' $(printf 'a;b')" },
	{ "opened-descriptor", "echo OK 9>/dev/null" },
	{ "closed-descriptor", "true 9>&-" },
	{ "redirection-only", ">/dev/null" },
	{ "ifs-colon", "IFS=:; x=a:b; printf '<%s>\\n' $x" },
	{ "ifs-empty-fields", "IFS=:; x=:a::b:; printf '<%s>\\n' $x" },
	{ "ifs-whitespace", "IFS=' :'; x=' :a : :b:'; printf '<%s>\\n' $x" },
	{ "ifs-disabled", "IFS=''; x='a b\nc'; printf '<%s>\\n' $x" },
	{ "nested-default", "v=ok; printf '<%s>\\n' \"${missing:-$v}\"" },
	{ "nested-default-lazy", "v=ok; printf '<%s>\\n' \"${v:-$(printf WRONG >&2)}\"" },
	{ "nested-default-assignment", "v=ok; printf '<%s>\\n' \"${missing:=$v}\" \"$missing\"" },
	{ "case-conversion-data", "v='\"a'; printf '<%s>\\n' \"${v^}\" \"${v,}\"" },
	{ "herestring-ampersand", "cat <<<'&1'" },
	{ "redirection-order", "echo FIRST 1>&2 2>&1; echo SECOND" },
	{ "referenced-descriptor", "echo HIDDEN 9>/dev/null 1>&9; echo VISIBLE" },
	{ "reserved-word-prefix", "x=old; filename=new; echo \"$filename\"" },
	{ "pipeline-newline", "printf OK |\ncat" },
	{ "descriptor-overflow", "true | echo WRONG 1>&4294967297" },
	{ "assign-variable-blanks", "y='a printf WRONG'; x=$y; echo \"[$x]\"" },
	{ "assign-substitution-blanks", "x=$(echo a printf WRONG); echo \"[$x]\"" },
	{ "assign-backtick-blanks", "x=`echo a printf WRONG`; echo \"[$x]\"" },
	{ "assign-newlines", "x=$(printf 'a\\nprintf WRONG\\n'); echo \"[$x]\"" },
	{ "assign-joined", "y='a  b'; x=pre$y:${y}post z=$y; echo \"[$x][$z]\"" },
	{ "assign-default", "x=${missing:-a printf WRONG}; echo \"[$x]\"" },
	{ "assign-ifs", "IFS=:; y=a:b; x=$y; echo \"[$x]\"" },
	{ "assign-quote-data", "y='a\"b '\\''c\\d `e` $f'; x=$y; echo \"[$x]\"" },
	{ "assign-prefix", "y='a printf WRONG'; x=$y z=$y env | grep '^[xz]=' | sort" },
	{ "assign-element", "y='a printf WRONG'; i=1; arr=(1 2); arr[$i]=$y; echo \"[${arr[1]}]\"" },
	{ "assign-subscript-quoted", "declare -A m; m[\"a b\"]=1; m['c d']=2; echo \"${m[a b]}${m[\"c d\"]}\"" },
	{ "assign-subscript-data", "declare -A m; k='x]=1 printf WRONG '; m[$k]=v; m[\"$k\"]=w; echo \"${m[@]}\"" },
	{ "assign-subscript-blanks", "declare -A m; k='a b'; m[$k]=v z=1; echo \"${m[a b]}$z\"" },
	{ "assign-several", "y='a b'; x=$y z=$y w=$y; arr[1]=$y v=1 u=2; echo \"[$x][$z][$w][${arr[1]}]$v$u\"" },
	{ "assign-then-array", "x=1 y=2 arr=(a b); z=3 arr[0]=c; echo \"$x$y$z${arr[@]}\"" },
	{ "assign-in-body", "y='a printf WRONG'; if true; then x=$y; echo \"[$x]\"; fi" },
	{ "assign-positional", "set -- a 'printf WRONG'; x=$@; y=$*; z=\"$@\"; echo \"[$x][$y][$z]\"" },
	{ "assign-array", "arr=(a 'printf WRONG'); x=${arr[@]}; y=\"${arr[@]}\"; echo \"[$x][$y]\"" },
	{ "assign-array-splits", "y='a b'; arr=($y \"$y\"); echo \"${#arr[@]}\"" },
	/* An export outlives its shell in this process, and reaches the next bash. */
	{ "export-blanks", "y='a b'; export blank_x=$y blank_z=$(echo c d); echo \"[$blank_x][$blank_z]\"" },
	{ "declare-blanks", "y='a b'; declare x=$y; readonly z=$y; echo \"[$x][$z]\"" },
	{ "argument-still-splits", "y='a b'; printf '<%s>\\n' x=$y" },
	{ "value-is-no-assignment", "y='x=1 printf WRONG'; $y" },
	{ "value-after-prefix", "y='z=1 printf WRONG'; x=1 $y" },
	{ "star-separator-data", "IFS=';'; set -- a printf WRONG; echo $*" },
	{ "quoted-array-words", "arr=(a 'b c' ''); printf '<%s>\\n' \"${arr[@]}\" \"p${arr[@]}s\" \"${arr[*]}\"" },
	{ "for-quoted", "for i in \"a b\" 'c;d' e\\ f g\"h i\"j \"\"; do echo \"[$i]\"; done" },
	{ "for-variable", "x='a b'; for i in \"$x\" $x; do echo \"[$i]\"; done" },
	{ "for-positional", "set -- 'a b' c ''; for i in \"$@\" z; do echo \"[$i]\"; done" },
	{ "for-no-positional", "for i in \"$@\"; do echo \"[$i]\"; done" },
	{ "for-assignment-splits", "y='a b'; for i in x=$y export z=$y; do echo \"[$i]\"; done" },
	{ "for-star", "set -- 'a b' c; for i in \"$*\"; do echo \"[$i]\"; done" },
	{ "for-array", "arr=(a 'b c'); for i in \"${arr[@]}\"; do echo \"[$i]\"; done" },
	{ "for-substitution", "for i in \"$(echo a b)\" $(echo c d); do echo \"[$i]\"; done" },
	{ "for-ifs", "IFS=:; x=a:b; for i in $x; do echo \"[$i]\"; done" },
	{ "for-data", "x='a;b\"c'; for i in \"$x\" $x; do echo \"[$i]\"; done" },
	{ "for-keywords", "for i in \"a do b\" $(echo do done); do echo \"[$i]\"; done" },
	{ "for-quoted-glob", "for i in \"/de*\" /de[v]; do echo \"[$i]\"; done" },
	{ "for-braces-tilde", "for i in {1..3} {a,b}x ~/x; do echo \"[$i]\"; done" },
	{ "for-nested", "for i in \"a b\"; do for j in \"$i\" 'c d'; do echo \"[$j]\"; done; done" },
	{ "nested-quote-assign", "x=\"$(printf '\"; printf WRONG; \"')\"; echo \"[$x]\"" },
	{ "nested-quote-argument", "echo \"$(printf '\"; printf WRONG; \"')\"; echo OK" },
	{ "nested-quote-parens", "echo \"$(echo ')' \"(\")\" $(echo 'a)b' \"c)d\")" },
	{ "nested-quote-operators", "x=\"$(echo 'a;b' \"c&&d\")\"; echo \"[$x]\"" },
	{ "nested-quote-levels", "echo \"$(echo \"$(echo \"x  y\")\")\" \"z\"" },
	{ "nested-quote-pipe", "echo \"$(printf '\"|')\" | cat; echo b" },
	{ "nested-quote-if", "if [ \"$(printf '\"')\" = '\"' ]; then echo yes; fi" },
	{ "nested-quote-for", "for i in \"$(printf '\"a b')\"; do echo \"[$i]\"; done" },
	{ "nested-quote-group", "{ echo \"$(printf '\"}')\"; }" },
	{ "nested-quote-case", "case a in a) echo \"$(printf '\";;')\" $(echo ';;');; esac" },
	{ "nested-quote-alias", "alias zz=WRONG; echo \"$(printf '\";zz ')\"" },
	{ "nested-quote-subshell", "( echo \"$(printf '\")')\" )" },
	{ "nested-quote-backtick", "echo \"`echo 'a;b'`\"; echo z" },
	{ "nested-quote-process", "cat <(echo '\")') <(echo \"')\")" },
	{ "nested-comment", "echo \"$(echo a # it's )\n)\"; echo b" },
	{ "nested-case", "echo \"$(case a in a) echo q;; esac)\" $(echo case in esac)" },
	{ "nested-arithmetic", "echo $(( (1+2)*3 )) \"$((2*(3)))\"" },
	{ "long-option", "cat --show-ends /dev/null; echo OK" },

	/* Each command of a list is expanded when it runs, whatever stands
	 * between them and wherever the list is. */
	{ "lines", "x=1\ny=$x$x\n\n# note; echo WRONG\necho $y" },
	{ "for-lines", "for i in 1 2\ndo\nx=$i\necho $x\ndone\necho end$x" },
	{ "while-lines", "n=0\nwhile [ $n -lt 3 ]; do\nn=$((n+1))\nm=$n\necho $m\ndone" },
	{ "until-lines", "n=2\nuntil [ $n -eq 0 ]; do\nn=$((n-1))\necho $n\ndone" },
	{ "arithmetic-for-lines", "for ((i=0;i<3;i+=1)); do\nj=$((i*2))\necho $j\ndone" },
	{ "if-lines", "if x=1\n[ $x = 2 ]\nthen\necho WRONG\nelif y=2\n[ $y = 2 ]\nthen\nz=3\necho $z\nelse\necho WRONG\nfi" },
	{ "else-lines", "if false; then echo WRONG; else\nz=4\necho $z\nfi" },
	{ "case-lines", "case b in\na) echo WRONG ;;\nb)\nq=1\ncase $q in\n1) echo inner ;;\nesac\necho outer$q\n;;\n*) echo WRONG ;;\nesac\necho end" },
	{ "function-lines", "f() {\nx=$1\nif [ $x = a ]; then\nreturn 3\nfi\necho $x\n}\nf a\necho $?\nf b" },
	{ "function-next-line", "f()\n{\necho $1\n}\nf a" },
	{ "brace-lines", "x=1\n{\nx=2\necho $x\n}\necho $x" },
	{ "subshell-lines", "x=1\n( x=2\necho $x )\necho $x" },
	{ "nested-lines", "for i in 1 2; do\nif [ $i = 1 ]; then\nfor j in a b; do\nk=$i$j\necho $k\ndone\nfi\necho $i\ndone" },
	{ "keyword-arguments", "for i in 1 do; do echo done $i; if echo then; then echo fi; fi; done" },
	{ "quoted-lines", "for i in 1; do\nx='a\ndone\nb'\necho \"$x\"\ndone" },
	{ "commented-lines", "for i in 1 2; do # it's one\n# done\nx=$i # done\necho $x\ndone" },
	{ "operator-newline", "true &&\n\necho one\nfalse ||\n# note\necho two" },
	{ "after-compound", "if true; then echo a; fi; echo b; { echo c; } && echo d; (exit 3) || echo e" },
	{ "after-test", "[[ a == b ]] || echo no; [[ a == a ]] && echo yes" },
	{ "break-lines", "for i in 1 2 3; do\nif [ $i = 2 ]; then\nbreak\nfi\necho $i\ndone\necho after" },
	{ "continue-lines", "for i in 1 2 3; do\n[ $i = 2 ] && continue\necho $i\ndone" },
	{ "outer-loop", "for i in 1 2; do for j in a b c; do [ $j = b ] && continue 2; echo $i$j; done; echo WRONG; done; for i in 1 2; do for j in a; do break 2; done; echo WRONG; done" },
	{ "break-in-function", "f() { break 2>/dev/null; }; for i in 1 2; do f; echo $i; done" },
	{ "exit-in-loop", "while true; do exit 5; done; echo WRONG" },
	{ "data-is-not-a-line", "x='a\necho WRONG; echo WRONG'\nfor i in 1; do\ny=$x\necho \"$y\"\necho $y\ndone" },

	/* The operators of [[ ]] are the ones written in it.  An operand is
	 * expanded afterwards, without splitting or globbing. */
	{ "test-value-and", "x='a && b'; [[ $x == 'a && b' ]] && echo yes; [[ $x ]] && echo set" },
	{ "test-value-or", "x='a || z'; [[ z == $x ]] || echo no; x='1 || 1'; [[ $x -eq 0 ]] || echo no" },
	{ "test-value-equals", "x='='; [[ $x == '=' ]] && echo yes; x='a = a'; [[ $x == a ]] || echo no; [[ -n $x ]] && echo set" },
	{ "test-value-paren", "x=')'; [[ ( $x == ')' ) ]] && echo yes; x='( a'; [[ $x == '( a' ]] && echo yes" },
	{ "test-value-operators", "for x in -f ! '<' '>' == '=~' ']]' -n; do [[ $x == \"$x\" ]] && echo \"$x\"; [[ $x ]] && echo set; done" },
	{ "test-value-empty", "x=; [[ $x == '' ]] && echo empty; [[ -z $x ]] && echo z; [[ -n $x ]] || echo n; [[ $x ]] || echo bare; [[ $nope != a ]] && echo unset" },
	{ "test-value-blanks", "x='a  b '; [[ $x == 'a  b ' ]] && echo yes; [[ $x == a* ]] && echo pattern; [[ -n $x ]] && echo set" },
	{ "test-value-quotes", "x='\"a\"'; [[ $x == '\"a\"' ]] && echo yes; [[ $x == a ]] || echo no; x=\"'\"; [[ $x == \"'\" ]] && echo yes" },
	{ "test-value-backslash", "x='a\\b'; [[ $x == 'a\\b' ]] && echo yes; [[ $x == \"$x\" ]] && echo yes; p='a\\*'; [[ 'a*' == $p ]] && echo escaped" },
	{ "test-value-substitution", "x='$(echo WRONG >&2)`echo WRONG >&2`'; [[ $x == *WRONG* ]] && echo data; [[ $(printf 'a) && b') == 'a) && b' ]] && echo output" },
	{ "test-no-glob", "[[ * == '*' ]] && echo yes; x='*'; [[ $x == '*' ]] && echo yes" },
	{ "test-pattern", "p='a*'; [[ abc == $p ]] && echo pattern; [[ abc = $p ]] && echo pattern; [[ abc == \"$p\" ]] || echo literal; [[ 'a*' == \"$p\" ]] && echo same; [[ abc != \"$p\" ]] && echo differs" },
	{ "test-pattern-parts", "[[ abc == \"a\"* ]] && echo a; [[ abc == a\"*\" ]] || echo b; [[ 'a*' == a\\* ]] && echo c; [[ abc == 'a'?c ]] && echo d; [[ abc == [^b]bc ]] && echo e; [[ x.c == *.@(c|h) ]] && echo f" },
	{ "test-regex", "r='^(a|b)+$'; [[ abab =~ $r ]] && echo pattern \"${BASH_REMATCH[1]}\"; [[ abab =~ \"$r\" ]] || echo literal; [[ $r =~ \"$r\" ]] && echo same; [[ abc =~ a\".\"c ]] || echo dot; [[ abc =~ a\\.c ]] || echo dot" },
	{ "test-regex-word", "[[ 'a b' =~ (a b) ]] && echo group; [[ ab =~ x|b ]] && echo or; [[ ( ab =~ ^[[:alpha:]]+$ ) && a == a ]] && echo class; r='a b'; [[ 'xa b' =~ $r ]] && echo blank" },
	{ "test-short-circuit", "[[ a == b && $(echo WRONG >&2) == x ]]; echo $?; [[ a == a || $(echo WRONG >&2) ]]; echo $?" },
	{ "test-grouping", "[[ ! a == a || b == b ]] && echo a; [[ ! ( a == b ) && ( a == b || c == c ) ]] && echo b; [[ a==b ]] && echo word" },
	{ "test-brackets", "[[ 'a ]] b' == a* ]] && echo a; [[ 'x]]' == *\"]]\" ]] && echo b; x=']]'; [[ $x == ']]' ]] && echo c" },
	{ "test-lines", "[[ a == a &&\nb == b\n]] && echo yes" },
	{ "test-set", "x=; [[ -v x ]] && echo set; [[ -v nope ]] || echo unset" },

	/* A subscript is expanded and not split; what a value holds does not
	 * end it. */
	{ "index-variable", "arr=(a b c); i=1; echo ${arr[$i]} ${arr[${i}]} ${arr[i]} \"${arr[$i]}\"" },
	{ "index-arithmetic", "arr=(a b c); i=1; echo ${arr[$((i+1))]} ${arr[$i+1]} ${arr[i-1]} ${arr[$(echo 2)]}" },
	{ "index-in-loop", "arr=(a b c); i=0; while [ $i -lt 3 ]; do echo ${arr[$i]}; i=$((i+1)); done" },
	{ "index-assignment", "i=1; arr[$((i+1))]=x; arr[i]=y; arr[$i-1]=z; arr[i + 2]=w; echo ${arr[0]}${arr[1]}${arr[2]}${arr[3]}" },
	{ "index-assignments", "i=1; arr[$i]=a arr[$i+1]=\"b c\"; echo ${arr[1]} \"${arr[2]}\"; for i in 3 4; do arr[$i]=v$i; done; echo ${arr[3]} ${arr[4]}" },
	{ "index-negative", "arr=(a b c); i=-2; echo ${arr[-1]} ${arr[$i]}; arr[-1]=z; echo ${arr[2]}" },
	{ "index-of-value", "arr=(a b c); n=2; i=n; echo ${arr[$i]}; i='1+1'; echo ${arr[$i]}; i=; echo ${arr[$i]}" },
	{ "index-splitting", "arr=('a b' c); i=0; for x in \"${arr[$i]}\" ${arr[$i]}; do echo \"[$x]\"; done; x=${arr[$i]}; echo \"$x\"" },
	{ "element-length", "arr=(one three fifteen); i=2; echo ${#arr[$i]} ${#arr[i-1]} ${#arr[0]} ${#arr[9]} ${#arr[@]}; declare -A m; k='a b'; m[$k]=hello; echo ${#m[$k]} ${#m[\"a b\"]} ${#m[no]}" },
	{ "element-operators", "arr=(foo.c bar.txt); i=1; echo ${arr[$i]%.txt} ${arr[i]/bar/x} ${arr[$i]:1:2} ${arr[$i]^^} ${arr[9]:-none} ${arr[$i]:+set}; : ${arr[2]:=dd}; echo ${arr[2]}" },
	{ "key-variable", "declare -A m; k='a b'; m[$k]=1; m[\"c d\"]=2; m[e]=3; echo ${m[$k]} \"${m[$k]}\" \"${m[\"$k\"]}\" ${m[\"c d\"]} ${m['c d']} ${m[e]}" },
	{ "key-parts", "declare -A m; a=x; b=y; m[$a.$b]=1; m[$a\"$b\"]=2; m[${a}-${b}]=3; echo ${m[x.y]} ${m[xy]} ${m[$a-$b]}; for k in p q; do m[$k]=v$k; done; echo ${m[p]} ${m[q]}" },
	{ "key-operators", "declare -A m; k=a/b; m[$k]=1; m[c%d]=2; m[e:-f]=3; echo ${m[$k]} ${m[a/b]} ${m[c%d]} ${m[e:-f]} ${m[no]:-none}" },
	{ "key-is-data", "declare -A m; k='$(echo WRONG >&2)`echo WRONG >&2`'; m[$k]=v; echo \"${m[$k]}\"; k='x]=y; echo WRONG'; m[$k]=w; echo \"${m[$k]}\" ${#m[@]}" },
	{ "key-quotes", "declare -A m; k=\"it's\"; m[$k]=1; k='\"q\"'; m[$k]=2; k='a\\b'; m[$k]=3; for k in \"it's\" '\"q\"' 'a\\b'; do echo \"${m[$k]}\"; done" },
	{ "key-all", "declare -A m; k=@; m[$k]=at; k='*'; m[$k]=star; echo \"${m[$k]}\" \"${m[\"@\"]}\"" },
	{ "bracket-operand", "x=abc; echo ${x/[b]/Z} ${nope:-a[1]}" },

	/* A "!" that nobody typed at a prompt is no history. */
	{ "exclamation-1", "echo \"alert !touch\" [!a-c] '!x' \"a!b\" \\!x \"\\!\"; case x in [!a-c]) echo y;; esac; x=abd; echo ${x/[!d]/Z}; [[ x == [!a-c] ]] && echo z" },
	{ "exclamation-2", "echo hi!; echo \"a!b\" !x '!y'; [ ! -e /nope ] && echo ok; case x in [!a-z]*) echo no;; *) echo z;; esac" },
	{ "exclamation-3", "f() { echo \"f!! $1\"; }; f a!b; echo !$; echo !!:p" },
	{ "exclamation-4", "echo \"$(echo \"a!b\")\" $(echo '!!'); [[ ! a == b ]] && echo n; [[ -n $! ]] || echo e" },
	{ "exclamation-5", "a=\"x!y\"; echo ${a#*!} ${a/!/.} \"${a%!*}\"" },

	/* x=$(cmd) has the status of cmd. */
	{ "substitution-status-1", "x=$(false); echo $?; x=$(exit 3) y=1; echo $?; x=$(exit 3) y=$(true); echo $?" },
	{ "substitution-status-2", "x=$(false) || echo handled; x=$(true) || echo no; if x=$(false); then echo no; else echo else; fi" },
	{ "substitution-status-3", "$(false); echo $?; $(exit 3) || echo h; `false`; echo $?; $nope; echo $?" },
	{ "substitution-status-4", "a=($(false)); echo $?; a[1]=$(exit 4); echo $?; export x=$(false); echo $?" },
	{ "substitution-status-5", "x=$(false) >/dev/null; echo $?; x=1; echo $?; x=$(false) true; echo $?" },
	{ "substitution-status-6", "x=$(exit 3) || echo \"h $?\"; x=$(true) && echo ok; x=$(exit 4); echo $?; y=1; echo $?" },
	{ "substitution-status-7", "x=$(exit 3) y=$(true); echo $?; x=a$(exit 5)b; echo $? $x; x=`exit 6`; echo $?; a[1]=$(exit 7); echo $?" },
	{ "substitution-status-8", "! { false; }; echo $?; ! [[ a == a ]]; echo $?; ! (exit 1); echo $?; ! false | true; echo $?; ! f() { :; }; ! x=$(false); echo $?" },
	{ "substitution-status-9", "$(false); echo $?; $empty; echo $?; $(exit 3) >/dev/null; echo $?; x=$(exit 4) >/dev/null; echo $?; $(echo echo hi); echo $?" },

	/* set -e, which is not for a command whose status is looked at. */
	{ "errexit-1", "set -e; x=$(false); echo no" },
	{ "errexit-2", "set -e; x=$(false) || echo handled; echo after" },
	{ "errexit-3", "set -e; if false; then :; fi; false || true; ! true; while false; do :; done; echo after; false; echo no" },
	{ "errexit-4", "set -e; x=$(false; echo hi); echo $x" },
	{ "errexit-5", "set -e; x=$(false); echo no" },
	{ "errexit-6", "set -e; if false; then echo a; else echo b; fi; false || echo c; while false; do :; done; ! true; echo d; false; echo no" },
	{ "errexit-7", "set -e; f() { false; echo in; }; f || echo no; if f; then echo t; fi; f; echo no" },
	{ "errexit-8", "set -e; (exit 3); echo no" },
	{ "errexit-9", "set -e; [[ a == b ]]; echo no" },
	{ "errexit-10", "set -e; ((0)); echo no" },
	{ "errexit-11", "set -e; { false; echo no; }" },
	{ "errexit-12", "set -e; false | true; echo pipe; true | false; echo no" },
	{ "errexit-13", "set -e; echo $(false; echo hi); x=$(false; echo hi); echo $x" },
	{ "errexit-14", "set -e; for i in 1 2; do [ $i = 1 ] && echo $i; done; echo end" },
	{ "errexit-15", "set -e; for i in 1 2; do [ $i = 1 ] || echo $i; false; done; echo end" },
	{ "errexit-16", "set -e; ( false || true; echo s ); echo e" },
	{ "errexit-17", "set -e; ( false; echo s ) || echo caught; echo e" },

	/* Loops, groups and functions as parts of a pipeline, and redirected. */
	{ "missing-command-in-pipeline", "{ nosuch_command | cat; } 2>/dev/null; echo $? ${PIPESTATUS[0]}; echo a | nosuch_command 2>/dev/null; echo $?" },
	{ "missing-command-redirected", "nosuch_command 2>/dev/null; echo $?" },
	{ "missing-redirect-target", "cat 2>/dev/null </nonexistent; echo $?; { cat; } 2>/dev/null </nonexistent; echo $?" },
	{ "missing-list-word", "{ (echo ${q?m}); echo \"s $?\"; x=$(echo ${q?m}); echo \"s $?\"; } 2>/dev/null" },
	{ "test-operands", "{ [ a b ]; echo $?; [ a b c ]; echo $?; [ 1 -eq x ]; echo $?; [ 01 -eq 1 ]; echo $?; [ -e = x ]; echo $?; [ a = a b ]; echo $?; [ ! a = a ]; echo $?; } 2>/dev/null" },
	{ "function-redirected", "f() { echo o; echo e >&2; }; { f 2>/dev/null; f >/dev/null 2>&1; f | cat; f 2>&1 | sort; } 2>/dev/null" },
	{ "compound-pipeline-1", "printf 'a\\nb' | { while read x; do echo \"$x\"; done; echo \"[$x]\"; }" },
	{ "compound-pipeline-2", "printf '1\\n2\\n' | while read x; do echo \"got $x\"; done" },
	{ "compound-pipeline-3", "echo 'a b' | { read x y; echo $y-$x; }" },
	{ "compound-pipeline-4", "echo a | (cat; echo b) | cat" },
	{ "compound-pipeline-5", "printf '%s\\n' b a | if true; then sort; fi" },
	{ "compound-pipeline-6", "echo a | case a in a|b) cat;; esac" },
	{ "compound-pipeline-7", "for i in 1 2; do echo $i; done | cat -n" },
	{ "compound-pipeline-8", "for i in 1 2; do echo $i; done | while read x; do echo \"<$x>\"; done | sort -r" },
	{ "compound-pipeline-9", "{ echo a; echo b >&2; } |& sort" },
	{ "compound-pipeline-10", "echo a | while read x; do exit 3; done; echo $? ${PIPESTATUS[0]}" },
	{ "compound-pipeline-11", "true | (exit 3) | { cat; exit 4; }; echo \"${PIPESTATUS[@]}\"" },
	{ "compound-pipeline-12", "set -o pipefail; (exit 3) | { cat; }; echo $?" },
	{ "compound-pipeline-13", "f() { echo \"f$1\"; cat; }; echo x | f 1 | cat; f 2 </dev/null | cat" },
	{ "compound-pipeline-14", "! { false; }; echo $?; ! [[ a == b ]]; echo $?; if ! [[ a == b ]]; then echo ok; fi; ! (exit 3) && echo z" },
	{ "compound-pipeline-15", "! true | { false; }; echo $?" },
	{ "compound-pipeline-16", "d=$(mktemp -d); { echo a; echo b; } >$d/out; cat $d/out; while read x; do echo \"l$x\"; done <$d/out; for i in 1; do echo $i; done >>$d/out; cat <$d/out; rm -r \"$d\"" },
	{ "compound-pipeline-17", "{ if true; then echo a; fi 2>&1 >/dev/null; case a in a) echo b;; esac 1>&2; { echo z; } > /dev/null; } 2>/dev/null" },
	{ "compound-pipeline-18", "while read a b; do echo $b; done <<< \"1 2\"; while read x; do echo $x; done < <(printf 'q\\nr\\n')" },
	{ "compound-pipeline-19", "n=0; while read x; do n=$((n+1)); done <<< $'a\\nb'; echo $n" },
	{ "compound-pipeline-20", "{ { cat; } < /nonexistent 2>/dev/null; echo $?; } 2>/dev/null" },
	{ "compound-pipeline-21", "umask 22; umask | cat; pwd | cat >/dev/null; echo -e 'a\\tb' | cat; cd / | cat; [ -n \"$PWD\" ] && echo k; export zz=1; export -p | grep -c zz" },
	{ "compound-pipeline-22", "echo a |\n { cat; }" },
	{ "compound-pipeline-23", "echo é; x=é; echo \"$x\" | cat; printf '%s\\n' é" },
	{ "compound-pipeline-24", "if true; then echo a; fi | cat; if false; then :; else echo b; fi | { cat; }" },
	{ "compound-pipeline-25", "d=$(mktemp -d); echo a >| $d/o2; cat $d/o2; { echo b; } >| $d/o2 | cat; cat $d/o2; rm -r \"$d\"" },
	{ "compound-pipeline-26", "printf 'a b\\nc\\n' | while read x y; do echo \"$y-$x\"; done" },
	{ "compound-pipeline-27", "printf '1\\n2\\n' | { read a; read b; echo $b$a; } | cat; echo ${PIPESTATUS[@]}" },
	{ "compound-pipeline-28", "for i in 3 1 2; do echo $i; done | sort | (cat; echo z) | tr z y" },
	{ "compound-pipeline-29", "if true; then echo a; fi | cat; case x in x) echo c;; esac | tr c d; { echo e; } |& cat" },
	{ "compound-pipeline-30", "echo q | if read v; then echo \"got $v\"; fi; echo q | while read v; do exit 4; done; echo $?" },
	{ "compound-pipeline-31", "f() { cat; echo \"n$#\"; return 3; }; echo in | f a b; echo $?; echo in | f a b | tr a-z A-Z; f <<<here x" },
	{ "compound-pipeline-32", "{ echo a; echo b >&2; } 2>&1 | sort; { echo a; } >/dev/null; for i in 1 2; do echo $i; done > /dev/null; echo done" },
	{ "compound-pipeline-33", "( echo a; echo b >&2 ) 2>/dev/null; while read l; do echo \"[$l]\"; done <<<\"x y\"; if true; then cat; fi <<< zz" },
	{ "compound-pipeline-34", "{ for i in 1; do echo $i; done 2>&1 >/dev/null | cat; { echo x; } < /nonexistent; echo $?; } 2>/dev/null" },
	{ "compound-pipeline-35", "sleep 0 & wait; echo ok; { echo bg; } >/dev/null & wait; echo $?" },
	{ "compound-pipeline-36", "echo a & wait; for i in 1 2; do echo $i; done | cat & wait; echo k" },
	{ "compound-pipeline-37", "yes | while read x; do echo $x; break; done; yes | head -1; echo ${PIPESTATUS[1]}" },
	{ "compound-pipeline-38", "set -o pipefail; false | { cat; }; echo $?; { exit 3; } | cat; echo $?" },
	{ "compound-pipeline-39", "echo a | cat | while read x; do echo $x; done | { read y; echo \"<$y>\"; }" },
	{ "compound-pipeline-40", "while read x; do echo $x; done < <(echo no) 2>/dev/null; echo r" },
	{ "compound-pipeline-41", "echo x | (read a; echo $a) ; echo \"a|b\" | while read x; do echo \"$x|\"; done; echo 'x;y' | { cat; }" },
	{ "compound-pipeline-42", "seq 3 | while read x; do [ $x = 2 ] && continue; echo $x; done; seq 5 | while read x; do [ $x = 3 ] && break; echo $x; done" },
	{ "compound-pipeline-43", "printf 'a\\\\tb  c  \\nq' | { read -r x y; echo \"$x|$y|\"; read z; echo \"$? $z\"; read w; echo \"$?.$w.\"; }" },
	{ "compound-pipeline-44", "printf '  a b  \\n' | { IFS= read -r x; echo \"[$x]\"; }; echo 'a:b::c' | { IFS=: read p q r; echo \"$p $q $r\"; }; echo 'a\\ b c' | { read x y; echo \"$x-$y\"; }" },
	{ "compound-pipeline-45", "echo 'x y' | { read; echo \"<$REPLY>\"; }; echo abcdef | { read -n 3 x; read y; echo $x $y; }; read x <<< \"a b\"; echo $x; read -z 2>/dev/null; echo $?; read 1a </dev/null 2>/dev/null; echo $?" },
	{ "compound-pipeline-46", "printf 'a\\\\\\nb\\nc\\n' | { read x; echo $x; read x; echo $x; }; printf 'a,b,\\n' | { IFS=, read x y; echo \"$x.$y\"; }; printf 'a,b,\\n' | { IFS=, read x y z; echo \"$x.$y.$z.\"; }" },
	{ "compound-pipeline-47", "case a.b in *.?|z) echo m;; esac; case 'a|b' in 'a|b'|c) echo bar;; esac; case x in (x) echo paren;; esac" },
	{ "compound-pipeline-48", "{ echo a >&2 | cat; { echo e >&2; } 2>&1 | cat; echo a >| /dev/null; echo ok; } 2>/dev/null" },
	{ "compound-pipeline-49", "{ f() { echo o; echo e >&2; }; f 2>/dev/null; f >/dev/null 2>&1; f | cat 2>/dev/null; f 2>&1 | sort; } 2>/dev/null" },

	/* ${...} and its operators. */
	{ "parameter-1", "x=1; echo \"${x+set}\" ${y+no} ${y-def} \"${x-def}\" ${y=asg} $y" },
	{ "parameter-2", "x=; echo \"[${x+set}][${x-def}][${x=q}][${x:-n}]\"" },
	{ "parameter-3", "x=abcd; echo \"${x: -2}\" ${x: 1:2} ${x:1:-1} ${x:(-3):2} ${x:0} ${x:1}" },
	{ "parameter-4", "x=abcd; i=1; echo ${x:$i} ${x:i:2} ${x:$((i+1))} ${x:$i:$i+1}" },
	{ "parameter-5", "set -- a b c d; echo \"${@:2}\" \"${@:2:2}\" ${*:3}" },
	{ "parameter-6", "a=(a 'b c' d); echo \"${a[@]:1}\" \"${a[@]:0:2}\" ${a[@]: -1}" },
	{ "parameter-7", "a=(a 'b c'); printf '<%s>' \"${a[@]+\"${a[@]}\"}\"; echo; unset b; printf '<%s>' ${b[@]+\"${b[@]}\"}; echo" },
	{ "parameter-8", "a=(a b); echo \"${a[@]:-none}\" \"${b[@]:-none}\" \"${a+set}\" \"${a[1]+set}\" \"${a[5]+set}\" \"${a[5]-d}\"" },
	{ "parameter-9", "printf '<%s>' ${x:-\"a b\"} \"${x:-\"a b\"}\" ${x:-'c d'} ${x:-a b}; echo" },
	{ "parameter-10", "x=1; printf '<%s>' ${x:+\"a b\"} ${x:+a b}; echo" },
	{ "parameter-11", "echo ${x?msg}; echo no" },
	{ "parameter-12", "echo ${x:?msg}; echo no" },
	{ "parameter-13", "set -u; echo ${x}; echo no" },
	{ "parameter-14", "set -u; echo ${x-ok} ${x:-ok} ${x+ok}; echo yes" },
	{ "parameter-15", "v=x; x=1; echo ${!v}; echo \"$!\"" },
	{ "parameter-16", "unset x; echo \"${x-$(echo a b)}\" ${x+$(echo WRONG >&2)}; echo \"${x-a}b\" ${x--1}" },
	{ "parameter-17", "x=a+b; echo ${x} ${x+a:-b} ${x-a#b}; y=a-b; echo ${y%-*} ${y/-/+} ${y#*-}" },
	{ "parameter-18", "x=5; echo $((x+${x-1})) ${x:+$x}" },
	{ "parameter-19", "x=5; echo ${x+w} ${y+w} ${y-d} ${x:+a b} ${y:=z} $y ${#y} \"${x+a  b}\" ${n=q} $n" },
	{ "parameter-20", "echo ${x?} ; echo no" },
	{ "parameter-21", "echo ${x:?custom message}; echo no" },
	{ "parameter-22", "x=; echo \"${x?ok}|${x:-e}|${x-e}|${x:+n}|${x+s}\"; echo \"${x:?}\"; echo no" },
	{ "parameter-23", "set -u; echo ${x-ok} ${x:-ok2}; echo ${x}; echo no" },
	{ "parameter-24", "set -u; x=(a); echo ${x[0]} ${#x[@]}; echo ${x[3]}; echo no" },
	{ "parameter-25", "x=abcdef; echo ${x:2} ${x:2:2} ${x: -2} ${x:(-3):2} ${x:1:-1} ${x:9}. ${x:0:0}. ${x:1+1:x?1:2}" },
	{ "parameter-26", "x=abcdef; i=2; echo ${x:$i} ${x:i} ${x:$((i+1)):1} ${x:i:i} \"${x:$i:1}\"; echo ${x:2:-9}; echo no" },
	{ "parameter-27", "set -- a b c d; echo ${@:2} ${@:2:2} \"${@: -1}\" ${*:3} ${#} ${#@} ${#*} ${@} \"${*}\" ${1} ${4}" },
	{ "parameter-28", "set -- a \"b c\"; for i in \"${@:1}\"; do echo \"<$i>\"; done; for i in \"${@-x}\"; do echo \"[$i]\"; done; for i in \"${@+\"$@\"}\"; do echo \"{$i}\"; done" },
	{ "parameter-29", "set --; for i in \"${@}\" \"${@:1}\" \"${@+x}\"; do echo \"<$i>\"; done; echo \"${@-none}\" ${1-one} $#" },
	{ "parameter-30", "a=(1 \"2 3\" 4); for i in \"${a[@]:1}\"; do echo \"<$i>\"; done; echo ${a[@]:0:2} ${a[*]: -1} ${a} ${#a} ${a[@]#1} \"${a[@]/2/x}\"" },
	{ "parameter-31", "a=(); echo \"${a[@]:-none}\" ${a[@]+yes} \"n${a[@]}\"; b=(\"${a[@]+\"${a[@]}\"}\"); echo ${#b[@]}; a=(x y); b=(\"${a[@]+\"${a[@]}\"}\"); echo ${#b[@]}" },
	{ "parameter-32", "x=\"a b\"; for i in ${y:-\"a b\" c}; do echo \"<$i>\"; done; for i in ${y:-$x}; do echo \"[$i]\"; done; for i in \"${y:-$x 'q'}\"; do echo \"{$i}\"; done" },
	{ "parameter-33", "echo ${y:-'a  b'} \"${y:-'a  b'}\" ${y:-\\}} \"${y:-\\}}\" \"${y:-\"a  b\"}\" ${y:-${z:-deep}} ${y:-$(echo sub)} ${y:-*nope}" },
	{ "parameter-34", "x=foo.tar.gz; e=.gz; echo ${x%.*} ${x%%.*} ${x#*.} ${x##*.} ${x%$e} ${x%\"$e\"} ${x%[z]} ${x%%[.]*} ${x/tar/zip} ${x//[ao]/_}" },
	{ "parameter-35", "x='a*b*c'; echo \"${x#a\\*}\" \"${x%'*c'}\" \"${x//\\*/-}\" \"${x//'*'/+}\" \"${x/%c/d}\" \"${x/#a/d}\" \"${x/b}\" \"${x//b/}\"" },
	{ "parameter-36", "x=/usr/bin/foo; echo ${x//\\//:} ${x##*/} ${x%/*} ${x/\\/usr/\"/opt x\"} \"${x//\"/\"/ }\"; p=/usr; echo ${x#$p} ${x/$p/~}" },
	{ "parameter-37", "x=hello; echo ${x^} ${x^^} ${x^^[el]} ${x,} ; y=HELLO; echo ${y,} ${y,,} ${y,,[HE]}; a=(ab cd); echo ${a[@]^} ${a[@]%b}" },
	{ "parameter-38", "x=y; y=v; echo ${!x} ${!x-n} ${!z-n}; echo $! ; xy=1; xz=2; echo ${!x*}" },
	{ "parameter-39", "echo ${x!y}; echo no" },
	{ "parameter-40", "echo ${}; echo no" },
	{ "parameter-41", "true; echo ${?} ${$} | grep -c '^0 [0-9]*$'; false; echo ${?:-x}; _a=1; echo $_a ${_a}" },
	{ "parameter-42", "echo $((x+1)) ; x=3; echo $(($x*2)) $((${x}+${y:-4})) $((x>2?1:0)); ((x==3)) && echo eq" },
	{ "parameter-43", "for i in ${q?gone}; do echo $i; done; echo no" },
	{ "parameter-44", "{ (echo ${q?m}); echo \"s $?\"; x=$(echo ${q?m}); echo \"s $?\"; } 2>/dev/null" },
	{ "parameter-45", "echo ${x:=5} ${x:=6}; : ${v:=\"a b\"}; echo \"$v\"; : \"${w:=$v c}\"; echo \"$w\"; : ${t:=~}; [ \"$t\" = \"$HOME\" ] && echo tilde; b[2]=; : ${b[2]:=k}; echo ${b[2]}" },
	{ "parameter-46", "IFS=:; x=a:b; for i in ${x} ${y-$x} \"${y-$x}\"; do echo \"<$i>\"; done; set -- p q; echo \"$*\" \"${*:1}\"" },

	/* read */
	{ "read-1", "read a b <<< \"1 2 3\"; echo \"$a|$b\"" },
	{ "read-2", "read -r a b <<< \"  1   2  3  \"; echo \"$a|$b\"" },
	{ "read-3", "IFS=: read a b c <<< \"x::y:z\"; echo \"$a|$b|$c\"" },
	{ "read-4", "read <<< \"  hi  there \"; echo \"[$REPLY]\"" },
	{ "read-5", "read a <<< 'x\\ y\\\\z'; echo \"[$a]\"; read -r a <<< 'x\\ y'; echo \"[$a]\"" },
	{ "read-6", "read a b <<< 'x\\ y z'; echo \"[$a][$b]\"" },
	{ "read-7", "read a <<< x; read b <<< y; echo $a$b" },
	{ "read-8", "echo a b | read x; echo \"[$x]\"" },
	{ "read-9", "echo a:b | IFS=: read x y; echo b a | LC_ALL=C tr ' ' '\\n' | LC_ALL=C sort" },
	{ "read-10", "x=1; echo 5 | read x; echo $x; echo a | x=2; echo $x; x=3 | cat; echo $x" },
	{ "read-11", "cat <<< \"&1\"; cat <<< 'it'\"'\"'s'; read x <<< '&-'; echo \"$x\"" },

	/* unset of arrays, elements and functions. */
	{ "unset-1", "set -- a b c d; echo ${#} ${@} ${*} ${1} ${#@} ${?} \"${1+set}\" \"${9-unset}\"" },
	{ "unset-2", "declare -A m; m[a]=1; m[b]=2; unset \"m[a]\"; echo ${#m[@]} ${m[b]}" },
	{ "unset-3", "a=(x y z); unset 'a[1]'; echo \"${a[@]}\" ${#a[@]}" },
	{ "unset-4", "a=(x y); unset a; echo \"[${a[@]}]\" ${#a[@]}" },
	{ "unset-5", "declare -A m; m[a]=1; unset m; echo ${#m[@]}" },
	{ "unset-6", "f() { echo hi; }; unset -f f; f 2>/dev/null; echo $?" },
	{ "unset-7", "f() { echo hi; }; unset f; f 2>/dev/null; echo $?" },
	{ "unset-8", "unset f; f() { :; }; unset -f f; type f >/dev/null 2>&1 || echo gone; x=1; f() { echo fn; }; unset f; f 2>/dev/null; echo $?" },
	{ "unset-9", "declare -A m; m[a]=1; m[b]=2; unset 'm[a]'; echo ${#m[@]} ${m[b]}. ${m[a]}.; unset m; echo ${#m[@]}." },
	{ "unset-10", "a=(1 2 3); unset 'a[1]'; echo ${#a[@]} ${a[@]} ${!a[@]} ${a[2]} ${a[1]-hole}; a[1]=x; echo ${a[@]}; unset a; echo ${a[@]-none}; unset nosuch; echo $?" },
	{ "unset-11", "a=(1 2 3); unset 'a[2]'; echo ${a[-1]} ${#a[@]}; for i in \"${a[@]}\"; do echo $i; done" },

	/* [ ] by the number of its arguments. */
	{ "test-1", "[ \"!\" = \"!\" ] && echo y; [ \"(\" = \"(\" ] && echo y; [ -f = -f ] && echo y; [ -n = -n ] && echo y; [ \"!\" ] && echo y; [ -n ] && echo y; [ ! \"\" ] && echo y; [ ! -n ] || echo n" },
	{ "test-2", "[ \"\" = \"\" ] && echo y; [ a = a -a b = b ] && echo y; [ ! a = b ] && echo y; [ \"(\" a = a \")\" ] && echo y" },
	{ "test-3", "[ a b ] 2>/dev/null; echo $?; [ a b c ] 2>/dev/null; echo $?; [ x -eq 1 ] 2>/dev/null; echo $?" },
	{ "test-4", "[ ]; echo $?; [ x ]; echo $?; [ -n ]; echo $?; [ -z \"\" ]; echo $?; [ \"(\" ]; echo $?; [ ! ]; echo $?; [ ! \"\" ]; echo $?; [ -f = -f ]; echo $?" },
	{ "test-5", "{ [ a b ]; echo $?; [ a b c ]; echo $?; [ 1 -eq x ]; echo $?; [ 01 -eq 1 ]; echo $?; [ -e = x ]; echo $?; [ a = a b ]; echo $?; [ ! a = a ]; echo $?; } 2>/dev/null" },
	{ "test-6", "[ \"\" -a x ]; echo $?; [ \"\" -o x ]; echo $?; [ -z \"\" -a -n x ]; echo $?; test -d / -a ! -f /; echo $?; [ / -ef /. ]; echo $?; x=\"!\"; [ \"$x\" = a ]; echo $?" },

	/* case patterns, quoted and not. */
	{ "case-1", "x=\"a b\"; case $x in \"a b\") echo 1;; esac; case \"*\" in \"*\") echo star;; esac; case ab in \"a*\") echo no;; a[bc]) echo br;; esac; p='a*'; case abc in $p) echo v;; esac; case abc in \"$p\") echo no;; *) echo lit;; esac" },

	/* Here-strings, arithmetic, background commands. */
	{ "shell-1", "x=1; echo a | { read x; }; echo $x" },
	{ "shell-2", "{ cat < /nonexistent 2>/dev/null; echo $?; } 2>/dev/null" },
	{ "shell-3", "a=1; { a=2; } | cat; echo $a; (a=3); echo $a; { a=4; }; echo $a" },
	{ "shell-4", "x=5; f() { echo $1 $#; set -- q w e; echo $#; }; set -- m n; f a; echo $1 $2 $# $3." },
	{ "shell-5", "x=1; x=2 eval 'echo $x'; echo $x; A=1 B=$(echo 2) env | grep -c '^[AB]='; echo a | A=5 sh -c 'echo $A; cat'" },
	{ "shell-6", "if exit 3; then echo a; else echo b; fi; echo c" },
	{ "shell-7", "while exit 2; do :; done; echo c" },
	{ "shell-8", "f() { while return 4; do :; done; }; f; echo $?; f() { if return 5; then :; fi; echo n; }; f; echo $?" },

	/* The shell may have seen the end of a job before `wait` asks. */
	{ "wait-ended-job", "{ exit 4; } & /bin/sleep 0.1; true; wait $!; echo $?; /bin/false & /bin/sleep 0.1; true; wait $!; echo $?" },

	/* What a copy of the shell has of it; see compare_bash_threaded(). */
	{ "copy-variables", "a=1; export b='x  y'; c=; echo \"$(echo \"$a|$b|${c-unset}|${d-unset}\")\"; (env | grep -c '^a='; env | grep '^b=')" },
	{ "copy-arrays", "a=(p '' 'q r'); unset 'a[0]'; echo \"$(echo \"${#a[@]} ${!a[@]} ${a[2]} ${a[0]-unset}\"; printf '<%s>' \"${a[@]}\")\"" },
	{ "copy-maps", "declare -A m; m[k]='v  w'; m['a b']=2; echo \"$(echo \"${m[k]}|${m['a b']}|${#m[@]}\")\"" },
	{ "copy-namerefs", "x=1; declare -n r=x; echo \"$(r=2; echo $x) $x\"" },
	{ "copy-functions", "f() { echo \"$1:$#:$x\"; }; g() { f \"$@\" | cat; }; x=5; echo \"$(g a b)\"; f z | cat" },
	{ "copy-positional", "set -- 'a b' c; echo \"$(echo $# \"$1\"; shift; echo $1)\" $#" },
	{ "copy-status", "false; echo \"$(echo $?)\"; (exit 7); (echo $?); (exit 3) | true; echo ${PIPESTATUS[0]}" },
	{ "copy-options", "set -u; (echo ${nope}; echo no) 2>/dev/null; echo $?; set -o pipefail; (false | true); echo $?" },
	{ "copy-attributes", "f() { local r=2; echo $r; }; readonly r=1; (f 2>/dev/null)" },
	{ "copy-directory", "cd /; (/bin/pwd; cd /tmp; /bin/pwd); /bin/pwd; umask 027; (umask)" },
	{ "copy-descriptors", "{ (cat <&7); echo a | { cat; echo b >&2; } 2>&1 | cat; } 7<<< inherited" },
	{ "copy-bytes", "x=\xff; echo \"$(echo \"$x\")\" | od -An -tx1" },
	{ "copy-nested", "x=1; echo $(x=2; echo $(x=3; echo $x) $x; (x=4; echo $x | cat)) $x" },
	{ "copy-background", "f() { echo f; }; { f; echo g; } > /dev/null & wait $!; echo $?; (sleep 0; exit 4) & wait $!; echo $?" },
	{ "copy-process-substitution", "x=1; f() { echo \"f$x\"; }; cat <(f) <(echo $x; echo 2)" }
};

/* Run as one text and, as a script file is, by its lines. */
static const ShellCase scripts[] = {
	/* A `<<` that starts no here-document */
	{ "shift", "echo $((1 << 2))\n(( x = 1 << 3 ))\necho $x\n(( x <<= 1 )); echo $x\necho $(( (1<<2) + 1 ))\n" },
	{ "shift-condition", "if (( 1 << 2 )); then echo y; fi\nfor ((i=1; i < 1<<3; i=i<<1)); do echo $i; done\necho z\n" },
	{ "shift-index", "a=(p q r s t)\na[1<<2]=u\necho ${a[4]} \"$((1<<1))\"\n" },
	{ "quoted-operator", "echo \"a << b\" 'c <<d' e\\<\\<f # <<g\necho h\n" },
	{ "here-string", "cat <<<a\ncat <<< \"b <<c\"\necho d\n" },
	{ "substitution-shift", "echo \"$(( $(echo 3) << 1 ))\" ${x:-<<y}\necho z\n" },

	/* and one whose delimiter is the end of a command */
	{ "here-pipe", "cat <<E|cat\na\nE\necho b\n" },
	{ "here-file", "cat <<E>/dev/null\na\nE\ncat <<E>&2 2>/dev/null;echo b\na\nE\n(cat <<E)\nc\nE\n" },
	{ "here-list", "cat <<E&&echo b\na\nE\ncat <<E;echo c\nd\nE\n" },
	{ "here-delimiters", "cat << 'A B'\n$x\nA B\ncat <<\"E\"F\n$x\nEF\ncat <<\\G\n$x\nG\ncat <<-H\n\ta\n\tH\n" },
	{ "here-two", "cat <<A; cat <<B\n1\nA\n2\nB\ncat <<A <<B\n1\nA\n2\nB\n" },
	{ "here-empty", "cat <<E\nE\ncat <<E\n\n\nE\necho a\n" },
	{ "here-loop", "for i in 1 2; do\ncat <<E\n<$i>\nE\ndone\nwhile read x; do echo $x; done <<E\na\nb\nE\n" },
	{ "here-function", "f() {\ncat <<E\n[$1]\nE\n}\nf a; f b\nif cat <<E\nq\nE\nthen echo t; fi\n" },
	{ "here-substitution", "x=$(cat <<E\na  b\nE\n)\necho \"$x\"\n" },
	{ "here-quoted-substitution", "echo \"$(cat <<'E'\nit's a ) \\\"\nE\n)\" b\nx=\"$(cat <<E\n$((1+1))\nE\n)\" y=3; echo $x$y\n" },
	{ "open-substitution", "echo \"$(\necho a # )\n)\" \"\\$(\" '$(' # $(\nfor i in $(\necho b c\n); do echo $i; done\necho $((1 +\n2))\n" },
	{ "here-like-code", "cat <<E\n#include <x.h>\nint main(void) {\nif foo; then\nE\necho a\n" },

	/* A command goes on in the next line for more than a compound command */
	{ "lines-in-quotes",
	  "x=\"one  \n"
	  "   two\n"
	  "three\"\n"
	  "echo \"$x\"\n"
	  "y='a\n"
	  "  b $x \"\n"
	  "c'\n"
	  "echo \"$y\" | cat -A\n"
	  "echo \"first $(echo in\n"
	  "echo \"deep  \n"
	  " x\") last\"\n"
	  "echo $'tab\\t\n"
	  "next' | cat -A\n"
	  "if true; then\n"
	  "\tz=\"p\n"
	  "\tq  \n"
	  "\tr\"\n"
	  "\techo \"$z\" | cat -A\n"
	  "fi\n"
	  "printf '%s\\n' \"a # not\n"
	  " a comment\" # it's one\n"
	  "echo `echo back\n"
	  "echo tick`\n"
	  "echo \"${x#one\n"
	  "}\" done\n"
	  "echo it\\'s fine\n"
	  "echo end \\\n"
	  "\tjoined\n"
	  "echo end\\\n"
	  "joined2\n" },
	{ "lines-after-operators",
	  "f=$(mktemp)\n"
	  "echo b a |\n"
	  "\ttr ' ' '\\n' |\n"
	  "\n"
	  "\t# in between\n"
	  "\tsort\n"
	  "true &&\n"
	  "\techo yes\n"
	  "false ||\n"
	  "\techo no\n"
	  "echo one two \\\n"
	  "\tthree\n"
	  "false || false ||\n"
	  "  echo last\n"
	  "echo 'a |'\n"
	  "echo x\\|\n"
	  "echo \"&&\"\n"
	  "echo hi >| $f; cat $f\n"
	  "echo end # a | \n"
	  "echo really\n"
	  "echo back\\\\\n"
	  "echo \"q\\\\\"\n"
	  "rm $f\n" },
	{ "lines-in-arrays",
	  "a=(\n"
	  "\tone\n"
	  "\t\"two words\"   # it's a comment\n"
	  "\t'three'\n"
	  "\t$(echo four five)\n"
	  "\tif case\n"
	  ")\n"
	  "echo ${#a[@]} \"${a[1]}\" \"${a[@]: -2}\"\n"
	  "b=(1 2\n"
	  " 3)\n"
	  "b+=(4 \"5 6\")\n"
	  "echo ${#b[@]} \"${b[4]}\"\n"
	  "b+=(\n"
	  " seven\n"
	  ")\n"
	  "echo \"${b[*]}\"\n"
	  "s=x\n"
	  "s+=(y)\n"
	  "echo \"${s[@]}\"\n"
	  "e=()\n"
	  "e+=(\"a b\")\n"
	  "echo ${#e[@]} \"${e[0]}\"\n"
	  "for i in 1 2 3; do e+=(\"$i\"); done\n"
	  "echo \"${e[@]}\"\n"
	  "declare -A m\n"
	  "m[k]=a\n"
	  "m[k]+=b\n"
	  "m[z]+=c\n"
	  "echo \"${m[k]}${m[z]}\"\n"
	  "b[1]+=zz\n"
	  "b+=Q\n"
	  "echo ${b[0]} ${b[1]}\n"
	  "c=(\"*\" \"a\\\"b\" 'c$d')\n"
	  "c+=(\"${c[@]}\")\n"
	  "printf '<%s>' \"${c[@]}\"; echo\n" },
	{ "lines-in-groups",
	  "f=$(mktemp)\n"
	  "{\n"
	  "\techo a\n"
	  "\techo b\n"
	  "} | sort -r\n"
	  "{\n"
	  "\t# a comment\n"
	  "\tx=1\n"
	  "\techo $x\n"
	  "}\n"
	  "{ echo one\n"
	  "  echo two; }\n"
	  "{\n"
	  "\tif true; then echo t; fi\n"
	  "\t{\n"
	  "\t\techo nested\n"
	  "\t}\n"
	  "} > $f; cat $f\n"
	  "(\n"
	  " cd /\n"
	  " echo $PWD\n"
	  ")\n"
	  "fn ()\n"
	  "{\n"
	  "\techo in f\n"
	  "}\n"
	  "fn\n"
	  "x=5\n"
	  "if ((x > 3)); then echo big; fi\n"
	  "while read -r l\n"
	  "do\n"
	  "\techo \"$l\"\n"
	  "done <<E2\n"
	  "q's\n"
	  "\"w\n"
	  "E2\n"
	  "rm $f\n" },
	{ "append",
	  "x=a\n"
	  "x+=b\n"
	  "echo $x\n"
	  "x+=\"c d\"\n"
	  "x+=$x\n"
	  "echo \"$x\"\n"
	  "u+=new\n"
	  "echo $u\n"
	  "p=1 q=2\n"
	  "p+=3 q+=4\n"
	  "echo $p $q\n"
	  "x=1\n"
	  "x+=2 env | grep ^x=\n"
	  "echo $x\n"
	  "export PA=/a\n"
	  "PA+=:/b\n"
	  "env | grep ^PA=\n"
	  "export PA+=:/c\n"
	  "env | grep ^PA=\n"
	  "f () { local v=1; v+=2; echo $v; }\n"
	  "f\n"
	  "~+= 2>/dev/null\n"
	  "d=~; d+=/x; [ \"$d\" = \"$HOME/x\" ] && echo tilde\n"
	  "echo x+=1 a+=b\n" },
	{ "integers",
	  "declare -i n=1\n"
	  "n+=2\n"
	  "echo $n\n"
	  "n=3+4\n"
	  "echo $n\n"
	  "n=n*2\n"
	  "echo $n\n"
	  "n+=-4\n"
	  "echo $n\n"
	  "declare -i m=2*3\n"
	  "echo $m\n"
	  "let z=3+4\n"
	  "echo $z\n"
	  "let \"q = 2 * 3\"\n"
	  "echo $q\n"
	  "let q++ z-=1\n"
	  "echo $q $z\n"
	  "let 0\n"
	  "echo $?\n"
	  "let 'w=q>3?10:20' ; echo $w\n"
	  "let 'a=1,b=2'; echo $a$b\n"
	  "declare -i t\n"
	  "for i in 1 2 3; do t+=i; done\n"
	  "echo $t\n"
	  "i=5; let i+=1 && echo $i\n"
	  "((i+=2)); echo $i\n" },
	{ "integer-attribute", "declare -i n=2+3; (n=n+1; echo $n); echo $(n+=1; echo $n) | cat; f() { n=n*2; }; f | cat; f; echo $n; unset n; n=1+1; echo $n\n" },
	{ "characters",
	  "export LC_ALL=C.UTF-8\n"
	  "x=héé→z\n"
	  "echo ${x//?/-} ${x/#?[!q]/-} ${x/%?[!q]/-} ${x//é/e}\n"
	  "echo ${#x} ${x:1:1} ${x: -2} ${x:1:-1} ${x:3} \"${x#?}\" \"${x##h?}\" \"${x%?}\" \"${x: -9}\"\n"
	  "y=é; echo \"${y#?}|${y%?}|\"\n"
	  "a=(éé b); echo ${#a[0]} ${a[0]:1}\n"
	  "LC_ALL=C\n"
	  "echo ${#x}\n" },
	{ "read-options",
	  "export LC_ALL=C.UTF-8\n"
	  "echo 'a b  c' | { read -a w; echo ${#w[@]} \"${w[2]}\"; }\n"
	  "IFS=: read -ra w <<< \"x:y z:q\"; echo \"${#w[@]} ${w[1]}\"\n"
	  "printf 'one;two;' | while read -d ';' v; do echo \"[$v]\"; done\n"
	  "printf 'a b\\0c d\\0' | while IFS= read -r -d '' v; do echo \"<$v>\"; done\n"
	  "echo secret | { read -s p; echo \"$p\"; }\n"
	  "echo secret | { read -rsp '' p; echo \"$p\"; }\n"
	  "echo éàb | { read -rn 2 p; echo \"$p\"; }\n"
	  "echo abc | { read -n1 p; read q; echo \"$p $q\"; }\n"
	  "read -r a b <<< 'one two three'; echo \"$b\"\n"
	  "printf 'x\\ny' | while read -r l || [ -n \"$l\" ]; do echo \"$l\"; done\n"
	  "echo '' | { read -a w; echo ${#w[@]}; }\n"
	  "printf 'a\\101\\0101|\\0|\\7|\\18' | od -c\n" },
	/* numbers that nothing in this process has */
	{ "exec-redirections",
	  "d=$(mktemp -d)\n"
	  "exec 63> $d/x3\n"
	  "echo to three >&63\n"
	  "echo ls >&63\n"
	  "exec 63>&-\n"
	  "cat $d/x3\n"
	  "exec 64< $d/x3\n"
	  "read -u 64 l; echo \"$l\"\n"
	  "read l <&64; echo \"$l\"\n"
	  "exec 64<&-\n"
	  "exec 65>&1\n"
	  "exec > $d/xout\n"
	  "echo hidden\n"
	  "env echo hidden too\n"
	  "(echo sub)\n"
	  "exec 1>&65 65>&-\n"
	  "echo visible\n"
	  "cat $d/xout\n"
	  "exec 2> $d/xerr\n"
	  "echo oops >&2\n"
	  "exec 2>&1\n"
	  "wc -l < $d/xerr\n"
	  "f () { exec 2>/dev/null; }\n"
	  "f\n"
	  "echo gone >&2\n"
	  "echo done\n"
	  "rm -r $d\n" },

	/* The characters a backslash is taken off in one, and the others */
	{ "here-escapes", "x=v\ncat <<E\n\\$x \\\\ \\` \\a \\\" \" ' \\\\$x\nE\n" },
	{ "here-expansions", "x='a  b'\ncat <<E\n$x ${x} $((1+1)) $(echo \"q  r\") `echo s` '$x' \"$x\"\nE\n" },
	{ "here-join", "cat <<E\na\\\nb\nE\ncat <<'E'\na\\\nb\nE\n" },
	{ "here-literal", "cat <<'E'\n\\$x \\\\ \\` `echo a` $(echo b) 'c' \"d\"\nE\n" },
	{ "backtick-escapes", "echo `echo a\\\\\\\\b` \"`echo \\\"a  b\\\"`\" `echo \\`echo n\\``; x=`echo '\\$y'`; echo \"$x\"\n" },

	/* An assignment is read as any word is */
	{ "tilde-assignment", "HOME=/h; PATH_=~/bin:~:x~:~/c; echo $PATH_; x=~; echo $x; y=\"~/q\" z=\\~/q; echo $y $z\n" },
	{ "tilde-export", "HOME=/h; export Q=~/z R=a:~/z; echo $Q $R; declare D=~/d; f() { local l=~/l; echo $l; }; f; echo $D\n" },
	{ "tilde-word", "HOME=/h; echo ~ ~/a a~ \"~\" '~' a:~/b x=~/c --p=~/c ~:x; a=(~/x ~); echo ${a[@]}; (echo ~); echo ~;echo ~|cat\n" },
	{ "tilde-list", "HOME=/h; for i in ~/a; do echo $i; done; case ~/a in ~/a) echo m;; esac; echo ${n:-~/d}\n" },
	/* The home directory is a value, whatever is in it */
	{ "tilde-is-a-value", "HOME='/h h;echo $x`y`'\\''*'; x=~/a; echo \"$x\"; echo ~/b ${n:-~/c}; PATH_=~/d:~; echo \"$PATH_\"; set -- ~ ~/e; echo $#\nif [[ $HOME/f == ~/f ]]; then echo m; fi; case ~ in ~) echo n;; esac; for i in ~; do echo \"$i\"; done\n" },
	{ "tilde-empty", "HOME=; set -- ~ ~/a; echo \"$#$1|$2\"; x=~; echo \"[$x]\"\n" },
	{ "ansi-assignment", "x=$'a\\tb'; echo \"$x\"; y=$'c\\nd'e z=$'it\\'s $x'; echo \"$y|$z\"; export Q=$'q\\tr'; echo \"$Q\"\n" },
	{ "ansi-array", "a=($'p\\tq' r); echo \"${a[0]}|${#a[@]}\"; a[1]=$'s\\tt'; echo \"${a[1]}\"; declare -A m; m[$'k\\t1']=v; echo \"${m[$'k\\t1']}\"\n" },
	{ "ansi-word", "echo $'a\\\\b' \"$'x'\" 'a$'b # $'c'\ncase $'a\\tb' in $'a\\tb') echo m;; esac\n" },
	{ "ansi-prefix", "V=$'a\\tb' sh -c 'echo \"$V\"'; IFS=$'\\n'; x=$(printf 'a b\\nc'); set -- $x; echo $#\n" },
	{ "quoted-value", "x=\"a\\zb\\$c\\\"d\\\\e\"; printf '%s\\n' \"$x\"; a=(\"c\\d\"); printf '%s\\n' \"${a[0]}\"\n" },

	/* Division by zero ends its line and no more */
	{ "zero-word", "echo $((1/0)); echo n\necho $?\nx=$((5%0)); echo n\necho \"$? [$x]\"\nexit 3\n" },
	{ "zero-command", "(( 1/0 )); echo $?\nif (( 1%0 )); then echo y; else echo n; fi\nx=5; ((x/=0)); echo $x $?\nfor ((i=1/0; i<2; i++)); do echo b; done; echo $?\nexit 3\n" },
	{ "zero-around", "f() { echo $((1/0)); echo n; }\nf; echo n\necho $?\nfor i in 1 2; do echo $((1/0)); done; echo n\necho $?\necho $((1/0)) || echo n\nexit 3\n" },
	{ "zero-copy", "x=$(echo $((1/0)); echo n); echo \"[$x] $?\"\n(echo $((1/0)); echo n); echo $?\neval 'echo $((1/0)); echo n'; echo $?\nexit 3\n" },
	{ "zero-errexit", "set -e\necho $((1/0)); echo a\necho n\nx=$(echo $((1/0)))\necho m\n" },
	{ "zero-unused", "n=0; echo $((n && 1/n)) $((1 || 1/n)) $((n ? 1/n : 7)) $((1 ? 2 : (n=9)/0)) $((0 && (n=9))); echo $n\n" },
	{ "arithmetic-step", "i=1; echo $((i++)) $i $((++i)) $((i--)) $((--i)) $((-i)) $((- -i)) $((3+-1)); for ((i=0, j=9; i<3; i++, j--)); do echo $i $j; done; echo $((i=4, i+1))\n" },
	{ "one-line-compound", "for ((i=0; i<2; i++)); do echo $i; done\nwhile (( i-- )); do echo w; done\nif (( 1 )); then echo y; fi\n" }
};

/* Read a capture after flushing all C/GLib output. The shell runs with
 * actual fd redirection, so external commands and builtins share the oracle. */
static gchar *
read_capture(FILE *stream)
{
	GString *out = g_string_new(NULL);
	gchar buffer[1024];
	gsize size;

	g_assert_cmpint(fflush(stream), ==, 0);
	rewind(stream);
	while ((size = fread(buffer, 1, sizeof(buffer), stream)) > 0)
		g_string_append_len(out, buffer, (gssize)size);
	g_assert_false(ferror(stream));
	return g_string_free(out, FALSE);
}

static void
discard_message(const gchar *domain, GLogLevelFlags level,
                const gchar *message, gpointer data)
{
	(void)domain;
	(void)level;
	(void)message;
	(void)data;
}

/* Compare status and stdout with Bash; diagnostic wording is deliberately
 * not an oracle. Every case uses a fresh shell and restores process fds. */
static void
compare_bash_here(const ShellCase *test, gboolean by_lines)
{
	static gchar **environment = NULL;
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autofree gchar *expected = NULL;
	g_autofree gchar *diagnostic = NULL;
	g_autofree gchar *actual = NULL;
	g_autofree gchar *actual_errors = NULL;
	gchar *argv[] = { (gchar *)"bash", (gchar *)"--noprofile", (gchar *)"--norc",
	                  (gchar *)"-c", (gchar *)test->command, NULL };
	FILE *output = tmpfile();
	FILE *errors = tmpfile();
	gint saved_out;
	gint saved_err;
	gint status;
	gint result;
	guint i;

	/* What a case exports stays in this process; the next one starts anew. */
	if (environment == NULL)
		environment = g_get_environ();
	clearenv();
	for (i = 0; environment[i] != NULL; i++)
		putenv(environment[i]);

	g_assert_nonnull(output);
	g_assert_nonnull(errors);
	g_assert_true(g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
	                          NULL, NULL, &expected, &diagnostic, &status, NULL));
	g_assert_true(WIFEXITED(status));
	bacon_shell_register_default_builtins(shell);
	fflush(NULL);
	saved_out = dup(STDOUT_FILENO);
	saved_err = dup(STDERR_FILENO);
	g_assert_cmpint(dup2(fileno(output), STDOUT_FILENO), >=, 0);
	g_assert_cmpint(dup2(fileno(errors), STDERR_FILENO), >=, 0);
	if (by_lines) {
		g_auto(GStrv) lines = g_strsplit(test->command, "\n", -1);

		bacon_shell_execute_lines(shell, lines);
		result = bacon_shell_get_last_exit_code(shell);
	} else {
		result = bacon_shell_execute_line(shell, test->command);
	}
	/* What `exec` replaced it puts back as it goes, so it goes first. */
	g_clear_object(&shell);
	fflush(NULL);
	g_assert_cmpint(dup2(saved_out, STDOUT_FILENO), >=, 0);
	g_assert_cmpint(dup2(saved_err, STDERR_FILENO), >=, 0);
	close(saved_out);
	close(saved_err);
	actual = read_capture(output);
	actual_errors = read_capture(errors);
	fclose(output);
	fclose(errors);
	g_assert_cmpstr(actual, ==, expected);
	g_assert_cmpint(result, ==, WEXITSTATUS(status));
	if (result == 0)
		g_assert_cmpstr(actual_errors, ==, diagnostic);
}

/*
 * The same through the reader of script files, which gathers the lines of
 * a compound command itself.
 */
static void
test_script_lines(void)
{
	static const gchar *const script =
		"f() {\nx=$1\necho $x\n}\nf one\n"
		"g()\n{\nx=$1$1\necho $x\n}\ng o\n"
		"n=0; while [ $n -lt 2 ]; do\nn=$((n+1))\nif [ $n = 2 ]; then\n"
		"y=$n\necho two$y\nfi\ndone\n( z=3\necho $z )\n";
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_auto(GStrv) lines = g_strsplit(script, "\n", -1);
	g_autofree gchar *actual = NULL;
	FILE *output = tmpfile();
	gint saved_out;

	g_assert_nonnull(output);
	bacon_shell_register_default_builtins(shell);
	fflush(NULL);
	saved_out = dup(STDOUT_FILENO);
	g_assert_cmpint(dup2(fileno(output), STDOUT_FILENO), >=, 0);
	bacon_shell_execute_lines(shell, lines);
	fflush(NULL);
	g_assert_cmpint(dup2(saved_out, STDOUT_FILENO), >=, 0);
	close(saved_out);
	actual = read_capture(output);
	fclose(output);
	g_assert_cmpstr(actual, ==, "one\noo\ntwo2\n3\n");
}

/* What is read-only is so for the whole process: a case that makes something
 * so has one of its own, or a later case could not use the name. */
static void
compare_bash(gconstpointer data)
{
	const ShellCase *test = data;

	if (strstr(test->command, "readonly") != NULL && !g_test_subprocess()) {
		g_test_trap_subprocess(NULL, 0, G_TEST_SUBPROCESS_INHERIT_STDERR);
		g_test_trap_assert_passed();
		return;
	}
	compare_bash_here(test, FALSE);
}

static void
compare_script(gconstpointer data)
{
	compare_bash_here(data, FALSE);
	compare_bash_here(data, TRUE);
}

static gpointer
wait_for_lock(gpointer lock)
{
	g_mutex_lock(lock);
	g_mutex_unlock(lock);
	return NULL;
}

/* With another thread a copy of the shell is not a fork but the bacon program,
 * and has to be the same shell all the same. */
static void
compare_bash_threaded(gconstpointer data)
{
	GMutex lock;
	GThread *thread;

	g_mutex_init(&lock);
	g_mutex_lock(&lock);
	thread = g_thread_new("bystander", wait_for_lock, &lock);
	compare_bash(data);
	g_mutex_unlock(&lock);
	g_thread_join(thread);
	g_mutex_clear(&lock);
}

static gint
run_host_command(BaconCommand *command, gint argc, gchar **argv, gpointer shell,
                 GError **error)
{
	(void)command;
	(void)argc;
	(void)argv;
	(void)shell;
	(void)error;
	/* Not g_print(), which GTest makes a comment of. */
	(void)!write(STDOUT_FILENO, "from the host\n", 14);
	return 6;
}

/* What the host adds to the shell exists in this process only: a copy that
 * has it is a fork, with threads too. */
static void
test_host_command(void)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	BaconCommand *command = BACON_COMMAND(bacon_true_command_new());
	gint (*run)(BaconCommand *, gint, gchar **, gpointer, GError **);
	GMutex lock;
	GThread *thread;

	run = BACON_COMMAND_GET_CLASS(command)->run;
	BACON_COMMAND_GET_CLASS(command)->run = run_host_command;
	bacon_shell_register_default_builtins(shell);
	bacon_shell_register_builtin(shell, "from_host", command);
	g_mutex_init(&lock);
	g_mutex_lock(&lock);
	thread = g_thread_new("bystander", wait_for_lock, &lock);
	g_assert_cmpint(bacon_shell_execute_line(shell, "x=$(from_host)"), ==, 6);
	g_assert_cmpstr(bacon_environment_get(bacon_shell_get_environment(shell), "x"), ==,
	                "from the host");
	g_mutex_unlock(&lock);
	g_thread_join(thread);
	g_mutex_clear(&lock);
	BACON_COMMAND_GET_CLASS(command)->run = run;
	g_object_unref(command);
}

/*
 * A "!" recalls history in what is typed and in nothing that is run on its
 * account: a function, an eval or a script.
 */
static void
test_typed_history(void)
{
	static const struct {
		const gchar *typed;
		const gchar *value; /* of $r then */
	} lines[] = {
		{ "r='!!'", "!!" },
		{ "r=!mark", "mark=1" },
		{ "r=!nosuch", "!nosuch" },
		{ "r=\"$(echo '!mark')\"", "!mark" },
		{ "f() { r='x'\\!mark; }; f", "x!mark" },
		{ "g", "!mark" },
		{ "eval \"$text\"", "!mark" },
		{ "x=y; y=v; r=${!x}", "v" },
		{ "[[ b == [!mark] ]] && r=in", "in" },
		{ "set +H; r=!mark", "mark=1" },
		{ "r=!mark", "!mark" },
		{ "set -H", "!mark" },
		{ "r=!mark", "mark=1" }
	};
	g_auto(GStrv) script = g_strsplit("g() { r=!mark; }\nr=!mark\ntext='r=!mark'", "\n", -1);
	g_autoptr(BaconShell) shell = bacon_shell_new(BACON_FLAG_INTERACTIVE);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	guint i;

	bacon_shell_register_default_builtins(shell);
	bacon_history_add(bacon_shell_get_history(shell), "mark=1");
	bacon_shell_execute_lines(shell, script);
	g_assert_cmpstr(bacon_environment_get(env, "r"), ==, "!mark");
	for (i = 0; i < G_N_ELEMENTS(lines); i++) {
		bacon_shell_execute_line(shell, lines[i].typed);
		g_assert_cmpstr(bacon_environment_get(env, "r"), ==, lines[i].value);
	}

	/* A shell nobody types at has history, but nothing recalls it. */
	{
		g_autoptr(BaconShell) embedded = bacon_shell_new(BACON_FLAG_NONE);

		bacon_shell_register_default_builtins(embedded);
		bacon_history_add(bacon_shell_get_history(embedded), "mark=1");
		bacon_shell_execute_line(embedded, "r=!mark");
		g_assert_cmpstr(bacon_environment_get(
			bacon_shell_get_environment(embedded), "r"), ==, "!mark");
	}
}

/*
 * Where bash is not followed: an index that comes from data only reads.
 * There `i='victim=1'` or `i='a[$(command)]'` is evaluated.
 */
static void
test_index_is_not_code(void)
{
	static const gchar *const values[] = {
		"victim=1", "victim+=1", "victim<<=1", "0,victim=1", "a[$(exit 1)]",
		"1 2", "x y", "99999999999", "-9", NULL
	};
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autofree gchar *deep = g_strnfill(1 << 20, '(');
	guint i;

	bacon_shell_register_default_builtins(shell);
	bacon_shell_execute_line(shell, "a=(x y); victim=safe");
	for (i = 0; values[i] != NULL; i++) {
		bacon_environment_set(env, "i", values[i]);
		g_assert_cmpint(bacon_shell_execute_line(shell, "r=\"${a[$i]}\""), ==, 0);
		g_assert_cmpstr(bacon_environment_get(env, "r"), ==, "");
		g_assert_cmpint(bacon_shell_execute_line(shell, "a[$i]=z"), ==, 1);
		g_assert_cmpstr(bacon_environment_get(env, "victim"), ==, "safe");
		g_assert_cmpuint(bacon_environment_get_array(env, "a")->len, ==, 2);
	}

	/* Neither ends the process. */
	bacon_environment_set(env, "i", deep);
	g_assert_cmpint(bacon_shell_execute_line(shell, "r=\"${a[$i]}\""), ==, 0);
	g_assert_cmpint(bacon_shell_execute_line(shell, "r=\"$(($i))${victim:$i}\""), ==, 1);
	bacon_environment_set(env, "i", "(-9223372036854775807-1)/-1*0");
	g_assert_cmpint(bacon_shell_execute_line(shell, "r=\"${a[$i]}\""), ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "r"), ==, "x");
}

/*
 * Nor is a number: `let` and an integer variable evaluate a value and expand
 * nothing in it, so data cannot run a command there either.
 */
static void
test_number_is_not_code(void)
{
	static const gchar *const values[] = {
		"$(touch \"$mark\")", "`touch \"$mark\"`", "1 2", "1 +", "(1", "x y", "1/0", NULL
	};
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autofree gchar *directory = g_dir_make_tmp("bacon-number-XXXXXX", NULL);
	g_autofree gchar *mark = g_build_filename(directory, "mark", NULL);
	guint i;

	bacon_shell_register_default_builtins(shell);
	bacon_environment_set(env, "mark", mark);
	bacon_shell_execute_line(shell, "declare -i n=5");
	/* `let` reports through g_warning(), as every builtin's error is */
	g_log_set_always_fatal(G_LOG_LEVEL_ERROR);
	for (i = 0; values[i] != NULL; i++) {
		bacon_environment_set(env, "v", values[i]);
		g_assert_cmpint(bacon_shell_execute_line(shell, "n=$v"), ==, 1);
		g_assert_cmpint(bacon_shell_execute_line(shell, "n+=$v"), ==, 1);
		g_assert_cmpint(bacon_shell_execute_line(shell, "let \"$v\""), ==, 1);
		g_assert_cmpstr(bacon_environment_get(env, "n"), ==, "5");
	}
	/* nor is it one in another shell of this process */
	{
		g_autoptr(BaconShell) other = bacon_shell_new(0);

		bacon_shell_register_default_builtins(other);
		bacon_shell_execute_line(other, "n=1+1");
		g_assert_cmpstr(bacon_environment_get(bacon_shell_get_environment(other), "n"), ==, "1+1");
	}
	g_assert_false(g_file_test(mark, G_FILE_TEST_EXISTS));
	g_assert_cmpint(g_rmdir(directory), ==, 0);
}

/* `exec >file` is for all that the shell runs from then on, and a host has its
 * own descriptors back when the shell is gone. */
static void
test_exec_in_host(void)
{
	g_autofree gchar *path = NULL;
	g_autofree gchar *command = NULL;
	g_autofree gchar *contents = NULL;
	BaconShell *shell = bacon_shell_new(0);
	struct stat before;
	struct stat during;
	struct stat after;
	gint fd = g_file_open_tmp("bacon-exec-XXXXXX", &path, NULL);

	g_assert_cmpint(fd, >=, 0);
	close(fd);
	bacon_shell_register_default_builtins(shell);
	command = g_strdup_printf("exec 2>'%s' 57>&2", path);
	g_assert_cmpint(fstat(STDERR_FILENO, &before), ==, 0);
	g_assert_cmpint(bacon_shell_execute_line(shell, command), ==, 0);
	g_assert_cmpint(bacon_shell_execute_line(shell, "echo one >&2"), ==, 0);
	g_assert_cmpint(bacon_shell_execute_line(shell, "exec 2>&57; echo two >&2"), ==, 0);
	g_assert_cmpint(fstat(STDERR_FILENO, &during), ==, 0);
	g_object_unref(shell);
	g_assert_cmpint(fstat(STDERR_FILENO, &after), ==, 0);

	g_assert_true(g_file_get_contents(path, &contents, NULL, NULL));
	g_assert_cmpstr(contents, ==, "one\ntwo\n");
	g_assert_cmpuint(during.st_ino, !=, before.st_ino);
	g_assert_cmpuint(after.st_ino, ==, before.st_ino);
	g_assert_cmpint(fcntl(57, F_GETFD), <, 0);
	g_unlink(path);
}

/* Use the production tokenizer, including the zero-length WORD tokens
 * that a substitute lexer cannot prove are retained by BaconParser. */
static void
test_real_tokenizer(void)
{
	g_autoptr(BaconParser) parser = bacon_parser_new(NULL);
	g_autoptr(GPtrArray) tokens = bacon_parser_tokenize(parser, "printf '' file2>/dev/null");
	BaconToken *token;

	g_assert_nonnull(tokens);
	g_assert_cmpuint(tokens->len, ==, 6);
	token = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(token->type, ==, BACON_TOKEN_WORD);
	g_assert_cmpstr(token->text, ==, "");
	token = g_ptr_array_index(tokens, 2);
	g_assert_cmpstr(token->text, ==, "file2");
	token = g_ptr_array_index(tokens, 3);
	g_assert_cmpint(token->type, ==, BACON_TOKEN_REDIRECT_OUT);
}

/* Exercise the shared discriminator directly, with real C controls. */
static void
test_discriminator(void)
{
	const gchar *shell[] = { "git -- file1 file2", "cat --show-ends", "command --",
	                        "git ++ file", "f() { echo hi; }", NULL };
	guint i;

	for (i = 0; shell[i] != NULL; i++)
		g_assert_false(bacon_c_detect_looks_like_c(shell[i]));
	g_assert_true(bacon_c_detect_looks_like_c("gint n = 0;"));
	g_assert_true(bacon_c_detect_looks_like_c("g_print(\"hello\");"));
}

/* Empty, spaced and metacharacter-bearing positional parameters must
 * remain distinct arguments when "$@" reaches the production lexer. */
static void
test_quoted_parameters(void)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autoptr(BaconParser) parser = bacon_parser_new(shell);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autofree gchar *expanded = NULL;
	g_autoptr(GPtrArray) tokens = NULL;
	const gchar *values[] = { "a b", "", "a;\"b" };
	guint i;

	for (i = 0; i < G_N_ELEMENTS(values); i++) {
		g_autofree gchar *key = g_strdup_printf("%u", i + 1);
		bacon_environment_set(env, key, values[i]);
	}
	expanded = bacon_parser_expand_shell_words(parser, "capture \"$@\"", env);
	tokens = bacon_parser_tokenize(parser, expanded);
	g_assert_cmpuint(tokens->len, ==, 5);
	for (i = 0; i < G_N_ELEMENTS(values); i++) {
		BaconToken *token = g_ptr_array_index(tokens, i + 1);
		g_assert_cmpstr(token->text, ==, values[i]);
	}
	bacon_environment_unset(env, "1");
	g_clear_pointer(&tokens, g_ptr_array_unref);
	g_clear_pointer(&expanded, g_free);
	expanded = bacon_parser_expand_shell_words(parser, "capture \"$@\"", env);
	tokens = bacon_parser_tokenize(parser, expanded);
	g_assert_cmpuint(tokens->len, ==, 2);
}

/* A target whose literal name resembles &N must really create/read a
 * file, not duplicate a descriptor. Isolate both shells in a scratch cwd. */
static void
test_literal_redirection(void)
{
	const ShellCase test = { "literal-file", "printf OK >'&1'; cat <'&1'" };
	g_autofree gchar *original = g_get_current_dir();
	g_autofree gchar *directory = g_dir_make_tmp("bacon-literal-redir-XXXXXX", NULL);

	g_assert_nonnull(directory);
	g_assert_cmpint(g_chdir(directory), ==, 0);
	compare_bash(&test);
	g_assert_true(g_file_test("&1", G_FILE_TEST_IS_REGULAR));
	g_assert_cmpint(g_unlink("&1"), ==, 0);
	g_assert_cmpint(g_chdir(original), ==, 0);
	g_assert_cmpint(g_rmdir(directory), ==, 0);
}

int
main(int argc, char **argv)
{
	guint i;

	g_test_init(&argc, &argv, NULL);

	/* GTest prints debug messages on stdout, where a case that globs or
	 * exports would capture the libraries' as its own output. */
	g_log_set_handler("GLib", G_LOG_LEVEL_DEBUG, discard_message, NULL);
	g_log_set_handler("GLib-GIO", G_LOG_LEVEL_DEBUG, discard_message, NULL);

	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *path = g_strconcat("/shell-compat/", cases[i].name, NULL);
		g_autofree gchar *threaded = g_strconcat("/shell-compat/threaded/",
		                                         cases[i].name, NULL);

		g_test_add_data_func(path, &cases[i], compare_bash);
		g_test_add_data_func(threaded, &cases[i], compare_bash_threaded);
	}
	for (i = 0; i < G_N_ELEMENTS(scripts); i++) {
		g_autofree gchar *path = g_strconcat("/shell-compat/script/",
		                                     scripts[i].name, NULL);

		g_test_add_data_func(path, &scripts[i], compare_script);
	}
	g_test_add_func("/shell-compat/typed-history", test_typed_history);
	g_test_add_func("/shell-compat/host-command", test_host_command);
	g_test_add_func("/shell-compat/index-is-not-code", test_index_is_not_code);
	g_test_add_func("/shell-compat/number-is-not-code", test_number_is_not_code);
	g_test_add_func("/shell-compat/exec-in-host", test_exec_in_host);
	g_test_add_func("/shell-compat/script-lines", test_script_lines);
	g_test_add_func("/shell-compat/real-tokenizer", test_real_tokenizer);
	g_test_add_func("/shell-compat/discriminator", test_discriminator);
	g_test_add_func("/shell-compat/quoted-parameters", test_quoted_parameters);
	g_test_add_func("/shell-compat/literal-redirection", test_literal_redirection);
	return g_test_run();
}
