# Configure the repository once, including upgrades from packages without this hook.
set -eu
manager=@MANAGER@
if [ "$manager" = apt ] && [ "$1" != configure ]; then exit 0; fi
state=/var/lib/rivulo/repo-$manager
payload=/usr/share/rivulo/repository

if [ "$manager" = apt ]; then
    source_file=/etc/apt/sources.list.d/rivulo.list
    key=/etc/apt/keyrings/rivulo.asc
    set -- /etc/apt/sources.list /etc/apt/sources.list.d/*.list /etc/apt/sources.list.d/*.sources
else
    source_file=/etc/yum.repos.d/rivulo.repo
    key=/etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo
    set -- /etc/yum.repos.d/*.repo
fi

matches() {
    [ -f "$1" ] && [ ! -L "$1" ] && [ "$(sha256sum < "$1")" = "$(sha256sum < "$2")" ]
}

# Repair only the exact default source. Never re-enable a disabled or removed source.
if [ ! -e "$key" ] && [ ! -L "$key" ] && matches "$source_file" "$payload/source"; then
    install -Dm644 "$payload/rivulo.asc" "$key"
fi
if [ -e "$state" ]; then exit 0; fi
mkdir -p /var/lib/rivulo
if [ -e "$source_file" ] || [ -L "$source_file" ]; then
    touch "$state"
    exit 0
fi
for file do
    [ -f "$file" ] || continue
    if grep -Fq '@BASE@/' "$file" || { [ "$manager" = dnf ] && grep -Eq '^[[:space:]]*\[rivulo\]' "$file"; }; then
        touch "$state"
        exit 0
    fi
done

# Never pair an unknown key with a new source.
if { [ -e "$key" ] || [ -L "$key" ]; } && ! matches "$key" "$payload/rivulo.asc"; then
    echo "Rivulo: keeping existing $key, skipping repository setup." >&2
    touch "$state"
    exit 0
fi
set -- "$source_file"
if [ ! -e "$key" ]; then
    install -Dm644 "$payload/rivulo.asc" "$key"
    set -- "$source_file" "$key"
fi
install -Dm644 "$payload/source" "$source_file"
sha256sum "$@" > "$state"
echo "Rivulo: enabled signed updates via $source_file."
