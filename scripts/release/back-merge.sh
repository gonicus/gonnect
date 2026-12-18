#!/usr/bin/env bash

# Merges a stable release back into main without taking over its content.
#
# The merge uses the strategy "ours": main keeps its tree, but the history of the
# release, and with it the release tags, becomes part of main. This is all the
# back-merge is needed for:
#   - semantic-release finds the last version through the tags reachable from a
#     branch, and the next freeze branches off main.
#   - "release" must stay an ancestor of main, so that it can be fast-forwarded
#     to "freeze/beta" at the next stable release.
# The only content taken from the tag is the release metadata.
#
# Everything else main needs reaches it through pull requests and backport labels.
# The report lists the commits that exist only on the release side, so that
# nothing gets lost unnoticed.

set -euo pipefail

# Release metadata taken from the tag: the assets in .releaserc.yaml without
# CMakeLists.txt, which keeps the version of main.
METADATA_FILES=(
    CHANGELOG.md
    docs/antora.yml
    publiccode.yml
    resources/flatpak/de.gonicus.gonnect.releases.xml
)

# Subject suffixes: the pull request number added by a squash merge and the
# target branch added by the backport workflow (.github/workflows/backport.yml).
RE_PR_NUMBER='^(.*) \(#[0-9]+\)$'
RE_BACKPORT_TARGET='^(.*) \[[^]]+\]$'
RE_CHERRY_PICK='cherry picked from commit ([0-9a-f]{40})'
RE_REVERT='This reverts commit ([0-9a-f]{40})'

# show_error prints an error message and exits the script.
# Arguments:
# 1 - the exit code
# 2 - the error message
function show_error {
    echo >&2 "$2"
    exit "$1"
}

# help shows the usage information.
function help {
    cat <<HELP
Usage: back-merge.sh <tag> [options]

Merges the stable release <tag> (vX.Y.Z) into main with the strategy "ours" and
takes over only the release metadata. Prints a report of the commits that exist
only on the release side.

Without --push, the merge commit is created in a temporary worktree and only its
hash is printed. Nothing is pushed and no branch is created.

Options:
    --base <ref>      Branch to merge into (default: origin/main)
    --report <file>   Also write the report to <file>
    --push            Push the branch chore/back-merge-release-X.Y.Z and open a
                      pull request (needs gh, otherwise only the branch is pushed)
    --no-fetch        Do not fetch from origin first
    -h, --help        Show this help
HELP
}

# Parsing command line
TAG=
BASE=origin/main
REPORT_FILE=
PUSH=NO
FETCH=YES

while [[ "$#" -gt 0 ]]; do
    case $1 in
        -h|--help)
            help
            exit 0
            ;;
        --base)
            [[ "$#" -ge 2 ]] || show_error 1 "--base needs a value"
            BASE=$2
            shift 2
            ;;
        --report)
            [[ "$#" -ge 2 ]] || show_error 1 "--report needs a value"
            REPORT_FILE=$2
            shift 2
            ;;
        --push)
            PUSH=YES
            shift
            ;;
        --no-fetch)
            FETCH=NO
            shift
            ;;
        -*)
            echo >&2 "Unknown option \"$1\""
            help >&2
            exit 1
            ;;
        *)
            if [ -n "$TAG" ]; then
                echo >&2 "Unknown parameter \"$1\""
                help >&2
                exit 1
            fi
            TAG=$1
            shift
            ;;
    esac
done

if [ -z "$TAG" ]; then
    echo >&2 "A tag must be set"
    help >&2
    exit 1
fi

if [[ ! "$TAG" =~ ^v([0-9]+\.[0-9]+\.[0-9]+)$ ]]; then
    show_error 1 "\"$TAG\" is not a stable release tag (vX.Y.Z). Pre-releases are not merged back."
fi
VERSION=${BASH_REMATCH[1]}
BRANCH="chore/back-merge-release-$VERSION"
TITLE="chore: back merge release $VERSION"

