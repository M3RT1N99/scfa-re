# The recorded games: what `test replays` and `profile` play with headless, and how each is compared.

# Engine addition: https://github.com/Draiget/scfa-re/issues/610

# Sets <out> to the folder of Forged Alliance that the game would start with.
function(scfa_find_forged_alliance out)
  if(IS_DIRECTORY "$ENV{SCFA_FA_PATH}/gamedata")
    set(${out} "$ENV{SCFA_FA_PATH}" PARENT_SCOPE) # the launcher would also ask for FAF's data
    return()
  endif()
  execute_process(COMMAND ${SCFA_LAUNCHER} --show WORKING_DIRECTORY "${SCFA_ROOT}"
    RESULT_VARIABLE status OUTPUT_VARIABLE found ERROR_VARIABLE missing)
  if(status EQUAL 0 AND found MATCHES "Forged Alliance: *([^\n]+)")
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
  elseif(SCFA_DRY_RUN)
    set(${out} "<Forged Alliance>" PARENT_SCOPE)
  else()
    message("${missing}")
    scfa_exit(1)
  endif()
endfunction()

include("${SCFA_ROOT}/cmake/ScfaTools.cmake")
include("${SCFA_ROOT}/cmake/launch/stretch.cmake")

# Stops when there is no python3 of the row: since 3.14 it unpacks FAF's replays, which are packed with zstd, by itself.
function(_scfa_replays_python)
  scfa_program(python3 python)
  scfa_install_command(python install)
  scfa_python_lacks(wrong "${python}" "${install}")
  if(wrong)
    message("The recorded games need ${wrong}")
    scfa_exit(1)
  endif()
endfunction()

# Sets <out> to why no recorded game can be played on this computer, or to "".
function(scfa_replays_lack out)
  set(${out} "" PARENT_SCOPE)
  if(SCFA_DRY_RUN OR IS_DIRECTORY "$ENV{SCFA_FA_PATH}/gamedata")
    return()
  endif()
  execute_process(COMMAND ${SCFA_LAUNCHER} --show WORKING_DIRECTORY "${SCFA_ROOT}"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE why)
  if(NOT status EQUAL 0)
    if(NOT why MATCHES "[^ \n]") # it did not even start: then only the status says why
      set(why "the launcher ended with ${status}")
    endif()
    string(REGEX REPLACE "^[ \n]*([^\n]*[^\n.])[.]?(\n.*)?$" "\\1" why "${why}") # its first line
    if(why MATCHES "Forged Alliance")
      string(APPEND why ", SCFA_FA_PATH can name its folder")
    endif()
    set(${out} "${why}" PARENT_SCOPE)
  endif()
endfunction()

# Stops when something is missing that a run needs beside the game. Sets <forged_alliance> to the folder of Forged Alliance
# and <version> to the game version of the replays, the one that the pull request check plays. To call before a build.
function(scfa_replays_need forged_alliance_out version_out)
  if(NOT SCFA_DRY_RUN)
    _scfa_replays_python()
  endif()
  scfa_find_forged_alliance(forged_alliance)
  scfa_tool_of(version ALL faf-game RELEASE)
  set(${forged_alliance_out} "${forged_alliance}" PARENT_SCOPE)
  set(${version_out} "${version}" PARENT_SCOPE)
endfunction()

