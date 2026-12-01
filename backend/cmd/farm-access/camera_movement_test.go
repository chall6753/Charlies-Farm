package main

import (
	"context"
	"net/http/httptest"
	"strings"
	"testing"
)

func TestCameraMovementRequiresSameOriginAndFixedDirection(t *testing.T) {
	const origin = "https://admin.example"
	var moves []string
	h := cameraMovement(origin, func(_ context.Context, d string) error { moves = append(moves, d); return nil })
	for _, tc := range []struct {
		method, origin, header, body string
		want                         int
	}{
		{"GET", origin, "move", "up", 405},
		{"POST", "https://other.example", "move", "left", 403},
		{"POST", origin, "", "down", 403},
		{"POST", origin, "move", "sideways", 400},
		{"POST", origin, "move", "up", 204},
	} {
		r := httptest.NewRequest(tc.method, "/api/v1/camera/move", strings.NewReader(tc.body))
		r.Header.Set("Origin", tc.origin)
		r.Header.Set("X-Farm-Camera", tc.header)
		w := httptest.NewRecorder()
		h.ServeHTTP(w, r)
		if w.Code != tc.want {
			t.Fatalf("%+v: %d", tc, w.Code)
		}
	}
	if len(moves) != 1 || moves[0] != "up" {
		t.Fatalf("unexpected moves: %v", moves)
	}
}
