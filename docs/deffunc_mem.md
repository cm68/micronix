# deffunc_mem — default function prototypes and c0 memory

Status: **tabled idea**.  Nothing here is implemented.  It is worth
revisiting if a generated header — a yacc grammar's action table, say
— puts hundreds of function declarations in front of c0 and the heap
becomes the limit.

## The observation

Not every prototype carries information worth keeping.

A function with an `int` return and an `int`-sized first argument has
the default calling convention.  If every parameter it takes is also a
two-byte word, the compiler can forget the declaration after parsing
it: an undeclared call already defaults to `int name()` and passes the
first argument in `HL`.

c0 has that lazy path today.  `pfxSym()` in `c0/pfx.c` creates

```
int name()
```

the first time an undefined name is called.  So a prototype that
matches that default does not have to be registered at all.

The current code does not take the shortcut:

- `declare()` creates a `struct name` for the prototype.
- `fnParams()` creates a `struct name` for each parameter.
- `fnType()`/`fnAlloc()` intern a `struct type` and one `struct farg`
  per parameter in `fntypes`.
- `declaration()` drops the name entry with `idOnce()`/`dropName()`
  when nothing refers to it, but `fntypes` is permanent.

So the name may be freed, but the function type and its parameter list
are not.

## Where the bytes go

Measured with `make footprint` when three `vprintf`-style prototypes
were temporarily put in `lib/include/stdio.h`:

```
with the three prototypes in stdio.h:
    pass0/cpp   3128   5187   5019   9875
with them moved to float.h:
    pass0/cpp   2999   5316   5019   9875
```

The first column is pass0's gap, the second c0's.  Both moved by 129
bytes: pass0 paid for lexing/intern/streaming the names; c0 paid for
the declaration path.  The c0 half is the target here.

Sizes on the target (no host alignment padding in `permalloc`):

- `struct type`: about 11 bytes.
- `struct farg`: 4 bytes each.
- A one-parameter signature: about 15 bytes.
- A two-parameter signature: about 19 bytes.

The printf/scanf family has three unique signatures:

- `int (char *, ...)` — `printf`, `scanf`
- `int (FILE *, char *, ...)` — `fprintf`, `fscanf`
- `int (char *, char *, ...)` — `sprintf`, `sscanf`

That is roughly 53 bytes of permanent `fntypes`/`farg` storage, plus
the peak cost of the temporary names while the header is parsed.

## Which signatures are free

The ABI only cares about three things:

1. the return class: `A` for a byte scalar, `HL` for a word,
   `HL':HL` for a long;
2. the first-argument class: `A` for a byte scalar, `HL` for a word,
   `HL':HL` for a long;
3. the stack width of the remaining arguments: two bytes for a word,
   four for a `long`.

So a declaration is **default** when:

- the return type is exactly `int`;
- the first parameter is word-class — `int`, pointer, `short`, etc. —
  and not `char` (which rides in `A`) or `long` (which rides in
  `HL':HL`);
- no later parameter is `long`.

Later `char`, `short`, pointer and array parameters do not force a
keep: they occupy a two-byte stack slot like `int`.  Variadic alone
does not force a keep either; the fixed prefix is what matters.

Keep the declaration when:

- the return is `char`, `long`, pointer or `void`;
- the first argument is `char` or `long`;
- any parameter is `long`;
- the exact parameter types are needed for compatibility checks or
  argument conversion.

## Examples

Free under the rule:

```c
int printf(char *, ...);
int fprintf(FILE *, char *, ...);
int sprintf(char *, char *, ...);
int scanf(char *, ...);
int fscanf(FILE *, char *, ...);
int sscanf(char *, char *, ...);
int fclose(FILE *);
int fgetc(FILE *);
int fputc(int, FILE *);
int read(int, char *, int);
int write(int, char *, int);
int open(char *, int, ...);
```

Not free under the rule:

