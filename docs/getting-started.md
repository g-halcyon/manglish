# Getting Started

## 1. Build

**Windows:** install the Visual Studio Build Tools with the C++ workload, then
run `build.bat`. It finds the tools by itself and creates `manglish.exe`.

**Linux / macOS:** install a C++17 compiler (GCC 9 or Clang 10, or newer) and
run `./build.sh`. It creates `./manglish`. At run time, `db` uses the system's
SQLite library and the HTTP client uses libcurl; most systems have both.

The commands below assume `manglish` is on your `PATH`. Otherwise write
`.\manglish` or `./manglish`.

## 2. Run something

```sh
manglish examples/hello.mang
manglish examples/maps_closures.mang
manglish examples/server.mang        # then open http://localhost:8080
```

Without a file name you get an interactive prompt:

```
>>> ithu x = 20
>>> x * 2 + 2
42
```

## 3. Write your first program

```mang
// ente aadya program (my first program)
cheyyuka square(n) { thirichu n * n }

oro (i ithil range(1, 6)) {
    kanikkuka "${i} squared = ${square(i)}"
}
```

Save it as `first.mang` and run `manglish first.mang`. Anything after the file
name arrives in the array `ARGS`.

## 4. Find mistakes early

`manglish check first.mang` reports syntax errors and misspelled names without
running the program. Errors while running show the line and how the program got
there:

```
Ayyo! Line 7: 'scor' enna variable kandilla (undefined variable)
    vilichathu (called from) show() — first.mang:12
```

## 5. Test

Put tests in a file ending in `_test.mang` and run `manglish test`. See
[test](standard-library.md#test).

## 6. Ship

`manglish build first.mang -o first` creates one executable containing the
program and every module it imports. The other computer needs nothing else.

`manglish web page.mang` runs a program in the browser, and
`manglish web page.mang -o page.html` saves it as one page. See the
[web app guide](web-guide.md).

On Windows, `mangc input.mang output.exe` uses the
[self-hosted compiler](self-hosting.md) instead. It supports a small subset of
the language and needs the C++ tools.

## Where to go next

- [language-reference.md](language-reference.md) for the whole language
- [backend-guide.md](backend-guide.md) to build an API
- [web-guide.md](web-guide.md) to build pages for the browser
- [time-travel.md](time-travel.md) for what makes Manglish unusual
