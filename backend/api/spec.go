// Package api publishes the versioned contract used to generate dashboard types.
// The JSON is embedded so deployed local binaries cannot accidentally serve a
// different contract from the implementation they were built with.
package api

import _ "embed"

//go:embed openapi.json
var OpenAPI []byte