if [[ "$PUSH" == YES ]]; then
    [[ "$BASE" == origin/* ]] || show_error 1 "--push needs --base origin/<branch>"
    PR_BASE=${BASE#origin/}
fi

###########
# Functions

# is_metadata succeeds if the given path is one of the METADATA_FILES.
# Arguments:
# 1 - the path
function is_metadata {
    local file
    for file in "${METADATA_FILES[@]}"; do
        [[ "$1" == "$file" ]] && return 0
    done
    return 1
}

# normalize_subject sets NORMALIZED to the subject without the pull request
# number and the backport target.
# Arguments:
# 1 - the subject
function normalize_subject {
    NORMALIZED=$1
    if [[ "$NORMALIZED" =~ $RE_PR_NUMBER ]]; then
        NORMALIZED=${BASH_REMATCH[1]}
    fi
    if [[ "$NORMALIZED" =~ $RE_BACKPORT_TARGET ]]; then
        NORMALIZED=${BASH_REMATCH[1]}
    fi
}

# is_backport succeeds if the subject carries the target branch added by the
# backport workflow.
# Arguments:
# 1 - the subject
function is_backport {
    local subject=$1
    if [[ "$subject" =~ $RE_PR_NUMBER ]]; then
        subject=${BASH_REMATCH[1]}
    fi
    [[ "$subject" =~ $RE_BACKPORT_TARGET ]]
}

# markdown_cell escapes text for a Markdown table cell.
# Arguments:
# 1 - the text
function markdown_cell {
    printf '%s' "${1//|/\\|}"
}

# create_report writes the report about the commits that exist only on the
# release side.
# Arguments:
# 1 - the commit of main
# 2 - the commit of the release tag
function create_report {
    local base=$1
    local tag=$2
    local sha subject body source line file files more
    local -a candidates changed open=()
    local -A is_candidate=() reverted=() main_subjects=() main_normalized=()
    local count_release=0 count_reverted=0 count_picked=0 count_subject=0 count_metadata=0

    # Commits on the release side whose change is not on main (patch ID differs)
    mapfile -t candidates < <(git cherry "$base" "$tag" | sed -n 's/^+ //p')

    while IFS= read -r subject; do
        [ -n "$subject" ] || continue
        main_subjects["$subject"]=1
        normalize_subject "$subject"
        [ -n "$NORMALIZED" ] && main_normalized["$NORMALIZED"]=1
    done < <(git log --no-merges --format=%s "$base")

    for sha in "${candidates[@]}"; do
        is_candidate["$sha"]=1
    done

    # A commit and its revert, both only on the release side, cancel each other out.
    for sha in "${candidates[@]}"; do
        body=$(git log -1 --format=%B "$sha")
        if [[ "$body" =~ $RE_REVERT ]] && [ -n "${is_candidate[${BASH_REMATCH[1]}]:-}" ]; then
            reverted["$sha"]=1
            reverted["${BASH_REMATCH[1]}"]=1
        fi
    done

    for sha in "${candidates[@]}"; do
        subject=$(git log -1 --format=%s "$sha")
        body=$(git log -1 --format=%B "$sha")

        if [[ "$subject" == "chore(release):"* ]]; then
            count_release=$((count_release + 1))
            continue
        fi

        if [ -n "${reverted[$sha]:-}" ]; then
            count_reverted=$((count_reverted + 1))
            continue
        fi

        # Cherry-picked from main, but with a changed diff
        source=
        while IFS= read -r line; do
            if [[ "$line" =~ $RE_CHERRY_PICK ]] && git merge-base --is-ancestor "${BASH_REMATCH[1]}" "$base" 2>/dev/null; then
                source=${BASH_REMATCH[1]}
                break
            fi
        done <<< "$body"
        if [ -n "$source" ]; then
            count_picked=$((count_picked + 1))
            continue
        fi

        if [ -n "${main_subjects[$subject]:-}" ]; then
            count_subject=$((count_subject + 1))
            continue
        fi
        if is_backport "$subject"; then
            normalize_subject "$subject"
            if [ -n "${main_normalized[$NORMALIZED]:-}" ]; then
                count_subject=$((count_subject + 1))
                continue
            fi
        fi

        mapfile -t changed < <(git diff-tree --no-commit-id --name-only -r "$sha")
        more=NO
        for file in "${changed[@]}"; do
            is_metadata "$file" || more=YES
        done
        if [[ "$more" == NO ]]; then
            count_metadata=$((count_metadata + 1))
            continue
        fi

        files=
        for file in "${changed[@]:0:5}"; do
            files+="${files:+, }\`$(markdown_cell "$file")\`"
        done
        if [[ "${#changed[@]}" -gt 5 ]]; then
            files+=", … (+$(( ${#changed[@]} - 5 )))"
        fi
        open+=("| \`${sha:0:8}\` | $(markdown_cell "$subject") | $files |")
    done

    echo "## Back-merge of \`$TAG\`"
    echo
    echo "Merges the history of \`$TAG\` into \`${BASE#origin/}\` with the strategy \"ours\". \`${BASE#origin/}\` keeps its content, only the release metadata is taken from the tag:"
    echo
    for file in "${METADATA_FILES[@]}"; do
        echo "- \`$file\`"
    done
    echo
    echo "**Merge with \"Create a merge commit\".** Squash or rebase drops the release history, and semantic-release no longer finds the release tags."
    echo
    echo "### Commits only on the release side"
    echo
    if [[ "${#open[@]}" -eq 0 ]]; then
        echo "None."
    else
        echo "Their changes are not on \`${BASE#origin/}\`. For each one, either \`${BASE#origin/}\` does not need it, or bring it over with the label \`backport main\` on its pull request or with \`git cherry-pick -x\`. This also works after this merge."
        echo
        echo "| Commit | Subject | Files |"
        echo "|---|---|---|"
        printf '%s\n' "${open[@]}"
    fi
    echo
    echo "Skipped commits: release $count_release, cherry-picked from main with a changed diff $count_picked, same subject on main $count_subject, only release metadata $count_metadata, reverted or reverting $count_reverted."
}

##############
# Main program

command -v git >/dev/null 2>&1 || show_error 2 "git command is missing!"

if [[ "$FETCH" == YES ]]; then
    git fetch --quiet --tags origin
fi

TAG_COMMIT=$(git rev-parse --verify --quiet "$TAG^{commit}") || show_error 1 "Tag \"$TAG\" not found"
BASE_COMMIT=$(git rev-parse --verify --quiet "$BASE^{commit}") || show_error 1 "\"$BASE\" not found"

if git merge-base --is-ancestor "$TAG_COMMIT" "$BASE_COMMIT"; then
    echo >&2 "$TAG is already part of $BASE, nothing to do."
    exit 0
fi

if [[ "$PUSH" == YES ]] && git ls-remote --exit-code --heads origin "$BRANCH" >/dev/null; then
    show_error 1 "Branch $BRANCH already exists on origin."
fi

TMP_DIR=$(mktemp -d)
WORKTREE="$TMP_DIR/worktree"
REPORT="$TMP_DIR/report.md"

function cleanup {
    git worktree remove --force "$WORKTREE" >/dev/null 2>&1 || true
    rm -rf "$TMP_DIR"
}
trap cleanup EXIT

echo >&2 "Merging $TAG into $BASE with the strategy \"ours\""
git worktree add --quiet --detach "$WORKTREE" "$BASE_COMMIT"
git -C "$WORKTREE" merge --quiet --no-ff --no-commit -s ours "$TAG_COMMIT"
# Older releases may lack some of the files (publiccode.yml exists since 2.5.0).
TAKE_FILES=()
for file in "${METADATA_FILES[@]}"; do
    if git cat-file -e "$TAG_COMMIT:$file" 2>/dev/null; then
        TAKE_FILES+=("$file")
    fi
done
git -C "$WORKTREE" checkout "$TAG_COMMIT" -- "${TAKE_FILES[@]}"
git -C "$WORKTREE" commit --quiet -m "$TITLE" \
    -m "Merges the history of $TAG with the strategy \"ours\" and takes over only the release metadata (scripts/release/back-merge.sh)."
MERGE_COMMIT=$(git -C "$WORKTREE" rev-parse HEAD)

# The merge must change nothing but the release metadata.
while IFS= read -r file; do
    is_metadata "$file" || show_error 3 "Unexpected change in $file, aborting."
done < <(git diff --name-only "$BASE_COMMIT" "$MERGE_COMMIT")
[[ "$(git rev-parse "$MERGE_COMMIT^2")" == "$TAG_COMMIT" ]] || show_error 3 "The merge commit does not have $TAG as second parent, aborting."

create_report "$BASE_COMMIT" "$TAG_COMMIT" > "$REPORT"
cat "$REPORT"
if [ -n "$REPORT_FILE" ]; then
    cp "$REPORT" "$REPORT_FILE"
fi

echo >&2
echo >&2 "Merge commit: $MERGE_COMMIT"

if [[ "$PUSH" == YES ]]; then
    git -C "$WORKTREE" push --quiet origin "HEAD:refs/heads/$BRANCH"
    echo >&2 "Pushed $BRANCH"
    if command -v gh >/dev/null 2>&1; then
        gh pr create --base "$PR_BASE" --head "$BRANCH" --title "$TITLE" --body-file "$REPORT"
        gh pr merge "$BRANCH" --auto --merge \
            || echo >&2 "Could not enable auto-merge. Merge the pull request with \"Create a merge commit\"."
    else
        echo >&2 "gh is missing. Open a pull request for $BRANCH against $PR_BASE and merge it with \"Create a merge commit\"."
    fi
fi
