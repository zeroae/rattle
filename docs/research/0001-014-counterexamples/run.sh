#!/bin/sh
# Checks this folder against a checkout of antt-aarch64, from nothing (--no-cache). It takes seconds.
#
#   ./run.sh CHECKOUT            BlockerA and BlockerB are accepted: the model has both runs.
#   ./run.sh --control CHECKOUT  The control for Blocker B. It applies 0001-018-sync-views.patch to
#                                a copy of CHECKOUT, which has to be d65f820, and there thread 1
#                                can't load the old value. On CHECKOUT itself the file is rejected.
#   ./run.sh --helpers CHECKOUT  H-1, H-2 and H-3 are proved, but another project can't name them.
#
# ANTT names the checker, if it isn't `antt`. CHECKOUT is only read.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
antt=${ANTT:-antt}
mode=runs
case "${1:-}" in
--control | --helpers)
    mode=${1#--}
    shift
    ;;
esac
if [ $# -ne 1 ] || [ ! -d "$1/aarch64-user" ]; then
    echo "usage: $0 [--control | --helpers] CHECKOUT" >&2
    exit 2
fi
checkout=$(cd "$1" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# project NAME MODEL FILE…: a project in $work/NAME that mounts the packages of MODEL.
project() {
    name=$1
    model=$2
    shift 2
    mkdir -p "$work/$name/src"
    cp "$@" "$work/$name/src/"
    cat >"$work/$name/antt-project.json" <<EOF
{
  "name": "Counterexamples",
  "src": "src",
  "mounts": {
    "AArch64": "$model/aarch64",
    "AArch64User": "$model/aarch64-user",
    "std": ".antt/lib",
    "native": ".antt/lib/native"
  },
  "native-extensions": ["nat"]
}
EOF
}

# rejected NAME: checks project NAME, which has to fail, and leaves the output in $work/log.
rejected() {
    if "$antt" check --no-cache "$work/$1/src" >"$work/log" 2>&1; then
        echo "$1 was accepted, and should have been rejected" >&2
        exit 1
    fi
}

# `antt` makes links inside a package that it checks, so it gets a copy.
mkdir "$work/model"
cp -R "$checkout/aarch64" "$checkout/aarch64-user" "$work/model/"

case $mode in
runs)
    project runs "$work/model" "$here"/src/*.antt
    "$antt" check --no-cache "$work/runs/src"
    ;;
control)
    mkdir "$work/patched"
    cp -R "$checkout/aarch64" "$checkout/aarch64-user" "$checkout/aarch64-demo" "$work/patched/"
    (cd "$work/patched" && patch -s -p1 <"$here/../0001-018-sync-views.patch")
    for model in patched model; do
        project "$model-control" "$work/$model" \
            "$here/src/Setup.antt" "$here/src/ProgramB.antt" "$here"/control/*.antt
    done
    echo "== with the patch: accepted"
    "$antt" check --no-cache "$work/patched-control/src"
    echo "== without it: rejected at onlyNew, as the old value can be loaded"
    rejected model-control
    grep 'TypeMismatch: in `onlyNew`.*mayReadAt 0' "$work/log"
    ;;
helpers)
    project helpers "$work/model" "$here"/helpers/*.antt
    rejected helpers
    for file in H1 H2 H3; do
        grep "$file.antt:.*Scope" "$work/log"
    done
    ;;
esac
