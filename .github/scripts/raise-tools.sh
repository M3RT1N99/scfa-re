#!/usr/bin/env bash
# Opens or refreshes the pull request of .github/workflows/tool-updates.yml for the rows of KIND: enters RAISES, a list by
# cmake/ScfaToolUpdates.cmake, into the files of this checkout, and pushes them as the one commit of BRANCH.
# https://github.com/Draiget/scfa-re/blob/master/docs/development/TOOLCHAINS.md#changing-a-version
set -euo pipefail
: "${RAISES?}" "${ANSWERS:?}" "${KIND:?}" "${BRANCH:?}" "${TITLE:?}" "${GITHUB_REPOSITORY:?}" "${GH_TOKEN:?}"

folder=$(mktemp -d)
printf '%s\n' "$RAISES" | grep -v '^$' > "$folder/raises.txt" || true
# Anybody's fork can have a branch of this name, and its pull request is not this job's to edit or close.
pull=$(gh pr list --head "$BRANCH" --state open --json number,isCrossRepository --limit 100 \
  --jq 'map(select(.isCrossRepository | not))[0].number // empty')
# A source that gave no answer has no line in RAISES, which reads as "nothing new": its row would leave the pull request, and
# the last one would close it.
if [[ -n "$pull" && "$ANSWERS" != success ]]; then
  echo "::warning::Not every source answered, so #$pull stays as it is"
  exit 0
fi
if [[ -n "$pull" ]]; then
  gh pr view "$pull" --json body --jq .body > "$folder/former.md"
fi
cmake "-DRAISES=$folder/raises.txt" "-DKIND=$KIND" "-DBODY=$folder/body.md" "-DFORMER=$folder/former.md" \
  -P cmake/ScfaToolRaise.cmake

if [[ ! -s "$folder/body.md" ]]; then
  echo "Nothing of this kind is behind"
  if [[ -n "$pull" ]]; then
    gh pr close "$pull" --comment "Every row of this kind has its newest release now." --delete-branch
  fi
  exit 0
fi

# The token reaches git for these two calls alone.
git config user.name "github-actions[bot]"
git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
remote="https://github.com/$GITHUB_REPOSITORY.git"
git add --update
git commit --quiet --message "$TITLE" --message "https://github.com/Draiget/scfa-re/issues/1090" --message "Player-Note: none"
if git fetch --quiet --depth 1 "$remote" "refs/heads/$BRANCH" 2> /dev/null &&
  git diff --quiet FETCH_HEAD HEAD -- cmake/settings/tools.cmake; then
  echo "$BRANCH has these rows already" # a push would throw away the approval and the checks
else
  git -c credential.helper='!gh auth git-credential' push --quiet --force "$remote" "HEAD:refs/heads/$BRANCH"
fi

if [[ -n "$pull" ]]; then
  gh pr edit "$pull" --title "$TITLE" --body-file "$folder/body.md"
elif ! gh pr create --head "$BRANCH" --title "$TITLE" --body-file "$folder/body.md"; then
  echo "::warning::This repository does not let a workflow open a pull request. The issue has the command to run by hand"
fi
