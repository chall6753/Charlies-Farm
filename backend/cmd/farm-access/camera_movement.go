package main

import (
	"context"
	"io"
	"net/http"
	"os/exec"
	"time"
)

func moveTapo(ctx context.Context, direction string) error {
	return exec.CommandContext(ctx, "powershell.exe", "-NoProfile", "-NonInteractive",
		"-ExecutionPolicy", "Bypass", "-File", "scripts/tapo-pan-tilt.ps1", "-Direction", direction).Run()
}

func cameraMovement(origin string, move func(context.Context, string) error) http.Handler {
	busy := make(chan struct{}, 1)
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodPost {
			w.Header().Set("Allow", "POST")
			http.Error(w, "Use POST.", 405)
			return
		}
		if r.Header.Get("Origin") != origin || r.Header.Get("X-Farm-Camera") != "move" {
			http.Error(w, "Open the camera in the admin dashboard.", 403)
			return
		}
		body, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 8))
		direction := string(body)
		if err != nil || (direction != "left" && direction != "right" && direction != "up" && direction != "down" && direction != "recall") {
			http.Error(w, "Unknown direction.", 400)
			return
		}
		select {
		case busy <- struct{}{}:
			defer func() { <-busy }()
		default:
			http.Error(w, "Camera is moving.", 409)
			return
		}
		ctx, cancel := context.WithTimeout(r.Context(), 9*time.Second)
		defer cancel()
		if move(ctx, direction) != nil {
			http.Error(w, "Camera did not acknowledge the move.", 503)
			return
		}
		w.WriteHeader(http.StatusNoContent)
	})
}
