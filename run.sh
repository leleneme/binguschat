#!/usr/bin/env bash

set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")" || exit 1

ID_SERVICE="dotnet run -c Release --no-launch-profile --project id/"
GUILD_SERVICE="dotnet run -c Release --no-launch-profile --project guild/"
CADDY="./caddy run --config Caddyfile.release --adapter caddyfile --envfile .env.cloudflare"

echo "Running 'just infra-up'"
just infra-up

echo "Running services:"
pnpm exec concurrently \
    --kill-others \
    --names "id,guild,caddy" \
    --prefix-colors "blue,green,yellow" \
    "$ID_SERVICE" "$GUILD_SERVICE" "$CADDY"
