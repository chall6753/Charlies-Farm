// Command simulator serves a loopback dashboard with optional LAN telemetry ingestion.
// The optional camera archive is read-only. There is no serial port or dosing
// adapter. Process exit discards simulated state. See documentation/SIMULATOR.txt.
package main

import (
	"charlies-farm/simulator/internal/camera"
	"charlies-farm/simulator/internal/httpapi"
	"charlies-farm/simulator/internal/sim"
	"context"
	"flag"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"os/signal"
	"path/filepath"
	"time"
)

func main() {
	port := flag.Int("port", 8080, "Loopback TCP port (no external bind option)")
	web := flag.String("web", "../dashboard/dist", "Built dashboard directory")
	cameraDirectory := flag.String("camera-archive", "", "Directory containing daily camera JPEGs")
	cameraLive := flag.Bool("camera-live", false, "Enable the local go2rtc player")
	telemetryAddr := flag.String("telemetry-listen", "", "Optional device ingestion address (host:port)")
	flag.Parse()
	var telemetry *httpapi.Telemetry
	var receiver *http.Server
	var deviceListener net.Listener
	if *telemetryAddr != "" {
		token := os.Getenv("FARM_TELEMETRY_TOKEN")
		if len(token) < 16 {
			log.Fatal("Set FARM_TELEMETRY_TOKEN to at least 16 characters to enable device ingestion")
		}
		var err error
		deviceListener, err = net.Listen("tcp", *telemetryAddr)
		if err != nil {
			log.Fatal(err)
		}
		telemetry = &httpapi.Telemetry{}
		receiver = &http.Server{Handler: telemetry.Receiver(token, time.Now), ReadTimeout: 5 * time.Second, WriteTimeout: 5 * time.Second, IdleTimeout: 30 * time.Second}
		go func() {
			if err := receiver.Serve(deviceListener); err != nil && err != http.ErrServerClosed {
				log.Fatal(err)
			}
		}()
		log.Printf("Sensor telemetry receiver on %s", deviceListener.Addr())
	}
	if *port < 1024 || *port > 65535 {
		log.Fatal("port must be between 1024 and 65535")
	}
	engine := sim.New(time.Now())
	var static http.Handler
	if _, err := os.Stat(filepath.Join(*web, "index.html")); err == nil {
		static = http.FileServer(http.Dir(*web))
	}
	server := &http.Server{Addr: fmt.Sprintf("127.0.0.1:%d", *port), Handler: httpapi.Handler{Telemetry: telemetry, Engine: engine, Now: time.Now, Static: static, Camera: camera.Archive{Directory: *cameraDirectory, LiveEnabled: *cameraLive}}, ReadHeaderTimeout: 3 * time.Second, ReadTimeout: 5 * time.Second, WriteTimeout: 5 * time.Second, IdleTimeout: 30 * time.Second}
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	go func() {
		ticker := time.NewTicker(100 * time.Millisecond)
		defer ticker.Stop()
		for {
			select {
			case now := <-ticker.C:
				engine.Tick(now)
			case <-ctx.Done():
				return
			}
		}
	}()
	go func() {
		<-ctx.Done()
		shutdown, cancel := context.WithTimeout(context.Background(), 3*time.Second)
		defer cancel()
		if receiver != nil {
			_ = receiver.Shutdown(shutdown)
		}
		_ = server.Shutdown(shutdown)
	}()
	log.Printf("SIMULATED CONTROLS • dosing disabled • http://%s", server.Addr)
	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatal(err)
	}
}
