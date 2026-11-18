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
    ctest --preset {{preset}}

[working-directory: "client-qt"]
client-run preset="gcc-debug": (client-build preset)
    ./build/{{preset}}/ui/binguschat

[working-directory: "client-qt"]
client-preview preset="gcc-debug": (client-build preset)
    ./build/{{preset}}/ui/binguschat_style_preview
