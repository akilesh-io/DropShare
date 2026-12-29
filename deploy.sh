#!/usr/bin/env bash
# Copies this folder to the server, builds the app there and restarts it.
#
#   ./deploy.sh        deploy
#   ./deploy.sh copy   only copy the code (used for the first-time setup)
set -euo pipefail

SERVER="ubuntu@141.148.209.128"
SSH_KEY="ssh/ssh-key-2026-04-14.key"
APP_DIR="/srv/dropshare"

cd "$(dirname "$0")"

run_on_server() {
  ssh -i "$SSH_KEY" "$SERVER" "$1"
}

check_server_is_ready() {
  if ! run_on_server "systemctl is-enabled --quiet dropshare"; then
    echo "Can't reach the server, or it isn't set up yet. See README.md"
    exit 1
  fi
}

# Files that are excluded here are also never deleted on the server.
copy_code() {
  echo "==> Copying code"
  rsync -az --delete \
    --exclude "/.git" \
    --exclude "/.bundle" \
    --exclude "/.env*" \
    --exclude "/.kamal" \
    --exclude "/ssh" \
    --exclude "/config/*.key" \
    --exclude "/config/credentials/*.key" \
    --exclude "/storage" \
    --exclude "/log" \
    --exclude "/tmp" \
    --exclude "/public/assets" \
    --exclude "/libtus/tmp" \
    --exclude "/libtus/build" \
    --exclude "/libtus/lib/libtus/*.so" \
    -e "ssh -i $SSH_KEY" \
    ./ "$SERVER:$APP_DIR/"
}

build_app() {
  echo "==> Building"
  run_on_server "
    set -e
    cd $APP_DIR
    export PATH=\$HOME/.local/share/mise/shims:\$PATH
    export RAILS_ENV=production
    mkdir -p log tmp storage
    bundle config set --local without development:test
    bundle install
    bin/rake -f libtus/Rakefile compile
    bin/rails assets:precompile
    bin/rails db:prepare
  "
}

restart_app() {
  echo "==> Restarting"
  run_on_server "sudo systemctl restart dropshare"
}

check_app_is_up() {
  echo "==> Checking"
  if run_on_server "curl --silent --fail --output /dev/null --retry 30 --retry-delay 1 --retry-all-errors http://127.0.0.1:2112/up"; then
    echo "Deployed: https://dropshare.akilesh.in"
  else
    echo "The app did not start. Last log lines:"
    run_on_server "sudo journalctl -u dropshare -n 40 --no-pager"
    exit 1
  fi
}

if [ "${1:-}" = "copy" ]; then
  copy_code
  exit
fi

check_server_is_ready
copy_code
build_app
restart_app
check_app_is_up