```c
long lseek(unsigned char fd, long offset, int whence);  /* long return and long offset */
int read(char fd, char *buf, int len);                  /* fd rides in A */
int foo(int a, long b);                                 /* long on the stack */
char *fopen(char *, char *);                            /* pointer return */
char *fgets(char *, int, FILE *);                       /* pointer return */
void perror(char *);                                    /* void return */
```

In this tree's `unistd.h`, `read` is `int read(int fd, ...)`, so it
falls on the free side.  `read(char fd, ...)` is the useful reminder
that “fits in an int” and “is passed like an int” are different
questions.  The byte first argument selects the `A`-argument
convention; dropping that prototype would leave the caller passing the
descriptor in `HL` while the callee reads `A`.

## Why the compiler can default it

The call site and the callee already agree on the default:

- `pfxCall()` sets `E_AARG` only when the prototype's first parameter
  is a byte scalar.  No prototype means no `E_AARG`.
- c1 marks the call with the convention bits and uses `ISLONG()` for
  the return and first-argument widths.
- The callee prologue chooses `fenterw`, `fenterb` or `fenterq` from
  the same first-argument width.

An `int f(int)` declaration adds nothing to any of those decisions.

## What a zero-cost fast path would take

To make a default prototype free in **c0**, all three allocations have
to go:

1. `fnParams()`/`prmDecl()` must parse the parameter list into a fixed
   scratch array of `struct type *`, not `galloc`ed `struct name`
   entries.
2. `fnType()` must return the shared canonical `int()` type instead of
   interning a new `struct type`/`farg` list.
3. `declare()` must skip `newName()`/`addName()` for the default
   prototype, with `declaration()` treating it as a no-op.

Definitions are different: the body needs the parameter names and
types, which are held by `fnparamsSet()`/`fnparamsGet()`, not by
`type->elem`, so collapsing the type is possible there too; the
prologue's `arg1w` comes from the emitted parameter declarations.

Function pointers need care.  A canonical default type has no
parameter list, and `fnCompatible()` currently treats an empty list as
K&R silence.  That would accept `int (*)(char)` against
`int (*)(int)`, whose `A`/`HL` conventions differ.  A marker on the
canonical type (or a separate canonical table) is needed if that check
is to stay strict.

## What it does not buy

The whole pipeline is not free.  pass0 still has to lex the names,
intern them and stream the declaration.  A declaration in `stdio.h`
costs something before c0 ever sees it.  If the goal is zero cost for
the whole compile, the V7 answer is the only complete one: do not put
the declarations in `stdio.h` at all, or hide them behind a macro that
the ordinary compile does not define.

V7's own `stdio.h` declares only `fopen`, `freopen`, `fdopen`, `ftell`
and `fgets` — the functions whose return type is not `int`.  `printf`,
`fprintf` and `sprintf` are documented in `printf(3s)` and left
implicit.

## Why it might matter again

A yacc-generated parser is the plausible case: an action table can
name hundreds of small functions, many of them `int action(int)` or
`int action(void *)`, and a header can declare all of them.  Most are
not called by a given compilation unit.  They are exactly the
“default signature, nothing referred to it” case.

Today c0 frees the unused name but keeps the function type.  A
generated header large enough could turn that into the same kind of
heap limit that the compiler's own headers already brush against.

## Decision

Table it.  The current headers do not justify the parser surgery, and
the pass0 half would remain anyway.  Revisit if a generated action
table or another header full of default prototypes makes c0 run out of
memory.

## See also

- `src/micronix/libexec/c0/declare.c` — `fnType`, `fnAlloc`,
  `fnParams`, `default` signature handling.
- `src/micronix/libexec/c0/pfx.c` — `pfxSym`'s implicit `int name()`.
- `src/micronix/libexec/c0/decl.c` — `declaration()`'s `idOnce` /
  `dropName` path.
- `src/micronix/libexec/c0/post.c` — `argcvt`, `pfxCall`.
- `src/micronix/libexec/c1/parseast.c` — `arg1w`, `.abi` bits.
- `docs/CCC_LIMITS.md` — the measured compiler limits and the memory
  gate.
