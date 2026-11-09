[working-directory: "id"]
id-build:
    dotnet build

[working-directory: "id"]
id-run:
    dotnet run

[working-directory: "id"]
id-watch:
    dotnet watch run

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
