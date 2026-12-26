# A version is a minimum

> The version in [`tools.cmake`](../../cmake/settings/tools.cmake) is **the oldest one that builds the project, for everybody**, and every newer one does so too, without a switch. No check asks for one exact version, and none has an upper end.

## Why

With an older tool each computer builds a little differently, and a fault that the newer one finds stays hidden. And who has a newer one than the project was refused, though it works.

## How

1. `RELEASE` is the minimum. There is no second number for "still works", and nobody writes one: a file takes CMake's from [`ScfaPolicy.cmake`](../../cmake/ScfaPolicy.cmake).
2. **Fetch before you refuse.** What a row has an address for is brought by [`ScfaBringTools.cmake`](../../cmake/ScfaBringTools.cmake), without administrator rights and without touching the system. Only what cannot be fetched stops a command.
3. What stops does so before any work. Code asks `scfa_at_least`, or `scfa_too_old` to say it before a build. The message has the version found, the minimum and the line that installs it.
4. [Every raise brings its new abilities](every-raise-brings-its-new-abilities.md).
5. A newer version fails? Cure the code. A limit is never the answer.

## Example

```cmake
# wrong
if(NOT found STREQUAL "1.2.3")

# right
scfa_at_least(LINUX tool "${found}" "the tool" "scfa fetch")
```

## Guard

[`ToolRules.AVersionIsOnlyAMinimum`](../../tests/launch/ToolRules.cpp), and the test `bring_tools`

## Exception

- **A package of a release** is made with exactly `RELEASE`: all its players get the same program. So `scfa package` stops with another compiler, glibc or NDK when it is given `--version <tag>` or the commit is a release. It limits no other build; `scfa health` only says that yours differs.
- **Lists with digests** (`requirements.txt` and the like) name what is downloaded, not what is allowed.
