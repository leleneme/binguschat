[working-directory: "id"]
id-build:
    dotnet build

[working-directory: "id"]
id-run:
    dotnet run

[working-directory: "id"]
id-watch:
    dotnet watch run

[working-directory: "guild"]
guild-build:
    dotnet build

[working-directory: "guild"]
guild-run:
    dotnet run

[working-directory: "guild"]
guild-watch:
    dotnet watch run

[working-directory: "guild"]
guild-ctl *args:
    dotnet run --no-launch-profile -- ctl {{args}}

# Moves the stored guild origin to the configured one, with the guild stopped (guild/README.md).
[working-directory: "guild"]
guild-origin *args:
    dotnet run --no-launch-profile -- origin {{args}}

compose-cmd := "podman compose -f docker-compose.infra.yaml"

infra-up:
    {{compose-cmd}} up -d

infra-down:
    {{compose-cmd}} down

infra-logs *args:
    {{compose-cmd}} logs {{args}}

[working-directory: "id"]
id-test *args:
    dotnet run -p:IntegrationTests=true --no-launch-profile -- {{args}}

# Needs the postgres-guild Compose service (or GUILD_TEST_DATABASE).
[working-directory: "guild"]
guild-test *args:
    dotnet run -p:IntegrationTests=true --no-launch-profile -- {{args}}

# Client: presets are gcc-debug, gcc-release, clang-debug, clang-release, asan (ASan+UBSan), tsan.
[working-directory: "client-qt"]
client-build preset="gcc-debug":
    cmake --preset {{preset}}
    cmake --build --preset {{preset}}

[working-directory: "client-qt"]
client-test preset="gcc-debug": (client-build preset)
    ctest --preset {{preset}} --parallel

# Extra arguments reach the client, e.g. a second account: just client-run gcc-debug --data-dir /tmp/other-client
[working-directory: "client-qt"]
client-run preset="gcc-debug" *args: (client-build preset)
    ./build/{{preset}}/ui/binguschat {{args}}

[working-directory: "client-qt"]
client-preview preset="gcc-debug": (client-build preset)
    ./build/{{preset}}/ui/binguschat_style_preview

# Local HTTPS development (dev/README.md). Run dev-proxy, id-run and guild-run in separate terminals.
dev-proxy:
    caddy run --config dev/Caddyfile --adapter caddyfile

# Adds Caddy's local root CA to the system trust store (asks for sudo). Once, while dev-proxy runs.
dev-trust:
    caddy trust --config dev/Caddyfile --adapter caddyfile

# Signs in (and joins a guild) through the client core, e.g.
#   just dev-cli --issuer id.bingus.internal --login henrique --guild guild.bingus.internal
[working-directory: "client-qt"]
dev-cli *args: (client-build "gcc-debug")
    ./build/gcc-debug/core/binguschat-cli {{args}}
