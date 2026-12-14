#!/bin/bash
#
# Write a stub automake fragment in place of doc/doc_assets.am after the asset
# fragment generator fails. The stub lists none of the manual's assets, so
# automake, configure, make, and make install proceed; it adds a dist file whose
# rule fails, so make dist refuses a tree that would ship without them.
#
# Usage: doc_assets_stub.sh OUTPUT STATUS
#   OUTPUT  fragment path to write, eg doc/doc_assets.am
#   STATUS  nonzero exit status the generator returned

prog=${0##*/}
generator=doc_assets_fragment.pl

# Print one diagnostic line: program, severity, then subject and state.
pr_msg() {
    printf '%s: %s: %s\n' "$prog" "$1" "$2" >&2
    return $?
}

pr_err() {
    pr_msg err "$1"
    return $?
}

pr_warn() {
    pr_msg warn "$1"
    return $?
}

usage() {
    printf 'usage: %s OUTPUT STATUS\n' "$prog" >&2
    return $?
}

# Print the stub fragment naming the generator's exit status.
print_stub() {
    local status=$1
    printf '# Stub written by %s because %s exited %s.\n' "$prog" "$generator" "$status"
    printf '# It lists none of the files doc/xnec2c.html references, so build and\n'
    printf '# install proceed without them while make dist refuses the tree. Rerun\n'
    printf '# ./autogen.sh once the generator succeeds to restore the full fragment.\n'
    printf 'EXTRA_DIST += doc/doc_assets.stub\n'
    printf 'doc/doc_assets.stub:\n'
    printf '\t@echo "xnec2c: err: doc/doc_assets.am: stub fragment, dist refused (%s exit %s; rerun ./autogen.sh)" >&2; exit 1\n' "$generator" "$status"
    return $?
}

main() {
    if [ $# -ne 2 ]; then
        usage
        return 2
    fi
    local output=$1 status=$2 ret
    case $status in
        '' | 0 | *[!0-9]*)
            pr_err "$status: not a nonzero exit status"
            usage
            return 2
            ;;
    esac

    # Replace the fragment whole, so a generator crash mid-write leaves no
    # partial file behind.
    if print_stub "$status" > "$output.tmp" && mv -f "$output.tmp" "$output"; then
        pr_warn "$output: stub written ($generator exit $status); build and install proceed without the manual's assets, make dist refuses"
        ret=0
    else
        rm -f "$output.tmp"
        pr_err "$output: stub write failed"
        ret=1
    fi
    return $ret
}

main "$@"
exit $?
