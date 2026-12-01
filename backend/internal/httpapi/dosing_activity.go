package httpapi

import (
	"encoding/json"
	"errors"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"time"
)

const activityCapacity = 200

type dosingEvent struct {
	Reason     string     `json:"reason,omitempty"`
	At         time.Time  `json:"at"`
	Armed      bool       `json:"armed"`
	Initial    bool       `json:"initial"`
	Review     bool       `json:"review"`
	EC         *float64   `json:"ec"`
	PH         *float64   `json:"ph"`
	ReadingsAt *time.Time `json:"readingsAt"`
}
type dosingActivity struct {
	path      string
	telemetry *Telemetry
	events    []dosingEvent
	runs      []pumpRun
	runsPath  string
}

func (q *WiFiOutlets) OpenActivity(dir string, t *Telemetry) error {
	a := &dosingActivity{path: filepath.Join(dir, "dosing-activity.json"), telemetry: t}
	b, err := os.ReadFile(a.path)
	if err == nil {
		if err = json.Unmarshal(b, &a.events); err != nil {
			return err
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	a.runsPath = filepath.Join(dir, "pump-history.json")
	data, err := os.ReadFile(a.runsPath)
	if err == nil {
		if err = json.Unmarshal(data, &a.runs); err != nil {
			return err
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	q.activity = a
	return nil
}

// Called under the broker lock only after poll authentication. An expired
// poll, a manual-test message or a pending Uno handshake is not a disarm.
func (a *dosingActivity) observe(state byte, at time.Time, reason string) {
	if a == nil {
		return
	}
	_, armed, running := decodeOutletMask(state)
	if !running && !automationPaused(state) && state != 'c' {
		return
	}
	review := dosingNeedsReview(state)
	n := len(a.events)
	if n > 0 && a.events[n-1].Armed == armed && a.events[n-1].Review == review {
		return
	}
	e := dosingEvent{At: at.UTC(), Armed: armed, Review: review, Initial: n == 0}
	if !armed && (n == 0 || a.events[n-1].Armed) {
		e.Reason = reason
	}
	sample := a.telemetry.view(at)
	if sample.Status == "current" && sample.Report.Source == "esp32" && !sample.ReceivedAt.After(at) {
		e.EC = sample.Report.Readings["ec"]
		e.PH = sample.Report.Readings["ph"]
		e.ReadingsAt = sample.ReceivedAt
	}
	start := 0
	if n >= activityCapacity {
		start = n - activityCapacity + 1
	}
	next := append(append([]dosingEvent{}, a.events[start:]...), e)
	b, err := json.Marshal(next)
	if err == nil {
		err = os.WriteFile(a.path+".tmp", b, 0600)
	}
	if err == nil {
		err = os.Rename(a.path+".tmp", a.path)
	}
	if err != nil {
		log.Printf("Saving dosing activity: %v", err)
		return
	}
	a.events = next
}
func (q *WiFiOutlets) adminActivity(w http.ResponseWriter, r *http.Request) {
	if r.Method != "GET" {
		failure(w, 405, "method", "Use GET.")
		return
	}
	if q == nil || q.activity == nil {
		failure(w, 503, "unavailable", "Dosing activity unavailable.")
		return
	}
	q.mu.Lock()
	events := append([]dosingEvent{}, q.activity.events...)
	q.mu.Unlock()
	respond(w, 200, events)
}
