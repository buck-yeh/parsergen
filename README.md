- The `parsergen`/`scannergen` combo generates source code files of [LR1/GLR parser](https://en.wikipedia.org/wiki/LR_parser) & [scanner](https://en.wikipedia.org/wiki/Lexical_analysis#Scanner) from a set of annotated production rules, aka grammar.
- Both `parsergen` & `scannergen` use the same combo (_i.e._ themselves) to re-generate their own parser & scanner, respectively, to evolve.
- Building the generated code requires [`-std=c++23`](https://gcc.gnu.org/projects/cxx-status.html#cxx23) and library [`bux`](https://github.com/buck-yeh/bux) to link with.
- 🧘 Most often you need *the combo*, but not always:
  - Sometimes reusing an existing scanner with another parser is feasible and cheaper. *([`%IDDEF_SOURCE`](ParserGen/README.adoc#IDDEF_SOURCE))*
  - Sometimes a standalone scanner suffices. (see [`CBrackets`](https://github.com/buck-yeh/CBrackets)) 

# Table of Contents

   * [Installation](#installation)
      * [in ArchLinux](#in-archlinux)
      * [from github in any of Linux distros](#from-github-in-any-of-linux-distros)
   * [A quick guide to parsergen/scannergen combo](#a-quick-guide-to-parsergenscannergen-combo)
      * [Write grammar](#write-grammar)
      * [Generate C++ code of parser &amp; scanner](#generate-c-code-of-parser--scanner)
         * [When package parsergen is installed in ArchLinux](#when-package-parsergen-is-installed-in-archlinux)
         * [When parsergen is built from github](#when-parsergen-is-built-from-github)
         * [If target source files already exist](#if-target-source-files-already-exist)
      * [Use the generated](#use-the-generated)
         * [Includes](#includes)
         * [Scanner|screener|parser piped to parse](#scannerscreenerparser-piped-to-parse)
   * [Examples](#examples)

   *(Created by [gh-md-toc](https://github.com/ekalinin/github-markdown-toc))*

# Installation

## in [ArchLinux](https://archlinux.org/)

1. Make sure you have installed [`yay`](https://aur.archlinux.org/packages/yay/) or any other [pacman wrapper](https://wiki.archlinux.org/index.php/AUR_helpers).
2. `yay -S parsergen` to install.
3. `yay -Ql parsergen` to see the installed files:

   ~~~txt
   parsergen /usr/
   parsergen /usr/bin/
   parsergen /usr/bin/grammarstrip
   parsergen /usr/bin/parsergen
   parsergen /usr/bin/scannergen
   parsergen /usr/share/
   parsergen /usr/share/licenses/
   parsergen /usr/share/licenses/parsergen/
   parsergen /usr/share/licenses/parsergen/LICENSE
   parsergen /usr/share/parsergen/
   parsergen /usr/share/parsergen/RE_Suite.txt
   ~~~

4. Three commands `grammarstrip` `parsergen` `scannergen` at your disposal.

## from github in any of [Linux distros](https://distrowatch.com/)

1. Make sure you have installed `cmake` (3.20 or newer) `make` `gcc` (14 or newer, for C++23 with `<print>`) `git`, or the likes.
2. ~~~bash
   git clone https://github.com/buck-yeh/parsergen.git
   cd parsergen
   cmake -D FETCH_DEPENDEES=1 -D DEPENDEE_ROOT=_deps .
   make -j
   PSGEN_DIR="/full/path/to/current/dir"
   ~~~

   *p.s.* You can build a tagged version instead of branch `main` by adding `-b` [tag name](https://github.com/buck-yeh/parsergen/tags) to the `git clone` line.
3. Three commands at your disposal:
   - `$PSGEN_DIR/ParserGen/grammarstrip` 
   - `$PSGEN_DIR/ParserGen/parsergen` 
   - `$PSGEN_DIR/ScannerGen/scannergen`
4. 🤔 But is it possible to just type `grammarstrip` `parsergen` `scannergen` to run them?  
   💡 Append the following lines to `~/.bashrc`:

   ~~~bash
   PSGEN_DIR="/full/path/to/parsergen/dir"
   alias grammarstrip="$PSGEN_DIR/ParserGen/grammarstrip"
   alias parsergen="$PSGEN_DIR/ParserGen/parsergen"
   alias scannergen="$PSGEN_DIR/ScannerGen/scannergen"
   ~~~

   And run the following line:

   ~~~bash
   . ~/.bashrc
   ~~~

   There you go! It will also take effect in subsequently opened console windows and will last after reboot.

# A quick guide to `parsergen`/`scannergen` combo

When you need to quickly implement a parser for an improvised or deliberately designed [DSL](https://en.wikipedia.org/wiki/Domain-specific_language), prepare a grammar file in simple [BNF](https://en.wikipedia.org/wiki/Backus%E2%80%93Naur_form#Example) rules with semantic annotations and then let the combo generate C++ code of parser & scanner. 

## Write grammar

[`example/CalcInt/grammar.txt`](example/CalcInt/grammar.txt) defines a calculator for basic arithmetics `+ - * / %` of integral constants in *decimal*, *octal*, or *hexadecimal*.

~~~php
lexid   Spaces // (1)

//
//      Output Options (2)
//
%CONTEXT [[std::ostream &]]

%ON_ERROR [[
    $c <<"COL#" <<$pos.m_Col <<": " <<$message <<'\n';
]]

%EXTRA_TOKENS   [[dec_num|oct_num|hex_num|spaces]]
%SHOW_UNDEFINED

//
//      Operator Precedence (3)
//
left   + -
left   * / %
right  ( )

//
//      Grammar with Reduction Code (4)
//
<@> ::= <Expr>  [[
    $r = $1;
]]

<Expr> ::= <Expr> + <Expr>  [[
    bux::unlex<int>($1) += bux::unlex<int>($3);
    $r = $1;
]]
<Expr> ::= <Expr> - <Expr>  [[
    bux::unlex<int>($1) -= bux::unlex<int>($3);
    $r = $1;
]]
<Expr> ::= <Expr> * <Expr>  [[
    bux::unlex<int>($1) *= bux::unlex<int>($3);
    $r = $1;
]]
<Expr> ::= <Expr> / <Expr>  [[
    bux::unlex<int>($1) /= bux::unlex<int>($3);
    $r = $1;
]]
<Expr> ::= <Expr> % <Expr>  [[
    bux::unlex<int>($1) %= bux::unlex<int>($3);
    $r = $1;
]]
<Expr> ::= ( <Expr> )       [[
    $r = $2;
]]
<Expr> ::= $Num             [[
    $r = bux::createLex(dynamic_cast<bux::C_IntegerLex&>(*$1).value<int>());
]]
~~~

**(1)** [New lexid](ParserGen#4-new-lexid)

**(2)** [% Option](ParserGen#3-option-definition)

**(3)** [Operator precedence](ParserGen#7-operator-precedence)

**(4)** [Production rule](ParserGen#2-production-rule)

## Generate C++ code of parser & scanner

### When package `parsergen` is installed [in ArchLinux](#in-archlinux)

~~~bash
parsergen grammar.txt Parser tokens.txt && \
scannergen Scanner /usr/share/parsergen/RE_Suite.txt tokens.txt
~~~

### When `parsergen` is [built from github](#from-github-in-any-of-linux-distros)

~~~bash
parsergen grammar.txt Parser tokens.txt && \
scannergen Scanner "$PSGEN_DIR/ScannerGen/RE_Suite.txt" tokens.txt
~~~

where
| Parameter | Description
|:----------:|----------- 
| `grammar.txt` | Annotated BNF rules and other types of options.
| `Parser` | Output file base - `parsergen` generates __Parser__*.cpp* __Parser__*.h* __Parser__*IdDef.h*
| `Scanner` | Output file base - `scannergen` generates __Scanner__*.cpp* __Scanner__*.h* 
| `tokens.txt` | Output of `parsergen` & input of `scannergen`
| [`RE_Suite.txt`](ScannerGen/RE_Suite.txt) | Recurring token definitions provided with `scannergen` and used by `tokens.txt`

### If target source files already exist

💡 Put the commands in a script called [`reparse`](test/archlinux/aur_poc/reparse) for recurring uses.

ℹ️ `parsergen` will prompt `(y/n)` questions three times and `scannergen` will prompt twice.

💡 Append flag `-a` to both commands to overwrite quietly, like [`example/CalcInt/reparse`](example/CalcInt/reparse) does.

~~~
> ./reparse 
About to parse 'grammar.txt' ...
Total 1 lex-symbols 1 nonterms 9 literals
states = 30	shifts = 106
Spent 0.005232879"
38 out of 106 goto keys erased for redundancy.
ParserIdDef.h already exists. Overwrite it ?(y/n)y
Parser.h already exists. Overwrite it ?(y/n)y
Parser.cpp already exists. Overwrite it ?(y/n)y
Parser created
#pos_args = 4
About to parse '/usr/share/parsergen/RE_Suite.txt' ...
About to parse 'tokens.txt' ...
Scanner.h already exists. Overwrite it ?(y/n)y
Scanner.cpp already exists. Overwrite it ?(y/n)y
> _ 
~~~

## Use the generated

ℹ️ from [`example/CalcInt/main.cpp`](example/CalcInt/main.cpp)
### Includes

~~~c++
#include "Parser.h"         // C_Parser
#include "ParserIdDef.h"    // TID_LEX_Spaces
#include "Scanner.h"        // C_Scanner
~~~

💡 Including `ParserIdDef.h` may not be necessary when spaces can't be ignored. 

### Scanner|screener|parser piped to parse

~~~c++
C_Parser                            parser{/*args of context ctor*/};
bux::C_ScreenerNo<TID_LEX_Spaces>   screener{parser}; // (1)
C_Scanner                           scanner{screener};
bux::C_IMemStream                   in{line}; // or other std::istream derived
bux::scanFile(">", in, scanner);

// Check if parsing is ok
// ... (2)

// Acceptance
if (!parser.accepted())
{
   std::cerr <<"Incomplete expression!\n";
   continue; // or break or return
}

// Apply the result 
// parser.getFinalLex() ... (3)
~~~

**(1)** Screener is filter of scanner and can filter out, change, aggregate selected tokens. Don't use it if you don't need it:

   ~~~c++
   C_Parser                            parser{/*args of context ctor*/};
   C_Scanner                           scanner{parser};
   bux::C_IMemStream                   in{line}; // or other std::istream derived
   bux::scanFile(">", in, scanner);
   ~~~

**(2)** Time to check integrity of your context status.

**(3)** `parser.getFinalLex()` returns reference to the merged result of type [`bux::LR1::C_LexInfo`](https://buck-yeh.github.io/bux/html/namespacebux_1_1LR1.html#a9f21b058332fdbeccb1750ffb3992fcd). In this example, the expected result is integral value of type `int` and can be conveniently obtained by calling [`bux::unlex<T>()`](https://buck-yeh.github.io/bux/html/namespacebux.html#a87e9dc688a9916093227ad927268e4f3)

   ~~~c++
   bux::unlex<int>(parser.getFinalLex())
   ~~~

   An alternative way is to store the result in the user context instance thru "production code" instead of calling `parser.getFinalLex()`.

# Examples

All examples are built along with `parsergen` & `scannergen` when [built from github](#from-github-in-any-of-linux-distros). Each folder has its own `reparse` script to re-generate the parser & scanner.

| Example | Executable | Parser | Highlight
|:-------:|:----------:|:------:|----------
| [`MinLang`](example/MinLang) | `minlang` | LR(1) | The minimal language. No production rule at all, and only the empty input is accepted.
| [`CalcInt`](example/CalcInt) | `calci` | LR(1) | The integer calculator explained in [the quick guide](#a-quick-guide-to-parsergenscannergen-combo) above.
| [`BisonGLR`](example/BisonGLR) | `bisonglr` | GLR | An ambiguous grammar taken from [Bison manual](https://www.gnu.org/software/bison/manual/html_node/Simple-GLR-Parsers.html). Every accepted result is visited by calling `parser.eachAccepted()`, in place of `parser.accepted()` & `parser.getFinalLex()` of an LR(1) parser.

ℹ️ Choosing between LR(1) and GLR is not your job. `parsergen` generates a GLR parser only when the grammar has conflicts which operator precedence can't resolve, and prints those conflicts unless [`%SUPPRESS_GLR_CONFLICTS`](ParserGen/README.adoc#known-options) is defined.
