// Command simulator serves a loopback dashboard with optional LAN telemetry
// ingestion and bounded Wi-Fi outlet tests. It has no serial or dosing adapter.
// Process exit discards test and simulator state. Real telemetry can be archived. See documentation/SIMULATOR.txt.
package main

import (
	"charlies-farm/simulator/internal/camera"
	"charlies-farm/simulator/internal/grows"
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
	wifiOutletTest := flag.Bool("wifi-outlet-test", false, "Enable bounded manual Wi-Fi outlet tests")
	historyDirectory := flag.String("telemetry-history", "", "Directory for saved ESP32 readings")
	flag.Parse()
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
	defer stop()
	if *historyDirectory != "" && *telemetryAddr == "" {
		log.Fatal("Telemetry history requires a device listener")
	}
	var telemetry *httpapi.Telemetry
	var outlets *httpapi.WiFiOutlets
	if *wifiOutletTest {
		key := os.Getenv("FARM_OUTLET_KEY")
		if *telemetryAddr == "" || len(key) < 32 || key == os.Getenv("FARM_TELEMETRY_TOKEN") {
			log.Fatal("Wi-Fi outlet test requires a device listener and a separate FARM_OUTLET_KEY of at least 32 characters")
		}
		outlets = httpapi.NewWiFiOutlets(key)
		if *historyDirectory != "" {
			if err := outlets.OpenRules(*historyDirectory); err != nil {
				log.Fatal(err)
			}
		}
	}
	var receiver *http.Server
	var deviceListener net.Listener
	if *telemetryAddr != "" {
		token := os.Getenv("FARM_TELEMETRY_TOKEN")
		if len(token) < 16 {
			log.Fatal("Set FARM_TELEMETRY_TOKEN to at least 16 characters to enable device ingestion")
		}
		var err error
		telemetry, err = httpapi.NewTelemetry(*historyDirectory, time.Now())
		if err != nil {
			log.Fatalf("Open telemetry history: %v", err)
		}
		if outlets != nil && *historyDirectory != "" {
			if err := outlets.OpenActivity(*historyDirectory, telemetry); err != nil {
				log.Fatalf("Open dosing activity: %v", err)
			}
			if err := outlets.StartPhoneAlerts(ctx, *historyDirectory); err != nil {
				log.Fatalf("Open phone alerts: %v", err)
			}
		}
		deviceListener, err = net.Listen("tcp", *telemetryAddr)
		if err != nil {
			log.Fatal(err)
		}
		sensorReceiver := telemetry.Receiver(token, time.Now)
		deviceReceiver := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if outlets != nil && r.URL.Path == httpapi.WifiOutletDevice {
				outlets.Poll(w, r, time.Now())
				return
			}
			sensorReceiver.ServeHTTP(w, r)
		})
		receiver = &http.Server{Handler: deviceReceiver, ReadTimeout: 5 * time.Second, WriteTimeout: 5 * time.Second, IdleTimeout: 30 * time.Second}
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
	journal := &grows.Store{Directory: *historyDirectory, Photos: *cameraDirectory}
	server := &http.Server{Addr: fmt.Sprintf("127.0.0.1:%d", *port), Handler: httpapi.Handler{Telemetry: telemetry, Outlets: outlets, Engine: engine, Now: time.Now, Static: static, Grows: journal, Camera: camera.Archive{Directory: *cameraDirectory, LiveEnabled: *cameraLive}}, ReadHeaderTimeout: 3 * time.Second, ReadTimeout: 5 * time.Second, WriteTimeout: 5 * time.Second, IdleTimeout: 30 * time.Second}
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
	if outlets != nil {
		log.Print("Separate Wi-Fi outlet test panel enabled on loopback")
	}
	if err := server.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatal(err)
	}
}
