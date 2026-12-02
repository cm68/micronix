# bsh symbols: exports, imports, and header grouping

Produced from the cross-built `cmd/bsh/*.o` objects with `mxnm`.
`global def` is an export from the source; `global undef` is an import.
Names are shown without the C leading underscore.  Library/runtime imports are in `external`.

## Per-source symbols

```text
args:
  exports: clearup, copyargs, dolh, flagadr, flagchar, flagval, freeargs, options, setargs, useargs
  imports blok: free, malloc
  imports error: failed
  imports globals: argfor, comdiv, dolc, dolladr, dolv, flags
  imports io: pop
  imports msg: badopt
  imports name: assnum, make
  external: fentbxw, fexbxw

argscan:
  exports: getarg, gsort, mactrim, nosubst, scan, split, trim
  imports error: sigchk
  imports expand: expand, makearg
  imports globals: gchain
  imports macro: macro
  imports name: ifsnod
  imports stak: endstak, getstak, locstak, staktop
  imports string: cf
  external: adiv, any, fentbxw, fexbxw

blok:
  exports: addblok, blokp, bloktop, brkincr, end, free, malloc
  imports stak: stakbas, stakbot, stakbsy, staktop
  imports string: movstr
  external: fentbxw, fexbxw

builtin:
  exports: builtin
  external: 

cmd:
  exports: chksym, chkword, cmd, inout, list, makefork, makelist, prsym, skipnl, synbad, syncase, term
  imports error: exitsh
  imports globals: flags, iopend, peekc, reserv, wdarg, wdnum, wdset, wdval
  imports main: standin
  imports msg: atline, colon, endoffile, reserved, synmsg, unexpected
  imports print: newline, prn, prp, prs
  imports stak: getstak
  imports word: word
  external: chkpr, fentbw, fentbxb, fentbxw, fentxw, fexbw, fexbxw, fexxw, nextc, prc, swtabw

ctype:
  exports: _ctype1, _ctype2
  external: 

edit:
  exports: histedit
  imports error: sigchk
  imports globals: trapnote
  imports history: histcount, histevent, histfirst
  imports main: output
  external: fentbw, fentbxw, fenterw, fexbw, fexbxw, fexitw, gtty, read, stty, swtab, write

error:
  exports: done, error, exitset, exitsh, failed, rmtemp, sigchk
  imports args: clearup
  imports fault: trapcom
  imports globals: errshell, exitadr, exitval, flags, iotemp, trapnote
  imports msg: colon
  imports name: assnum
  imports print: newline, prp, prs
  imports xec: execexp
  external: exit, fentbw, fenterw, fexbw, fexitw, longjmp, unlink

expand:
  exports: addg, expand, gmatch, makearg
  imports ctype: _ctype2
  imports globals: gchain, trapnote
  imports msg: nullstr
  imports stak: endstak, locstak
  external: close, fentbxw, fexbxw, open, read, stat, swtab

fault:
  exports: chktrap, clrsig, fault, getsig, ignsig, oldsigs, stdsigs, trapcom, trapflg
  imports blok: brkincr, free
  imports error: done, error, exitset
  imports globals: backnote, exitval, flags, trapnote
  imports msg: nospace
  imports setbrk: setbrk
  imports xec: execexp
  external: fentbw, fentbx, fexbw, fexbx, signal

globals:
  exports: argfor, backnote, breakcnt, cmdadr, comdiv, dolc, dolladr, dolv, errshell, execbrk, exitadr, exitval, flags, gchain, iopend, ioset, iotemp, jobline, joblinep, jobsnap, loopcnt, pcsadr, peekc, pidadr, reserv, serial, subshell, tmpnam, trapnote, wdarg, wdnum, wdset, wdval
  external: 

history:
  exports: histcount, histevent, histexpand, histfirst, histread, histsrc
  imports edit: histedit
  imports error: sigchk
  imports globals: trapnote
  imports print: newline
  external: amod, fentbw, fentbxw, fentxw, fexbw, fexbxw, fexxw, read, swidx, write

io:
  exports: chkopen, chkpipe, copy, create, estabf, initf, nosubst, pop, push, rename, tmpfil
  imports argscan: mactrim
  imports ctype: _ctype1
  imports error: error, failed
  imports globals: flags, ioset, iotemp, serial, tmpnam
  imports main: standin, tmpout
  imports msg: badcreate, badopen, piperr
  imports print: itos, numbuf
  imports shim: shmask
  imports stak: cpystak, locstak
  imports string: cf, length, movstr
  imports word: readc
  external: chkpr, close, creat, dup2, fentbw, fentbxw, fentxw, fexbw, fexbxw, fexxw, nextc, open, pipe, write

macro:
  exports: comsubst, flush, macro, quote, quoted, subst
  imports args: flagadr
  imports argscan: trim
  imports cmd: cmd, makefork
  imports ctype: _ctype1, _ctype2
  imports error: error, failed
  imports globals: cmdadr, dolc, dolladr, dolv, exitadr, flags, pcsadr, peekc, pidadr
  imports io: chkpipe, estabf, initf, pop, push
  imports main: output
  imports msg: badparam, badsub
  imports name: assign, lookup
  imports service: await
  imports stak: endstak, locstak, stakbot, staktop, tdystak
  imports string: movstr
  imports word: readc
  imports xec: execute
  external: close, fentbb, fentbw, fentbx, fentbxb, fenterw, fexbw, fexbx, fexbxw, fexitw, swtab, write

main:
  exports: Ldup, beenhere, main, output, settmp, standin, stdfile, tmpout
  imports args: options
  imports blok: addblok, bloktop, end
  imports cmd: cmd
  imports error: done, exitset
  imports fault: ignsig, stdsigs
  imports globals: backnote, breakcnt, cmdadr, comdiv, dolc, dolladr, dolv, errshell, flags, iopend, jobline, joblinep, jobsnap, loopcnt, peekc, pidadr, serial, subshell, tmpnam, trapnote
  imports io: chkopen, estabf, initf
  imports msg: defpath, loginprof, mailmsg, nullstr, profile, readmsg, sptbnl, stdprompt, supprompt
  imports name: assnum, dfault, getenv, ifsnod, mailnod, pathnod, ps1nod, ps2nod
  imports print: itos, numbuf, prs
  imports service: pathopen
  imports setbrk: setbrk
  imports stak: stakchk, tdystak
  imports string: movstr
  imports word: readc
  imports xec: execute
  external: alarm, close, dup, dup2, fentbb, fentbw, fenterb, fexbw, fexitw, getpid, getuid, gtty, qldiy, qstiy, qucmp, sbrk, setjmp, stat

msg:
  exports: arglist, atline, badcreate, baddir, badexec, badfile, badnum, badopen, badopt, badparam, badshift, badsub, badtrap, colon, commands, coredump, defpath, devnull, endoffile, execpmsg, export, fngname, homename, ifsname, illegal, loginprof, mailmsg, mailname, minus, nospace, notfound, notid, nullstr, pathname, piperr, profile, ps1name, ps2name, readmsg, reserved, sptbnl, stdprompt, supprompt, synmsg, sysmsg, toobig, txtbsy, unexpected, version
  external: 

name:
  exports: argnam, assign, assnum, countnam, dfault, exname, fngnod, getenv, homenod, ifsnod, lookup, mailnod, make, namec, namep, namfn, namscan, namwalk, pathnod, printflg, printnam, ps1nod, ps2nod, pushnam, readvar, replace, setenv, setlist, setname, staknam, syslook
  imports argscan: mactrim
  imports blok: free, malloc
  imports ctype: _ctype1, _ctype2
  imports error: failed, sigchk
  imports globals: flags
  imports io: initf, pop, push
  imports main: standin
  imports msg: export, notid, nullstr
  imports print: blank, itos, newline, numbuf, prs
  imports stak: getstak, stakbot, staktop
  imports string: cf, length, movstr
  external: any, dup, environ, fentbxw, fenterw, fentxw, fexbxw, fexitw, fexxw, lseek, nextc, prc, qcmp, trampde

print:
  exports: blank, itos, longbuf, newline, numbuf, prl, prn, prp, prs, stoi
  imports ctype: _ctype2
  imports error: failed
  imports globals: cmdadr, flags
  imports main: output
  imports msg: badnum, colon
  imports string: length
  external: fentbxw, fenterb, fentxq, fexbxw, fexitw, fexxq, ldiv, lmod, qadd, qcmp, qdiv, qldiy, qmod, qneg, qstiy, write

service:
  exports: await, catpath, curjob, errno, execa, execs, getpath, initio, jobbg, jobfg, jobfind, joblist, jobname, jobpoll, jobreaped, jobstop, jobtab, pathopen, post, postclr, pwc, pwlist, xecenv, xecmsg
  imports args: clearup, setargs
  imports argscan: mactrim, trim
  imports error: exitset, exitsh, failed, sigchk
  imports globals: backnote, comdiv, exitval, flags, ioset, jobline, subshell
  imports io: chkopen, create, rename, tmpfil
  imports macro: subst
  imports main: output, standin, tmpout
  imports msg: arglist, badexec, badfile, coredump, defpath, minus, notfound, nullstr, sysmsg, toobig, txtbsy
  imports name: exname, namscan, pathnod, setenv
  imports print: blank, newline, prn, prp, prs, stoi
  imports stak: cpystak, locstak, staktop
  imports string: cf
  external: adiv, amul, any, close, dup, execve, fentbw, fentbx, fentbxw, fexbw, fexbx, fexbxw, jobctl, kill, longjmp, lseek, open, prc, swtab, unlink, wait

setbrk:
  exports: setbrk
  imports stak: brkend
  external: sbrk

shim:
  exports: shmask, umask
  external: fentbw, fexbw

stak:
  exports: brkend, cpystak, endstak, getstak, locstak, savstak, stakbas, stakbot, stakbsy, stakchk, staktop, tdystak
  imports blok: brkincr, free
  imports error: rmtemp
  imports setbrk: setbrk
  imports string: movstr
  external: fenterw, fexitw

string:
  exports: cf, length, movstr
  external: fentbb, fentbxw, fexbw, fexbxw

word:
  exports: readb, readc, word
  imports ctype: _ctype1, _ctype2
  imports error: sigchk
  imports globals: flags, iopend, jobline, joblinep, jobsnap, peekc, reserv, trapnote, wdarg, wdnum, wdset, wdval
  imports history: histread, histsrc
  imports io: copy, estabf
  imports main: standin
  imports msg: reserved
  imports name: syslook
  imports print: newline
  imports stak: endstak, locstak
  external: chkpr, close, fentbb, fentbx, fexbw, fexbx, prc, read

xec:
  exports: execexp, execute, parent
  imports args: freeargs, options, setargs, useargs
  imports argscan: getarg, mactrim, scan, trim
  imports builtin: builtin
  imports cmd: cmd
  imports ctype: _ctype2
  imports error: done, error, exitset, exitsh, failed, sigchk
  imports expand: gmatch
  imports fault: chktrap, clrsig, getsig, ignsig, oldsigs, trapcom
  imports globals: argfor, breakcnt, dolc, dolladr, dolv, execbrk, exitval, flags, gchain, ioset, iotemp, loopcnt, pcsadr
  imports io: chkopen, chkpipe, estabf, initf, pop, push, rename
  imports macro: macro
  imports main: output, settmp
  imports msg: baddir, badshift, badtrap, colon, commands, devnull, execpmsg, illegal, notfound
  imports name: assign, assnum, homenod, lookup, namscan, printflg, printnam, readvar, replace, setlist, setname, syslook
  imports print: blank, newline, prl, prn, prs, stoi
  imports service: await, execa, getpath, initio, jobbg, jobfg, joblist, pathopen, post, postclr
  imports shim: umask
  imports stak: savstak, tdystak
  imports string: cf
  external: alarm, any, chdir, close, dup, fentbw, fentbxw, fexbw, fexbxw, fork, pause, prc, qldiy, signal, swidx, times
```

