// Package api contains the types and server interfaces generated from
// api/openapi.yaml. Run `go generate ./...` after changing the spec.
package api

//go:generate go tool oapi-codegen -config oapi-codegen.yaml ../../../api/openapi.yaml
