# Every version stands in one file

> **Every version comes from [`cmake/settings/tools.cmake`](../../cmake/settings/tools.cmake)**: of a tool, a library, an image, an SDK and anything else that is downloaded. It is the **newest stable release** and stands there with its digest, **nowhere else**, in no script, workflow, comment or text.

## Why

Copies drifted apart unseen ([#825](https://github.com/Draiget/scfa-re/issues/825)), and nobody heard of newer ones ([#1090](https://github.com/Draiget/scfa-re/issues/1090)).

## How

1. Take what is there from its row:

   | You need | Take it with |
   |---|---|
   | a tool | `scfa_tool_of` of [`ScfaTools.cmake`](../../cmake/ScfaTools.cmake), whose head says how a script asks |
   | a library | `scfa_library_of` there; for a build `scfa_dependency_download` |
   | a tool, in a workflow | [this action](../../.github/actions/tools/action.yml) |
   | a number, in Gradle | `releaseOf` |
   | a version, in a document | a link to the file and the row's name |

2. Something new gets a row: the release as its source names it today, `NEWEST` for the look of each night, the digest, and `FREE` or `PROOF`.
3. **A row goes up as soon as something newer is out**, or a vulnerability is known. Only a red check holds it, and is then the next work: [Changing a version](../development/TOOLCHAINS.md#changing-a-version). What cannot go up today says why in `HELD`.
4. Everything has to keep working with the original game; a row with `PROOF` says what to show: [What a raise has to prove](../development/TOOLCHAINS.md#what-a-raise-has-to-prove).

## Example

```cmake
# wrong, wherever it stands
curl -LO https://example.org/lib-1.2.3.tar.xz

# right: tools.cmake
scfa_library(lib RELEASE 1.2.3
  NEWEST github:example/lib
  FREE "why a raise cannot part the players of a game"
  URL https://example.org/lib-<release>.tar.xz
  SHA256 any <digest>)
```

## Guard

[`VersionRules.EachVersionHasOneHome`](../../tests/launch/VersionRules.cpp) finds each declaration, each new way to download and each release that a guide repeats.

## Exception

- **Lists of packages and actions that [Dependabot](../../.github/dependabot.yml) raises.** The test fails for one that it does not read.
- **A copy that Docker, Go or a job [must have](workflows-take-versions-and-settings-from-their-source.md).** A test compares it.
- **A measurement** names what made it.
