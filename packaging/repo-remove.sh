# Keep administrator-provided or edited files. Debian keeps configuration until purge.
set -eu
case "@MANAGER@:$1" in
    apt:purge|dnf:0) ;;
    *) exit 0 ;;
esac
state=/var/lib/rivulo/repo-@MANAGER@
if [ -s "$state" ] && sha256sum --check --status "$state" 2>/dev/null; then
    while read -r hash file; do
        case "$file" in
            /etc/apt/sources.list.d/rivulo.list|/etc/apt/keyrings/rivulo.asc|\
            /etc/yum.repos.d/rivulo.repo|/etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo)
                if [ ! -L "$file" ]; then rm -f "$file"; fi ;;
        esac
    done < "$state"
fi
rm -f "$state"
rmdir /var/lib/rivulo 2>/dev/null || :
