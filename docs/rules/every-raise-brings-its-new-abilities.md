# Every raise brings its new abilities

> Whoever raises a version **takes in what the new one can do**: all that makes the game, the builds or the tests better, even a little.

## Why

A raise that only changes the number leaves the gain behind, and nobody looks a second time. Old workarounds stay after their cause is gone.

## How

1. Read what the maker says of **each release between** the old and the new one, not a summary. The pull request of [`tool-updates.yml`](../../.github/workflows/tool-updates.yml) links them; `NOTES` in the row has the address where GitHub has none.
2. Ask of each point: does it make the game, a build, a test or the cache faster? Does it find more faults? Can code of ours go? One yes is enough.
3. Look at the whole layer, not only at the line that the note names: settings, presets, cache, workflows, documents.
4. **Measure before and after**, with one thing changed. A small gain counts when it is larger than the difference between two equal runs.
5. Write down what is taken, and what is not and why, in the two open points of the pull request.

What reaches the simulation needs its [proof](../development/TOOLCHAINS.md#what-a-raise-has-to-prove) as well.

## Example

A new linker can keep its work between links: the setting goes into [`cmake/settings`](../../cmake/settings) with the seconds that it saves.

## Guard

[`ToolRules.EachRowIsKeptUpToDate`](../../tests/launch/ToolRules.cpp): each row says where its maker tells what is new. The test `tool_updates`: these links and the two points stand in each pull request, and the issue names one where they are still open.

## Exception

A new major release whose abilities need work of their own: the raise goes in, and each ability gets an issue.
