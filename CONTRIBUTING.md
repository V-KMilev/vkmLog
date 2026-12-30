# Contributing to vkmLog

Thank you for wanting to help. This page is for changing vkmLog itself; a bug or a question goes in an [issue](https://github.com/V-KMilev/vkmLog/issues).

## Before you write code

Open an issue for anything bigger than a fix, so the shape is agreed before the work is done. Read the [README](README.md) and [how it works](docs/how-it-works.md) first: the README's rules are promises consumers rely on. A line keeps the form `parseLine` reads back, and a change that moves it says so and why.

## Build and test

vkmLog builds alone, with its suite, as CI does:

```sh
git clone https://github.com/V-KMilev/vkmLog
cd vkmLog
cmake -S ci -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

`ci/CMakeLists.txt` is a consumer that adds vkmTest for the suite, and fails the build on a warning in the library or its suite.

It is developed inside vkmEngine, which pins it at `modules/vkmLog`, a checkout of this repository. The engine does not build this suite. Run the engine's own tests on a change too, as they use the library as a game does. The engine's [CONTRIBUTING.md](https://github.com/V-KMilev/vkmEngine/blob/master/CONTRIBUTING.md#build-and-test) says how.

## What a pull request needs

A pull request goes to `dev`, where work happens; `master` takes releases alone. It needs a clean build with no warnings in GCC and in Clang (C++17, GCC 15.2 or Clang 21.1.8, CMake 3.28: the versions CI builds with, from `ci/toolchain.json`), a passing suite, a test you saw fail without your fix, and the README and `docs/` updated in the same commit. A commit message is lowercase `type(scope): summary` under 72 characters, the scope a folder's name where one fits, with a `!` before the colon for a breaking change, then a few lines on what the change does as a whole and why. One subject per pull request, in as few commits as tell it.

## The license

vkmLog is source-available under the [vkmEngine License](LICENSE), not an open-source license. By submitting a contribution you grant the licensor the license its Contributions section describes, and confirm the work is yours to give. Changed code may be shared only as a contribution here or in a fork within this repository's GitHub fork network.
