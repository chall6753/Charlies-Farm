package httpapi

import (
	"crypto/subtle"
	"log"
	"net/http"
	"sync"
	"time"
)

// Reports describe one complete acquisition cycle. Null represents a sensor
// that failed validation in that cycle; it never carries forward an old value.
type DeviceReport struct {
	Source   string              `json:"source"`
	Readings map[string]*float64 `json:"readings"`
}

var sensorBounds = map[string][2]float64{
	"ph": {0, 14}, "ec": {0, 1e9}, "water": {-200, 850}, "air": {-40, 125}, "humidity": {0, 100},
}

func (r DeviceReport) valid() bool {
	if (r.Source != "esp32" && r.Source != "fixture") || len(r.Readings) != len(sensorBounds) {
		return false
	}
	for id, bounds := range sensorBounds {
		value, exists := r.Readings[id]
		if !exists || (value != nil && (*value < bounds[0] || *value > bounds[1])) {
			return false
		}
	}
	return true
}

type Telemetry struct {
	mu       sync.RWMutex
	report   *DeviceReport
	received time.Time
	history  *telemetryHistory
}
type deviceView struct {
	Status     string        `json:"status"`
	ReceivedAt *time.Time    `json:"receivedAt"`
	Report     *DeviceReport `json:"report"`
}

// The server clock timestamps receipt. The ESP32 can report before its RTC is set.
func (t *Telemetry) view(now time.Time) deviceView {
	if t == nil {
		return deviceView{Status: "disabled"}
	}
	t.mu.RLock()
	defer t.mu.RUnlock()
	if t.report == nil {
		return deviceView{Status: "waiting"}
	}
	status := "current"
	if now.Sub(t.received) >= 20*time.Second {
		status = "stale"
	}
	stamp := t.received
	return deviceView{status, &stamp, t.report}
}

// This handler is the entire optional network-facing service. It accepts only
// telemetry; the simulator, camera and control handlers stay on loopback.
func (t *Telemetry) Receiver(token string, now func() time.Time) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/api/v1/telemetry" {
			http.NotFound(w, r)
			return
		}
		if r.Method != http.MethodPost {
			w.Header().Set("Allow", "POST")
			failure(w, 405, "method", "Use POST.")
			return
		}
		if token == "" || subtle.ConstantTimeCompare([]byte(r.Header.Get("Authorization")), []byte("Bearer "+token)) != 1 {
			failure(w, 401, "unauthorized", "A device token is required.")
			return
		}
		var report DeviceReport
		if !body(w, r, &report) {
			return
		}
		if !report.valid() {
			failure(w, 400, "invalid_report", "Send one source and all five sensor fields, using null for unavailable values.")
			return
		}
		t.mu.Lock()
		at := now().UTC()
		t.received = at
		t.report = &report
		t.mu.Unlock()
		if report.Source == "esp32" && t.history != nil {
			if err := t.history.save(at, report); err != nil {
				log.Printf("Saving ESP32 telemetry history: %v", err)
			}
		}
		w.WriteHeader(http.StatusNoContent)
	})
}
