// Command spectator serves the standalone, read-only spectator dashboard.
package main

import (
	"context"
	"embed"
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"net/http"
	"os"
	"os/signal"
	"time"
)

// Only the public page and its assets are bundled into this binary.
//
//go:embed site/index.html site/spectator.css site/spectator.js site/chart-scale.mjs site/favicon.svg site/plant-factory.jpg
var assets embed.FS

var publicFiles = map[string]struct{ file, contentType string }{
	"/":                  {"site/index.html", "text/html; charset=utf-8"},
	"/plant-factory.jpg": {"site/plant-factory.jpg", "image/jpeg"},
	"/favicon.svg":       {"site/favicon.svg", "image/svg+xml"},
	"/spectator.css":     {"site/spectator.css", "text/css; charset=utf-8"},
	"/spectator.js":      {"site/spectator.js", "text/javascript; charset=utf-8"},
	"/chart-scale.mjs":   {"site/chart-scale.mjs", "text/javascript; charset=utf-8"},
}

func spectatorHandler(now func() time.Time, live *liveTelemetry) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("Referrer-Policy", "no-referrer")
		w.Header().Set("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
		file, static := publicFiles[r.URL.Path]
		readings := r.URL.Path == "/api/spectator"
		if !static && !readings {
			http.NotFound(w, r)
			return
		}
		if r.Method != http.MethodGet && r.Method != http.MethodHead {
			w.Header().Set("Allow", "GET, HEAD")
			http.Error(w, "Method not allowed", http.StatusMethodNotAllowed)
			return
		}
		if readings {
			w.Header().Set("Content-Type", "application/json")
			w.Header().Set("Cache-Control", "no-store")
			if r.Method == http.MethodGet {
				if live == nil {
					_ = json.NewEncoder(w).Encode(simulatedSnapshot(now()))
				} else {
					_ = json.NewEncoder(w).Encode(live.snapshot(r.Context()))
				}
			}
			return
		}
		data, err := assets.ReadFile(file.file)
		if err != nil {
			http.Error(w, "Asset unavailable", http.StatusInternalServerError)
			return
		}
		w.Header().Set("Content-Type", file.contentType)
		w.Header().Set("Content-Length", fmt.Sprint(len(data)))
		if r.Method == http.MethodGet {
			_, _ = w.Write(data)
		}
	})
}

func main() {
	port := flag.Int("port", 8082, "Local spectator preview port")
	telemetryPort := flag.Int("telemetry-port", 0, "Loopback port of the dashboard telemetry API (0 uses simulation)")
	publishURL := flag.String("publish-url", "", "HTTPS origin of the public host")
	photoArchive := flag.String("photo-archive", "", "Daily grow photo archive used by the public publisher")
	growArchive := flag.String("grow-archive", "", "Optional journal directory for public row variety counts")
	flag.Parse()
	if *port < 1024 || *port > 65535 {
		log.Fatal("port must be between 1024 and 65535")
	}
	var live *liveTelemetry
	mode := "simulated readings"
	if *telemetryPort != 0 {
		if *telemetryPort < 1024 || *telemetryPort > 65535 || *telemetryPort == *port {
			log.Fatal("telemetry port must be between 1024 and 65535 and differ from the spectator port")
		}
		live = newLiveTelemetry(*telemetryPort)
		mode = "live ESP32 readings"
	}
	if *publishURL != "" {
		if live == nil || len(os.Getenv("FARM_PUBLISH_TOKEN")) < 32 {
			log.Fatal("Publisher requires a live ESP32 source and a separate FARM_PUBLISH_TOKEN.")
		}
		ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
		defer stop()
		if err := publish(ctx, live, *publishURL, *photoArchive, *growArchive, os.Getenv("FARM_PUBLISH_TOKEN")); err != nil {
			log.Fatal(err)
		}
		return
	}
	server := &http.Server{
		Addr:              fmt.Sprintf("127.0.0.1:%d", *port),
		Handler:           spectatorHandler(time.Now, live),
		ReadHeaderTimeout: 3 * time.Second,
		ReadTimeout:       5 * time.Second,
		WriteTimeout:      5 * time.Second,
		IdleTimeout:       30 * time.Second,
	}
	log.Printf("Spectator preview (%s) at http://%s/", mode, server.Addr)
	log.Fatal(server.ListenAndServe())
}
