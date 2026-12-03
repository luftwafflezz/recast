#!/usr/bin/env bash
# Sets up Ubuntu 24.04's own FFmpeg (6.1, the oldest Recast supports) on any
# x86-64 Linux, for running the tests against it, the way CI does:
#
#   tools/ubuntu-ffmpeg.sh
#   PATH="$HOME/.cache/recast/ubuntu-24.04/bin:$PATH" ctest --test-dir build
#
# It downloads Ubuntu's minimal base system into a folder (by default
# ~/.cache/recast/ubuntu-24.04, or the folder given as the only argument),
# installs the ffmpeg package there with apt, and writes `ffmpeg` and `ffprobe`
# scripts to its bin/ folder that run it with bubblewrap. Nothing is installed
# on this system, and no root access is needed. Running it again brings the
# package up to date. Remove the folder to remove everything.
#
# Needs bubblewrap (bwrap), curl and user namespaces (on by default in most
# distributions). The wrapped ffmpeg sees /tmp and your home folder only, so
# files elsewhere can't be read or written through it.
set -euo pipefail

readonly base_url="https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release"
readonly base_file="ubuntu-base-24.04.5-base-amd64.tar.gz"
readonly base_sha256="e77b6f10c2590cef872b33ee9f635a0e3fd1f57fb074c0e52b5c7f56147a0c86"

dest="${1:-${XDG_CACHE_HOME:-$HOME/.cache}/recast/ubuntu-24.04}"
root="$dest/root"

for tool in bwrap curl sha256sum tar; do
    command -v "$tool" > /dev/null || { echo "Needs $tool, which was not found." >&2; exit 1; }
done
[ "$(uname -m)" = x86_64 ] || { echo "Ubuntu's base image used here is for x86-64 only." >&2; exit 1; }

# Runs a command as root inside the Ubuntu tree. "Root" exists in a user
# namespace only: files keep belonging to you.
as_root() {
    bwrap --unshare-user --uid 0 --gid 0 --bind "$root" / --proc /proc --dev /dev \
        --ro-bind /etc/resolv.conf /etc/resolv.conf --tmpfs /tmp \
        --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin --setenv DEBIAN_FRONTEND noninteractive "$@"
}

if [ ! -x "$root/usr/bin/apt-get" ]; then
    mkdir -p "$dest"
    echo "Downloading $base_file"
    curl -fL --progress-bar -o "$dest/$base_file" "$base_url/$base_file"
    echo "$base_sha256  $dest/$base_file" | sha256sum -c --quiet - \
        || { echo "The download does not match its known checksum." >&2; exit 1; }
    rm -rf "$root"
    mkdir -p "$root"
    tar xzf "$dest/$base_file" -C "$root"
    rm "$dest/$base_file"
    # apt drops to the _apt user to download, which the namespace doesn't have.
    echo 'APT::Sandbox::User "root";' > "$root/etc/apt/apt.conf.d/99recast-sandbox"
fi

echo "Installing Ubuntu's ffmpeg package (log: $dest/apt.log)"
log="$dest/apt.log"
as_root apt-get update > "$log" 2>&1 || { echo "apt-get update failed; see $log" >&2; exit 1; }
# dpkg can't change file owners to other users here, so a package's setup may
# stop part way; the --configure pass after it then finishes the job.
as_root apt-get install -y --no-install-recommends ffmpeg >> "$log" 2>&1 || true
as_root apt-get upgrade -y >> "$log" 2>&1 || true
as_root dpkg --configure -a >> "$log" 2>&1 || true
# The downloaded packages and package lists: a later run fetches the lists again.
as_root apt-get clean >> "$log" 2>&1
rm -rf "$root"/var/lib/apt/lists/*
if [ -n "$(as_root dpkg --audit)" ] || [ ! -x "$root/usr/bin/ffmpeg" ]; then
    echo "Installing ffmpeg failed; see $log" >&2
    exit 1
fi

# The folders the wrapped ffmpeg sees, bound at the same paths.
mkdir -p "$root$HOME"
mkdir -p "$dest/bin"
for tool in ffmpeg ffprobe; do
    cat > "$dest/bin/$tool" <<EOF
#!/bin/sh
# Ubuntu 24.04's $tool, from $root (made by tools/ubuntu-ffmpeg.sh).
case "\$PWD/" in /tmp/*|"\$HOME"/*) dir="\$PWD" ;; *) dir=/ ;; esac
exec bwrap --ro-bind "$root" / --proc /proc --dev /dev --bind /tmp /tmp --bind "\$HOME" "\$HOME" \\
    --die-with-parent --chdir "\$dir" /usr/bin/$tool "\$@"
EOF
    chmod +x "$dest/bin/$tool"
done

"$dest/bin/ffmpeg" -hide_banner -version | head -n 1
echo
echo "Run the tests with it:"
echo "  PATH=\"$dest/bin:\$PATH\" ctest --test-dir build"
