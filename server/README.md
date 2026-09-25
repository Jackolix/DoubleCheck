# DoubleCheck server

Go server: REST API (generated from [`../api/openapi.yaml`](../api/openapi.yaml)),
background jobs, and the web console embedded from `internal/web/dist`.

```bash
go run ./cmd/doublecheck serve     # SQLite in ./data, http://localhost:8080
go test ./...
go generate ./...                  # after changing the OpenAPI file
```

- [Architecture overview](../docs/architecture/overview.md)
- [Configuration](../docs/reference/configuration.md)
- [Development](../docs/development.md)
