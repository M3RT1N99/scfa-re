# What the job of each night makes of the answers of servers, with answers of the test's own: known vulnerabilities
# (cmake/ScfaToolAdvisories.cmake) and the rows that are raised (cmake/ScfaToolRaise.cmake). ctest runs it as
# `tool_updates`. It uses no network and writes nothing.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaPolicy.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaToolRaise.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaToolAdvisories.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ScfaToolUpdates.cmake")

string(REPEAT "a" 40 OF_THE_TAG)
string(REPEAT "1" 64 digest)
string(REPEAT "2" 64 new_digest)
set(rows "
scfa_library(first RELEASE 1.0
  FREE \"drawing alone\"
  NEWEST github:One/first
  URL any https://github.com/One/first/releases/download/v<release>/first-<release>.tar.gz
  SHA256 any ${digest})
scfa_library(second RELEASE 2.0
  PROOF \"recorded games\"
  NEWEST pypi:second
  JUDGED CVE-2,CVE-3 \"we never call it\"
  URL any https://files.org/20250101/second-20250101.zip
  SHA256 any ${digest})

# A text between the rows.
scfa_library(third RELEASE 3.0
  FREE \"drawing alone\"
  HELD \"waits for the mirror\"
  UNASKED \"OSV has none of its kind\"
  SHA256 any ${digest})
")

if(DEFINED BAD) # a line that has to be refused, which ends this process
  scfa_raise_rows(text raised copies links "${rows}" "${BAD}" "")
  return()
endif()

function(has what text part)
  string(FIND "${text}" "${part}" at)
  if(at EQUAL -1)
    message(SEND_ERROR "${what}: no \"${part}\" in\n${text}")
  endif()
endfunction()

# ---- The file of another commit ----

# The workflows of master read that of each open pull request, which can have words of another time.
set(former "
scfa_tool(ALL cmake RELEASE 4.5.1
  FLOOR 3.31
  SHA256 linux-x64 ${digest})
scfa_tool(WINDOWS llvm RELEASE 22.1.7
  NOFLOOR \"it has to be this one\"
  LATER 3
  SHA256 windows-x64 ${digest})
scfa_tool(ANDROID ndk RELEASE 29.0.1
  SHA256 linux-x64 ${digest})
")
_scfa_workflow_outputs(outputs "${former}")
has("another commit's file" "${outputs}" "windows-llvm=22.1.7\n")
has("another commit's file" "${outputs}" "windows-llvm-sha256=${digest}\n")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../../cmake/settings/tools.cmake" now)
_scfa_workflow_outputs(outputs "${now}")
string(REGEX MATCH "zst-windows-x64 ([0-9a-f]+)" _ "${now}")
has("this commit's file" "${outputs}" "windows-llvm-sha256=${CMAKE_MATCH_1}\n")

# Only a commit that has no such file yet gets this one's versions, and no digest is left out: each of the rest stops.
if(DEFINED STOPS)
  if(STOPS STREQUAL "no digest")
    string(REPLACE "SHA256 windows-x64" "SHA256 windows-arm64" former "${former}")
    _scfa_workflow_outputs(outputs "${former}")
  else()
    _scfa_rows_of_commit(theirs git "${STOPS}")
  endif()
  return()
endif()
foreach(STOPS IN ITEMS "no digest" 0123456789012345678901234567890123456789)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DSTOPS=${STOPS}" -P "${CMAKE_CURRENT_LIST_FILE}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}" RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE error)
  if(status EQUAL 0)
    message(SEND_ERROR "the versions of another commit, ${STOPS}: it goes on")
  endif()
endforeach()
set(empty_tree 4b825dc642cb6eb9a060e54bf8d69288fbee4904) # git has it in each repository
_scfa_rows_of_commit(theirs git "${empty_tree}")
if(NOT theirs STREQUAL "")
  message(SEND_ERROR "a commit without the file has rows: ${theirs}")
endif()

# ---- A comment behind a word ----

scfa_read_tools("scfa_tool(ALL a RELEASE 1.2 # why
  URL x https://a/b.zip # as before, \"so\"
  HELD \"until # 5 is \" # then
  SHA256 x 12)
" names commented)
has("a comment behind a word" "${commented_ALL_a_RELEASE}|${commented_ALL_a_URL}|${commented_ALL_a_HELD}|${commented_ALL_a_SHA256}|"
  "1.2|x https://a/b.zip|until # 5 is |x 12|")

# ---- Known vulnerabilities ----

function(_scfa_commit_of out repository tag)
  set(${out} "${OF_THE_TAG}" PARENT_SCOPE)
  if(COMMIT_SILENT)
    set(${out} "" PARENT_SCOPE)
  endif()
endfunction()
function(_scfa_ask_osv out path question)
  if(path STREQUAL "querybatch")
    set(${out} "${ANSWER}" PARENT_SCOPE)
    if(COMMIT_SILENT)
      return()
    endif()
    # A project on GitHub by its commit and by both spellings of its name: OSV finds other ids by each.
    has("the questions" "${question}" "{\"commit\":\"${OF_THE_TAG}\"},\
{\"package\":{\"ecosystem\":\"GIT\",\"name\":\"github.com/One/first\"},\"version\":\"v1.0\"},\
{\"package\":{\"ecosystem\":\"GIT\",\"name\":\"github.com/one/first\"},\"version\":\"v1.0\"},\
{\"package\":{\"ecosystem\":\"PyPI\",\"name\":\"second\"}")
  else()
    set(${out} "${ABOUT}" PARENT_SCOPE)
  endif()
endfunction()
set(ABOUT [[{"details":"Bad <img src=x> @somebody | [a](http://x.y) `z`","affected":[{"database_specific":{"fixed":"0.9.1"}},{"fixed": "1.2.0"},{"fixed": "1.1.4"}]}]])
scfa_read_tools("${rows}" names tool)

function(_scfa_release_has out repository tag commit)
  set(${out} OFF PARENT_SCOPE)
  if("${repository} ${tag} ${commit}" STREQUAL "One/first v1.0 ${REPAIR}")
    set(${out} ON PARENT_SCOPE)
  endif()
endfunction()
# The answers to the two old releases, and then to: the commit of the first row, both of its names, the second row.
function(answers)
  set(results "{\"vulns\":[{\"id\":\"CVE-old\"}]},{\"vulns\":[{\"id\":\"CVE-old\"}]}")
  foreach(ids IN LISTS ARGN)
    string(REGEX REPLACE "([^,]+)" "{\"id\":\"\\1\"}" ids "${ids}")
    string(REPLACE "{\"id\":\"-\"}" "" ids "${ids}")
    string(APPEND results ",{\"vulns\":[${ids}]}")
  endforeach()
  set(ANSWER "{\"results\":[${results}]}" PARENT_SCOPE)
endfunction()

function(look)
  scfa_find_advisories(report notes silent gone tool ${names})
  set(todo "${report}")
  string(APPEND report "${notes}")
  foreach(result IN ITEMS report todo silent gone)
    set(${result} "${${result}}" PARENT_SCOPE)
  endforeach()
endfunction()

answers(- - CVE-1 CVE-2,CVE-3) # the first one is known by its name in small letters alone, as a release of FFmpeg was
look()
has("a known one" "${report}" "## Known vulnerabilities")
has("a known one" "${report}" "| `LIBRARY first` | 1.0 | [CVE-1](https://osv.dev/vulnerability/CVE-1) | Bad img src x somebody a (http x.y) z | 1.1.4 | drawing alone |")
has("a judged one" "${report}" "[CVE-2](https://osv.dev/vulnerability/CVE-2) | we never call it |")
has("one reason for two" "${report}" "[CVE-3](https://osv.dev/vulnerability/CVE-3) | we never call it |")
if(silent OR gone)
  message(SEND_ERROR "known and judged: silent \"${silent}\", gone \"${gone}\"")
endif()

answers(CVE-1 CVE-1,CVE-4 CVE-4 CVE-2,CVE-3)
look()
string(REGEX MATCHALL "vulnerability/CVE-[14]" lines "${report}")
if(NOT lines STREQUAL "vulnerability/CVE-1;vulnerability/CVE-4")
  message(SEND_ERROR "three answers about one row are not joined: ${lines}")
endif()

# OSV names more releases than those with the fault: one whose repair is in the history of ours is told apart, by its commit.
string(REPEAT "b" 40 REPAIR)
string(REPEAT "c" 40 other)
set(about_before "${ABOUT}")
set(ABOUT "{\"summary\":\"Bad\",\"events\":[{\"fixed\":\"${REPAIR}\"},{\"fixed\":\"${other}\"}]}")
answers(- - CVE-1 CVE-2,CVE-3)
look()
has("a repaired one" "${report}" "Repaired in our release")
has("a repaired one" "${report}" "| Bad | [commit](https://github.com/One/first/commit/${REPAIR}) |")
if(report MATCHES "## Known vulnerabilities")
  message(SEND_ERROR "a repaired one is still open:\n${report}")
endif()
# The nightly issue is closed by an empty report, so what nobody has to do anything about stands in the notes alone.
if(todo)
  message(SEND_ERROR "nothing is to do, and the report says something:\n${todo}")
endif()
set(ABOUT "{\"summary\":\"Bad\",\"events\":[{\"fixed\":\"${other}\"}]}")
look()
has("one that is repaired elsewhere" "${report}" "## Known vulnerabilities")

# OSV looks through the history itself when it is asked by commit: what it names then is open, whatever we find there.
set(ABOUT "{\"summary\":\"Bad\",\"events\":[{\"fixed\":\"${REPAIR}\"}]}")
answers(CVE-1 CVE-1 - CVE-2,CVE-3)
look()
if(NOT report MATCHES "## Known vulnerabilities" OR report MATCHES "Repaired in our release")
  message(SEND_ERROR "one that the commit has is called repaired:\n${report}")
endif()

# A branch point is "fixed" for one branch and "introduced" for the next. These are the events of CVE-2026-145314, which
# FFmpeg 9.0 has: of the commits here only that branch point is in its history.
set(REPAIR 6b213175c90534e0ad1924bfeba2cf7e20db5bf2)
set(ABOUT [[{"summary":"Bad","affected":[{"ranges":[{"type":"GIT","events":[{"introduced":"0"},
{"fixed":"64f08760e20e4b48b5278f1cc1f8829f3c198f5c"},{"introduced":"083443d67cb159ce469e5d902346b8d0c2cd1c93"},
{"fixed":"6b213175c90534e0ad1924bfeba2cf7e20db5bf2"},{"introduced":"6b213175c90534e0ad1924bfeba2cf7e20db5bf2"},
{"fixed":"bfc1195a2bc9b3d88cd4d1fddfb23193a6ef08ee"},{"introduced":"140fd653aed8cad774f991ba083e2d01e86420c7"},
{"fixed":"254f19d922331abe208bd4f0b7df0fb0d493fd4a"},{"introduced":"638b521c7b09e00514aa13ade43c389b4b40ddfd"},
{"fixed":"b591b1fc0f69af869a2462963b96ef8aeeb456b6"},{"introduced":"d32b387f2b0a484599d4587d651891f0c63c4238"},
{"fixed":"76c070aa057b590b75343e848f8b98b03c496572"},{"fixed":"f1a000d41f3b5de2c305b5abb6e2718d070fedcc"},
{"fixed":"9b7ca3b71d3e"}]}]}]}]])
answers(- - CVE-1 CVE-2,CVE-3)
look()
if(NOT report MATCHES "## Known vulnerabilities" OR report MATCHES "Repaired in our release")
  message(SEND_ERROR "one is called repaired by the commit where a branch begins:\n${report}")
endif()
set(ABOUT "${about_before}")

answers(- - - -)
look()
has("a row that is not asked for" "${report}" "| `LIBRARY third` | OSV has none of its kind |")
if(report MATCHES "vulnerability/" OR silent OR NOT gone STREQUAL "LIBRARY second CVE-2;LIBRARY second CVE-3")
  message(SEND_ERROR "none, and one that is judged is gone: \"${report}\", silent \"${silent}\", gone \"${gone}\"")
endif()

# A row that nobody can ask for and that says nothing about it would read as "none".
scfa_read_tools("
scfa_tool(ALL fourth RELEASE one/image:1.2.3@sha256:${digest}
  FREE \"drawing alone\")
" ANOTHER tool)
scfa_find_advisories(report notes silent gone tool ${names} ${ANOTHER})
has("a row with neither a question nor a reason" "${silent}" "ALL fourth (the row needs TAG or UNASKED)")
set(tool_ALL_fourth_TAG "one/image <version>")
_scfa_osv_questions(own missing tool_ALL_fourth)
has("the number in the name of an image" "${own}"
  "{\"package\":{\"ecosystem\":\"GIT\",\"name\":\"github.com/one/image\"},\"version\":\"1.2.3\"}")

# The rows themselves: each has a question or the reason why not, and never both, as the reason would be an old one.
scfa_read_tools("${now}" every row)
list(LENGTH every count)
string(REGEX MATCHALL "\nscfa_(tool|library|image)[(]" there "${now}")
list(LENGTH there there)
if(NOT count EQUAL there)
  message(SEND_ERROR "${count} of the ${there} rows of cmake/settings/tools.cmake were looked at")
endif()
foreach(name IN LISTS every)
  string(REPLACE " " "_" place "row_${name}")
  _scfa_osv_questions(own missing "${place}")
  if(missing)
    message(SEND_ERROR "${name}: ${missing}")
  elseif(own AND ${place}_UNASKED)
    message(SEND_ERROR "${name} is asked for, and has UNASKED: take the word out of the row")
  elseif(NOT own AND NOT ${place}_UNASKED)
    message(SEND_ERROR "${name}: nobody asks for its known vulnerabilities. The row needs TAG or UNASKED")
  endif()
endforeach()

foreach(ANSWER IN ITEMS "" "{}" "<html>" [[{"results":[{}]}]])
  look()
  if(NOT silent OR gone)
    message(SEND_ERROR "the answer \"${ANSWER}\" reads as none")
  endif()
endforeach()
set(ANSWER [[{"results":[{"vulns":[{"id":"CVE-old"}]},{},{},{},{},{"vulns":[{"id":"CVE-2"},{"id":"CVE-3"}]}]}]])
look()
has("nothing for an old release" "${silent}" "the control by name finds nothing")
set(ANSWER [[{"results":[{"vulns":[{"id":"o"}]},{"vulns":[{"id":"o"}]},{"next_page_token":"x"},{},{},{"vulns":[{"id":"a b; rm"},{"id":"CVE-2"}]}]}]])
look()
has("a second page" "${silent}" "the rest of the ids of LIBRARY first")
has("an id that is none" "${silent}" "an id of LIBRARY second that is none")
set(COMMIT_SILENT ON)
set(ANSWER "")
look()
has("no commit" "${silent}" "LIBRARY first (the commit of v1.0 in One/first)")

# ---- Rows that are raised ----

set(list
  "LIBRARY first RELEASE 1.1.0"
  "LIBRARY first SHA256 any ${new_digest}"
  "LIBRARY first NOTES v1.1.0"
  "LIBRARY first NOTES v1.0.5"
  "LIBRARY second RELEASE 2.1"
  "LIBRARY second URL any https://files.org/20250202/second-20250202.zip"
  "LIBRARY second SHA256 any ${new_digest}")
scfa_raise_rows(text raised copies links "${rows}" "${list}" FREE)
if(NOT raised STREQUAL "LIBRARY first")
  message(SEND_ERROR "the free ones: ${raised}")
endif()
string(REPLACE "first RELEASE 1.0" "first RELEASE 1.1.0" wanted "${rows}")
string(FIND "${wanted}" "${digest}" at)
string(SUBSTRING "${wanted}" 0 ${at} before)
math(EXPR at "${at} + 64")
string(SUBSTRING "${wanted}" ${at} -1 after)
if(NOT text STREQUAL "${before}${new_digest}${after}")
  message(SEND_ERROR "the free ones: more or less than the row was changed\n${text}")
endif()
scfa_raise_body(body "${rows}" "${text}" "${raised}" FREE "${list}" "")
has("the text of the free ones" "${body}" "| `LIBRARY first` | 1.0 | 1.1.0 | drawing alone |")
has("the text of the free ones" "${body}" "- [x] **None.**")
has("the notes" "${body}" "- `LIBRARY first`: [v1.0.5](https://github.com/One/first/releases/tag/v1.0.5), [v1.1.0](https://github.com/One/first/releases/tag/v1.1.0)")
has("the open points" "${body}" "- [ ] **New abilities taken:**\n- [ ] **Not taken, and why:**\n")
string(REPLACE "- [ ] **New abilities taken:**" "- [x] **New abilities taken:** `--fast; [all]`, 3 s less" former "${body}")
scfa_raise_body(body "${rows}" "${text}" "${raised}" FREE "${list}" "${former}")
if(NOT body STREQUAL former)
  message(SEND_ERROR "what somebody wrote about new abilities is gone:\n${body}")
endif()

scfa_raise_rows(text raised copies links "${rows}" "${list}" PROOF)
has("those with a proof" "${raised}" "LIBRARY second")
has("those with a proof" "${text}" "https://files.org/20250202/second-20250202.zip")
has("those with a proof" "${text}" "first RELEASE 1.0")
scfa_raise_body(body "${rows}" "${text}" "${raised}" PROOF "${list}" "")
has("the text of those with a proof" "${body}" "**Needs more than green checks before a merge:**")
has("the text of those with a proof" "${body}" "- [ ] **None.**")

# ---- What the job writes to ----

# Anybody's fork can have a branch bot/tools-free. Its pull request is not the job's.
foreach(file IN ITEMS .github/scripts/raise-tools.sh .github/workflows/tool-updates.yml)
  file(READ "${CMAKE_CURRENT_LIST_DIR}/../../${file}" text)
  string(REGEX REPLACE "\\\\\n *" "" text "${text}") # each command on one line
  string(REGEX REPLACE "[][;]" "" text "${text}")
  string(REGEX MATCHALL "gh pr list --head [^\n]*" asked "${text}")
  if(NOT asked)
    message(SEND_ERROR "${file} asks for no pull request of a branch any more: this look goes")
  endif()
  foreach(line IN LISTS asked)
    has("${file}" "${line}" "isCrossRepository | not")
  endforeach()
endforeach()
# A source without an answer has no line in what goes from one job to the other, which must not read as "nothing new".
has("a silent source" "${text}" "answers: \${{ steps.releases.outcome }}")
has("a silent source" "${text}" "ANSWERS: \${{ needs.look.outputs.answers }}")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../../.github/scripts/raise-tools.sh" script)
string(FIND "${script}" "\"$ANSWERS\" != success" asks)
string(FIND "${script}" "Nothing of this kind is behind" ends)
if(asks EQUAL -1 OR ends LESS asks)
  message(SEND_ERROR "raise-tools.sh ends with \"nothing is behind\" before it asks whether every source answered")
endif()
# With nothing left to raise the list is empty, and the pull request of before is still open: the job that closes it has to
# run then too, and only when everybody answered.
string(REGEX MATCH "\n  raise:\n.*\n  tell:\n" job "${text}")
string(REGEX MATCH "\n    if: [^\n]*" when "${job}")
has("nothing left to raise" "${when}" "needs.look.outputs.raises != '' || needs.look.outputs.answers == 'success'")
has("nothing left to raise" "${script}" ": \"\${RAISES?}\"") # an empty one is right there
has("a run by hand" "${text}" "github.ref == 'refs/heads/master'")
has("a look that has failed" "${text}" "elif  \"$LOOKED\" != success  then")

# ---- Archives of Homebrew ----

# Their address is their digest, which its list of packages has. What the tool loads can be the same as before.
set(kit_digest "${digest}") # the function below runs where `digest` is another one
function(_scfa_read_page out address)
  set(has 9.0)
  set(sum "${kit_digest}")
  if(address MATCHES "/tool[.]json$")
    set(has 1.1)
    set(sum "${new_digest}")
  endif()
  set(files "{\"arm64_sequoia\":{\"sha256\":\"${sum}\"}}")
  set(${out} "{\"versions\":{\"stable\":\"${has}\"},\"revision\":2,\"bottle\":{\"stable\":{\"files\":${files}}}}" PARENT_SCOPE)
endfunction()
set(brew "
scfa_tool(MACOS tool RELEASE 1.0
  PROOF \"recorded games\"
  NEWEST github:one/tool
  URL macos-arm64 https://ghcr.io/v2/homebrew/core/tool/blobs/sha256:<sha256>
  URL macos-arm64-kit https://ghcr.io/v2/homebrew/core/kit/blobs/sha256:<sha256>
  FOLDER macos-arm64 tool/<release>/bin
  SHA256 macos-arm64 ${digest}
  SHA256 macos-arm64-kit ${digest})
")
scfa_read_tools("${brew}" names tool)
scfa_raise_lines(lines why "MACOS tool" 1.1)
set(wanted "MACOS tool RELEASE 1.1" "MACOS tool FOLDER macos-arm64 tool/<release>_2/bin"
  "MACOS tool SHA256 macos-arm64 ${new_digest}")
if(NOT "${lines}" STREQUAL "${wanted}")
  message(SEND_ERROR "Homebrew's archives: ${lines} ${why}")
endif()
scfa_raise_lines(lines why "MACOS tool" 1.2)
has("Homebrew is behind" "${why}" "Homebrew has 1.1 of it, and not 1.2")

foreach(BAD IN ITEMS
    "LIBRARY first RELEASE 1.0) execute_process(x"
    "LIBRARY first RELEASE 1..2"
    "LIBRARY first SHA256 any abc"
    "LIBRARY first SHA256 linux-x64 ${new_digest}"
    "LIBRARY first URL any https://evil.org/first-<release>.tar.gz"
    "LIBRARY first FOR nothing"
    "LIBRARY first NOTES a](http"
    "LIBRARY nothing RELEASE 1.0"
    "LIBRARY third RELEASE 4.0")
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DBAD=${BAD}" -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE error)
  if(status EQUAL 0 OR NOT error MATCHES "The list ")
    message(SEND_ERROR "it takes the line: ${BAD}\n${error}")
  endif()
endforeach()
