mod id
mod guild
mod client 'client-qt'

compose-cmd := "podman compose -f docker-compose.infra.yaml"

infra-up:
    {{compose-cmd}} up -d

infra-down:
    {{compose-cmd}} down

infra-logs *args:
    {{compose-cmd}} logs {{args}}

# Local HTTPS development (dev/README.md). Run dev-proxy, `just id run` and `just guild run` in separate terminals.
dev-proxy:
    ./caddy run --config dev/Caddyfile --adapter caddyfile

# Adds Caddy's local root CA to the system trust store (asks for sudo). Once, while dev-proxy runs.
dev-trust:
    ./caddy trust --config dev/Caddyfile --adapter caddyfile
