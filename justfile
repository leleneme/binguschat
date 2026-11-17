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
