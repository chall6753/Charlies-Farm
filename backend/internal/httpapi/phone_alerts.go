package httpapi

import (
	"context"
	"crypto/hmac"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

type alertState struct {
	Seen, Armed, DosingIncident, ECIncident bool
	Pending                                 []string
}

type phoneAlerts struct {
	mu    sync.Mutex
	state alertState
	path  string
	send  func(context.Context, string) error
}

func verifiedECHealth(key, nonce, header string) string {
	code, _, ok := strings.Cut(header, "|")
	if !ok || (code != "v" && code != "f") {
		return ""
	}
	expected := signedOutletMessage(key, "ec-health-v1", nonce+"|"+code)
	if !hmac.Equal([]byte(nonce+"|"+header), []byte(expected)) {
		return ""
	}
	return code
}

func (a *phoneAlerts) save(next alertState) error {
	data, err := json.Marshal(next)
	if err == nil {
		err = os.WriteFile(a.path+".tmp", data, 0600)
	}
	if err == nil {
		err = os.Rename(a.path+".tmp", a.path)
	}
	if err == nil {
		a.state = next
	}
	return err
}

// Record the incident and its notification in one durable write. Never wait for
// a notification provider in the controller poll handler.
func (a *phoneAlerts) observe(state byte, reason, ec string, now time.Time) {
	if a == nil {
		return
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	next := a.state
	enqueue := func(message string) { next.Pending = append(next.Pending, now.UTC().Format(time.RFC3339)+"  "+message) }
	_, armed, running := decodeOutletMask(state)
	if running || automationPaused(state) || state == 'c' {
		if next.Seen && next.Armed && !armed && reason != doseStopLabels["manual-stop"] && reason != doseStopLabels["dashboard-pause"] {
			next.DosingIncident = true
			if reason == "" {
				reason = "The controller did not report a reason."
			}
			enqueue("Dosing disarmed unexpectedly. " + reason)
		} else if armed && next.DosingIncident {
			next.DosingIncident = false
			enqueue("Recovered: dosing is armed again.")
		}
		next.Seen = true
		next.Armed = armed
	}
	if ec == "f" && !next.ECIncident {
		next.ECIncident = true
		enqueue("EC is still missing one minute after the sensor reset.")
	}
	if ec == "v" && next.ECIncident {
		next.ECIncident = false
		enqueue("Recovered: the ESP32 has a fresh, valid EC reading.")
	}
	old := a.state
	if old.Seen != next.Seen || old.Armed != next.Armed || old.ECIncident != next.ECIncident || old.DosingIncident != next.DosingIncident || len(old.Pending) != len(next.Pending) {
		if err := a.save(next); err != nil {
			log.Printf("Persisting phone alert: %v", err)
		}
	}
}

func (a *phoneAlerts) deliver(ctx context.Context) error {
	a.mu.Lock()
	if len(a.state.Pending) == 0 {
		a.mu.Unlock()
		return nil
	}
	msg := a.state.Pending[0]
	a.mu.Unlock()
	if err := a.send(ctx, msg); err != nil {
		return err
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	next := a.state
	next.Pending = next.Pending[1:]
	return a.save(next)
}

func (q *WiFiOutlets) StartPhoneAlerts(ctx context.Context, dir string) error {
	// Optional private configuration, outside the dashboard's web root.
	config, err := os.ReadFile(filepath.Join(filepath.Dir(dir), "phone-alert-topic"))
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return err
	}
	topic := strings.TrimSpace(string(config))
	if len(topic) < 32 || len(topic) > 64 || strings.Trim(topic, "abcdefghijklmnopqrstuvwxyz0123456789-") != "" {
		return errors.New("invalid phone alert topic")
	}
	client := &http.Client{Timeout: 8 * time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	a := &phoneAlerts{path: filepath.Join(dir, "phone-alert-state.json"), send: func(ctx context.Context, msg string) error {
		req, err := http.NewRequestWithContext(ctx, http.MethodPost, "https://ntfy.sh/"+topic, strings.NewReader(msg))
		if err != nil {
			return err
		}
		req.Header.Set("Title", "Charlie's Farm")
		resp, err := client.Do(req)
		if err != nil {
			return errors.New("notification service unreachable")
		}
		defer resp.Body.Close()
		if resp.StatusCode/100 != 2 {
			return fmt.Errorf("notification service returned %d", resp.StatusCode)
		}
		return nil
	}}
	data, err := os.ReadFile(a.path)
	if err == nil {
		if err = json.Unmarshal(data, &a.state); err != nil {
			return err
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	q.alerts = a
	go func() {
		delay := time.Second
		for {
			select {
			case <-ctx.Done():
				return
			case <-time.After(delay):
			}
			if err := a.deliver(ctx); err != nil {
				log.Printf("Phone alert delivery: %v", err)
				delay = time.Minute
			} else {
				delay = 5 * time.Second
			}
		}
	}()
	return nil
}