## Module dependencies

| Source | Imports from |
|---|---|
| `args.c` | blok, error, globals, io, msg, name |
| `argscan.c` | error, expand, globals, macro, name, stak, string |
| `blok.c` | stak, string |
| `builtin.c` | - |
| `cmd.c` | error, globals, main, msg, print, stak, word |
| `ctype.c` | - |
| `edit.c` | error, globals, history, main |
| `error.c` | args, fault, globals, msg, name, print, xec |
| `expand.c` | ctype, globals, msg, stak |
| `fault.c` | blok, error, globals, msg, setbrk, xec |
| `globals.c` | - |
| `history.c` | edit, error, globals, print |
| `io.c` | argscan, ctype, error, globals, main, msg, print, shim, stak, string, word |
| `macro.c` | args, argscan, cmd, ctype, error, globals, io, main, msg, name, service, stak, string, word, xec |
| `main.c` | args, blok, cmd, error, fault, globals, io, msg, name, print, service, setbrk, stak, string, word, xec |
| `msg.c` | - |
| `name.c` | argscan, blok, ctype, error, globals, io, main, msg, print, stak, string |
| `print.c` | ctype, error, globals, main, msg, string |
| `service.c` | args, argscan, error, globals, io, macro, main, msg, name, print, stak, string |
| `setbrk.c` | stak |
| `shim.c` | - |
| `stak.c` | blok, error, setbrk, string |
| `string.c` | - |
| `word.c` | ctype, error, globals, history, io, main, msg, name, print, stak |
| `xec.c` | args, argscan, builtin, cmd, ctype, error, expand, fault, globals, io, macro, main, msg, name, print, service, shim, stak, string |

