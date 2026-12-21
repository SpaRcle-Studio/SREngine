#!/usr/bin/env bash

# Usage: bash CI/apt.sh setup | update | install package [package...]

set -uo pipefail

UPDATE_TIMEOUT=180
INSTALL_TIMEOUT=900
ATTEMPTS=4

# The mirrors are on independent DNS domains, so an outage of one domain leaves a working mirror.
MIRRORS=(
    http://azure.archive.ubuntu.com/ubuntu/
    https://mirrors.edge.kernel.org/ubuntu/
    https://archive.ubuntu.com/ubuntu/
)
SECURITY_MIRROR=https://security.ubuntu.com/ubuntu/

write_mirrors() {
    local first=$1
    local count=${#MIRRORS[@]}
    local priority=1
    local i

    # Without priorities apt picks mirrors in random order; the separator must be a tab.
    {
        for ((i = 0; i < count; i++)); do
            printf '%s\tpriority:%s\n' "${MIRRORS[$(((first + i) % count))]}" "$priority"
            priority=$((priority + 1))
        done
        printf '%s\tpriority:%s\n' "$SECURITY_MIRROR" "$priority"
    } | sudo tee /etc/apt/apt-mirrors.txt > /dev/null

    echo "apt.sh: mirror priority starts with ${MIRRORS[$first]}"
}

setup() {
    write_mirrors 0

    sudo tee /etc/apt/apt.conf.d/80-ci-retries > /dev/null <<'EOF'
Acquire::Retries "3";
Acquire::http::Timeout "30";
Acquire::https::Timeout "30";
APT::Update::Error-Mode "any";
DPkg::Lock::Timeout "120";
EOF

    # Preinstalled Microsoft repositories sporadically return 403, which fails the whole apt-get update.
    grep -rl packages.microsoft.com /etc/apt/sources.list.d/ 2>/dev/null | xargs -r sudo rm -f
}

# Acquire timeouts do not catch a connection that trickles data, so every apt call is bounded by timeout.
update() {
    local delay=15
    local attempt

    for ((attempt = 1; attempt <= ATTEMPTS; attempt++)); do
        if sudo timeout -k 10 "$UPDATE_TIMEOUT" apt-get update; then
            return 0
        fi

        if [ "$attempt" -eq "$ATTEMPTS" ]; then
            break
        fi

        echo "::warning::apt-get update attempt $attempt failed; switching mirror priority and retrying in ${delay}s."
        write_mirrors $((attempt % ${#MIRRORS[@]}))
        sleep "$delay"
        delay=$((delay * 2))
    done

    echo "::error::apt-get update failed after $ATTEMPTS attempts."
    return 1
}

# An install killed by timeout leaves dpkg half-configured, and the next attempt fails on that state.
repair() {
    sudo dpkg --configure -a || true
    sudo timeout -k 10 "$INSTALL_TIMEOUT" apt-get install -f -y || true
}

install() {
    local delay=15
    local attempt

    for ((attempt = 1; attempt <= ATTEMPTS; attempt++)); do
        if sudo timeout -k 10 "$INSTALL_TIMEOUT" apt-get install -y "$@"; then
            return 0
        fi

        if [ "$attempt" -eq "$ATTEMPTS" ]; then
            break
        fi

        echo "::warning::apt-get install attempt $attempt failed; repairing dpkg and retrying in ${delay}s."
        sleep "$delay"
        delay=$((delay * 2))
        repair
        # Package lists may point at files already removed from the mirror.
        sudo timeout -k 10 "$UPDATE_TIMEOUT" apt-get update || true
    done

    echo "::error::apt-get install $* failed after $ATTEMPTS attempts."
    return 1
}

if [ "$#" -eq 0 ]; then
    echo "Usage: bash CI/apt.sh setup | update | install package [package...]" >&2
    exit 2
fi

command=$1
shift

case "$command" in
    setup)
        setup
        ;;
    update)
        update
        ;;
    install)
        if [ "$#" -eq 0 ]; then
            echo "apt.sh: install needs at least one package" >&2
            exit 2
        fi
        install "$@"
        ;;
    *)
        echo "apt.sh: unknown command '$command'" >&2
        exit 2
        ;;
esac