# Plays the replays of <set>, or only <ids> of the extended set, <slots> at a time, with the program <headless> and the
# more options <options> for it, and compares each beat. Ends the command when one differs or was not compared; <again>
# is what somebody types for only those. With two more arguments, <first> and <last> of scfa_read_stretch, only these
# beats are looked at. Such a run has results of its own, and the last ones of whole games stay beside them. So has each
# <kind>, the build that plays.
function(scfa_play_replays kind set ids slots headless options forged_alliance version again_command)
  # ---- What to play ----
  set(tools tools/parity-data)
  set(work tmp/replays)
  set(stretch ${ARGN})
  set(points "${work}/points")
  if(stretch)
    set(results "${work}/${kind}/stretch")
    set(old "${points}")
  else()
    set(results "${work}/${kind}/results")
    set(old "${work}/${kind}/report")
  endif()
  scfa_lock("${work}")
  scfa_remove("${work}/plan" "${results}" "${old}")
  scfa_run("" cmake -E make_directory "${work}/plan" "${work}/downloads")
  # plan.py spreads the replays over GitHub's machines (its --jobs) and minutes. Here this machine plays them all.
  set(machines 1)
  set(plan python3 ${tools}/plan.py --corpus "${tools}/corpus/${version}.tsv.gz" --index "${work}/plan" --set "${set}"
    --slots ${slots} --jobs ${machines} --budget-minutes 1000000 --out "${work}/plan/plan.json")
  if(NOT "${ids}" STREQUAL "") # `if(ids)` takes the id 0 for none
    # plan.py takes them as an earlier plan.
    string(REGEX REPLACE "([0-9]+)" "{\"id\": \\1}" json "${ids}")
    string(REPLACE ";" ", " json "${json}")
    if(NOT SCFA_DRY_RUN)
      file(WRITE "${SCFA_ROOT}/${work}/plan/ids.json" "{\"shards\": [{\"replays\": [${json}]}]}\n")
    endif()
    list(APPEND plan --replays-of "${work}/plan/ids.json")
  endif()
  scfa_run_logged("" replays-plan ${plan})
  if(NOT "${ids}" STREQUAL "" AND NOT SCFA_DRY_RUN)
    file(READ "${SCFA_ROOT}/${work}/plan/plan.json" json)
    foreach(id IN LISTS ids)
      if(NOT json MATCHES "\"id\": ${id},")
        scfa_refuse("${again_command}" "There is no replay ${id} in the extended set of game version ${version}.")
      endif()
    endforeach()
  endif()

  # ---- The game's files ----
  set(pack "${work}/game-${version}")
  # Your game's part comes first: prewarm.py makes an empty fa where there is none. The next run takes it again when
  # the game has the same files, which a list beside it tells.
  set(retail "${forged_alliance}")
  if(NOT SCFA_DRY_RUN) # it would read gigabytes for each game, and takes the part that is there as the right one
    scfa_glob_pattern(pattern "${forged_alliance}")
    file(GLOB files "${pattern}/gamedata/*.scd" "${pattern}/maps/X1CA_*/*_strings.lua")
    foreach(file IN LISTS files)
      file(SHA256 "${file}" digest) # a file can keep its size and its second, and the games would be played on others
      string(APPEND retail "\n${file} ${digest}")
    endforeach()
  endif()
  set(packed "")
  if(EXISTS "${SCFA_ROOT}/${pack}/fa" AND EXISTS "${SCFA_ROOT}/${pack}-fa.txt")
    if(SCFA_DRY_RUN)
      set(packed "${retail}")
    else()
      file(READ "${SCFA_ROOT}/${pack}-fa.txt" packed)
    endif()
  endif()
  if(NOT packed STREQUAL retail)
    # Moved when it is whole, so that a run that was stopped leaves no half of it.
    scfa_remove("${work}/unfinished" "${pack}/fa")
    scfa_run_logged("" replays-your-game python3 ${tools}/make_pack.py retail --fa "${forged_alliance}"
      --out "${work}/unfinished")
    scfa_run("" cmake -E make_directory "${pack}")
    scfa_rename("${work}/unfinished/fa" "${pack}/fa")
    if(NOT SCFA_DRY_RUN)
      file(WRITE "${SCFA_ROOT}/${pack}-fa.txt" "${retail}")
    endif()
  endif()
  scfa_run_logged("" replays-downloads python3 ${tools}/prewarm.py game --game-version ${version} --out "${pack}")

  # ---- Playing ----
  # It downloads what the caches lack into the folder `work`; those of the last run are the caches.
  set(downloads "${work}/downloads")
  set(play python3 ${tools}/shard.py --plan "${work}/plan/plan.json" --shard 0
    --headless "${headless}" --pack "${pack}" --replays "${downloads}/dl" --maps "${downloads}/maps"
    --m28 "${downloads}/m28" --work "${downloads}" --out "${results}" --minutes 1000000 --slots ${slots}
    --game-version ${version} "--engine-args=${options}")
  if(stretch)
    list(GET stretch 0 first)
    list(GET stretch 1 last)
    list(APPEND play --stretch "${first}:${last}" --points "${points}")
    scfa_run_logged("" replays-points ${play} --name-points)
    scfa_fetch_points(written largest "${points}" "${first}")
    list(APPEND play --points-fetched ${written} --points-largest ${largest} --points-share ${SCFA_POINTS_SHARE})
  endif()
  scfa_run_logged("" replays ${play})
  if(stretch)
    scfa_store_points("${points}")
    scfa_remove("${points}")
    scfa_end_stretch("${kind}" "${results}/stretch.jsonl" "${first}" "${last}" "${again_command}")
    return()
  endif()
  set(report python3 ${tools}/report.py --plan "${work}/plan/plan.json" --results "${results}"
    --expected "${tools}/expected/${version}.json" --out "${work}/${kind}/report" --title "Recorded games, ${kind}")
  scfa_try(status ${report})
  if(SCFA_DRY_RUN)
    return()
  endif()

  # It fails for a game that differs, not for one that was never compared. That one proves nothing, whatever the reason.
  set(again "")
  set(count 0)
  if(EXISTS "${SCFA_ROOT}/${work}/${kind}/report/report.json")
    file(READ "${SCFA_ROOT}/${work}/${kind}/report/report.json" json)
    string(JSON count LENGTH "${json}" replays)
  endif()
  if(count EQUAL 0)
    message("Failed: no replay was played.")
    scfa_exit(1)
  endif()
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON id GET "${json}" replays ${index} id)
    string(JSON verdict GET "${json}" replays ${index} verdict)
    if(NOT verdict MATCHES "^(pass|expected-.*)$")
      string(APPEND again " ${id}")
    endif()
  endforeach()
  if(again)
    message("Failed: of ${count} replays, these differ or were not compared:${again}
The reason of each is in ${work}/${kind}/report/report.md, and its log, if it was played, in ${results}/logs.
Only these again: ${SCFA_COMMAND} ${again_command}${again}")
    scfa_exit(1)
  elseif(NOT status EQUAL 0)
    scfa_failed("${status}" "" ${report})
  endif()
endfunction()