## Proposed small header set

| Header | Exports declared |
|---|---|
| `bshglob.h` | `globals.c`, `msg.c`, and `main.c` data (`standin`, `output`, `tmpout`, `stdfile`, `beenhere`) |
| `bshmem.h` | `stak.c`, `blok.c`, `string.c`, `setbrk.c`, `ctype.c` |
| `bshio.h` | `io.c`, `print.c`, `error.c` |
| `bshparse.h` | `name.c`, `word.c`, `expand.c`, `macro.c`, `argscan.c`, `args.c` |
| `bshexec.h` | `cmd.c`, `xec.c`, `service.c`, `fault.c`, `history.c`, `edit.c`, `builtin.c`, `shim.c`, and `main.c` functions (`main`, `Ldup`, `settmp`) |

`defs.h` keeps only the base types, macros, and includes.  Each `.c` includes `defs.h` plus
the group headers for the groups it imports, and its own group header for self-prototypes.
The headers contain declarations only; no function definition is duplicated.

### Feasibility

- The import graph has cycles (`io` <-> `name`/`word`, `error` <-> `fault`/`xec`, `macro` <-> `xec`/`service`).
  That is fine for headers: they declare symbols and do not include each other.
- `globals` and `msg` are leaves; their data can be declared once in `bshglob.h`.
- The largest consumers (`xec`, `service`, `main`, `msg`) import from most groups and will still carry
  the largest declaration sets.  If they remain over the 16-bit pass0 heap, use a generated per-file
  import header (the symbol map above gives exactly what each file needs) or free additional heap.
- The small/mid files (`argscan`, `blok`, `expand`, `history`, `edit`) only need a few groups and should
  benefit most from the split.
