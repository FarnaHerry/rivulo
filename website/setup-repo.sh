#!/usr/bin/env bash
set -euo pipefail
base='@BASE@'
fingerprint='@KEY@'

main() {
    case "${1:-}" in
        --help) echo "Usage: sudo bash setup-repo.sh [--repo-only|--uninstall]"; return ;;
        ''|--repo-only|--uninstall) ;;
        *) echo "Unknown option" >&2; exit 2 ;;
    esac
    if (( EUID != 0 )); then echo "Run with sudo." >&2; exit 1; fi
    if [[ ${1:-} == --uninstall ]]; then
        rm -f /etc/apt/sources.list.d/rivulo.list /etc/apt/keyrings/rivulo.asc \
              /etc/yum.repos.d/rivulo.repo /etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo
        echo "Removed Rivulo repository files. Installed packages and the RPM keyring are unchanged."
        return
    fi
    [[ $(uname -m) == x86_64 ]] || { echo "Only x86_64 is supported." >&2; exit 1; }
    if [[ -e /etc/debian_version ]] && command -v apt-get >/dev/null; then
        manager=apt
    elif command -v dnf >/dev/null; then
        manager=dnf
    else
        echo "Requires Debian/Ubuntu with APT or a DNF distribution." >&2; exit 1
    fi
    command -v gpg >/dev/null || { echo "Install GnuPG first." >&2; exit 1; }
    tmp=$(mktemp -d)
    trap 'rm -f "$tmp/key.asc" "$tmp/rivulo.list" "$tmp/rivulo.repo"; rmdir "$tmp"' EXIT
    curl --proto '=https' -fsSL --retry 3 "$base/rivulo.asc" -o "$tmp/key.asc"
    actual=$(gpg --batch --show-keys --with-colons "$tmp/key.asc" |
        awk -F: '$1=="pub"{key=1} $1=="fpr" && key {print $10; key=0}')
    [[ "$actual" == "$fingerprint" ]] || { echo "Rivulo signing key mismatch." >&2; exit 1; }
    echo "Rivulo signing key: $actual"
    if [[ $manager == apt ]]; then
        install -Dm644 "$tmp/key.asc" /etc/apt/keyrings/rivulo.asc
        echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/rivulo.asc] $base/apt stable main" > "$tmp/rivulo.list"
        install -Dm644 "$tmp/rivulo.list" /etc/apt/sources.list.d/rivulo.list
        if [[ ${1:-} != --repo-only ]]; then
            apt-get update
            apt-get install -y rivulo
        fi
    else
        cat > "$tmp/rivulo.repo" <<'REPO'
@RPM_CONFIG@
REPO
        install -Dm644 "$tmp/key.asc" /etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo
        rpm --import /etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo
        install -Dm644 "$tmp/rivulo.repo" /etc/yum.repos.d/rivulo.repo
        if [[ ${1:-} != --repo-only ]]; then dnf -y --refresh install rivulo; fi
    fi
}
main "$@"
