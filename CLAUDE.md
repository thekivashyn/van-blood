# VẦN: notes for whoever works on it next

A notebook for rap lyrics on Windows: one exe, no installer. The only thing it does on the network is to look for a
newer version of itself. Blood 0.0.22 (`van/*.blood`) plus C17 for everything that touches Windows (`van/*.c`).
README.md (Vietnamese) says what it does and which file does what, `docs/Phat hanh.md` how it is handed out.
People who use VẦN are addressed as "bạn". This repository is public: nothing about people or computers belongs in it.

## Commands

- `powershell -ExecutionPolicy Bypass -File build.ps1 [-OutputName X.exe]`: check, unit tests, lint, build. About 15 s.
- `python -X utf8 qa.py [X.exe] [words]`: drives the real program in hidden windows. About 50 s for everything.
- `python -X utf8 firstrun.py [X.exe] [older.exe]`: three first-time users and one who updates from the release before,
  without test mode, on a desktop nobody sees. 15 s.
- `python -X utf8 release.py [0.9.1]`: number, build, all tests, signature, secret check, Defender, into `release/`.
- `python -X utf8 release.py --soat`: does the next push carry anything secret? Run it before every push. A local hook
  (`.git/hooks/pre-push`, not part of a clone) does so by itself: `exec python -X utf8 release.py --soat`.
- `python -X utf8 updates.py`: what people get now. `publish` gives everybody the newest package. That cannot be taken
  back, so it is the owner's own click in the window of `codes.py`, unless they ask for it.
- `python codes.py`: that window, which also hands out codes. `new`, `give`, `check`, `stats` work without it.
- `rhymes/make.py DATA WORK`: the word bank. Its top names the downloads. Only needed when the words change.

## Making a new version

1. Change code, add tests (`*_tests.blood` for logic, a `test_…` in qa.py for behaviour).
2. Write a section in CHANGELOG.md and what users notice in `news()` in `van/about.blood`, at most eight lines.
3. `release.py X.Y.Z`. It stops when anything is missing. Look at the result before telling the owner it is done.
4. Commit and push the source (branch `dev` of github.com/thekivashyn/van-blood), so that the release on GitHub gets the
   right one. Then the owner publishes.

## Rules that keep people's VẦN working

- **Codes that were handed out must open every later version.** Never edit numbers or codes in `codes/codes.csv`, never
  change SYMBOLS, SALT, ROUNDS, STEP or START (they are in codes.py, `license.blood` and `codes.c`). Add codes with
  `codes.py new`; `write_table` refuses to lose one.
- `codes/` is secret: not in a release, a repository, a chat, an online service or a test log. Five codes marked
  "Thử máy" belong to qa.py.
- **Every VẦN out there must be able to get the next version.** It looks at `RELEASES` (about.blood), believes only the
  key in `signer` (update.c, the other half is `codes/khoa-ky.txt`), reads `latest.txt` as `understand` does, and starts
  the new program with `/check NUMBER`, which has to end with 0 and write nothing. Changing any of these cuts people
  off. New lines in `latest.txt` are fine, older versions skip them.
- Songs live in `%LOCALAPPDATA%\VanBlood`, on the owner's computer too. Tests use copies (qa.py sets LOCALAPPDATA).
- New fields in `Library`/`Session` need a default, then old files still open. When a field changes its meaning, raise
  `FORMAT` in `model.blood` and convert in `parse_lib`: older programs then leave the file alone.
- The window class `VanBloodWindow`, `WM_APP+3` (tells the version) and the uninstall key `…\Uninstall\VAN` are how
  versions find each other. Keep them.
- Sources of the word bank must allow handing out: no GPL lists. `docs/`, `sources()` in about.blood and `ABOUT` in
  make.py name them all.

## Things that cost time before

- `std.sys.Clock.now()` counts from when Windows started. For a date use `today()` in gate.blood.
- `ld_flags` in package.blood refuses linker options. build.ps1 passes them through `CCC_OVERRIDE_OPTIONS` (static C
  runtime, van.res, map file). A plain `blood build` gives a program without icon that needs VCRUNTIME140.dll.
- Blood: `let` is mutable, `f(mut x)` at the call, no `+` on strings, number literals need a type (`0i32`), no stored
  closures, `needs` before `fails`, one top-level name per package. Lint stays at 0 findings.
- `Win.begin()` … `Win.end()` draws a frame, `Win.event(rest)` waits. Ids live in ids.blood, those that C knows also in
  van.h.
- Tests never show a window, play a sound or touch the clipboard (`testing` in win.c), and never ask the real place for
  a newer version. Keep it that way: the owner works on the same computer. The clipboard of a test is the window title,
  `VAN_TEST_*` variables do the rest, `VAN_TEST_UPDATE` names a shop of `updates.Shop`.
- The first start of a new exe can take half a minute while Windows Defender reads it. It also holds the first files such
  a program writes, for up to ten seconds. So the window's thread never writes: `Win.keep` queues a file (disk.c) and
  `Win.kept` tells how it went. `test_slow_disk` and firstrun.py watch over that.
- An error file from a user: Blood errors name the file and the line. For `crash … Van.exe+N`, N is a decimal
  offset: look 0x140000000 + N up in the `van.map` of that release (column Rva+Base).

- A newer version takes its place on the disk while the old one still runs (Windows lets a running program be renamed):
  many people never close an app, they shut the computer down.

## Ideas that need the owner first

A small server (one code on so many computers), a certificate for signing (no blue SmartScreen warning), a page to
download from. `CONTACT` and `CONTACT_LINK` in about.blood put a button to the owner on the code screen.
