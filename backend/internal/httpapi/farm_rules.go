package httpapi

import (
	"crypto/hmac"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

// Protocol v1 uses tenths for temperature and humidity, hundredths for pH,
// µS/cm for EC, and Mountain minutes since midnight for the light schedule.
var ruleKeys = [...]string{"heatOn", "heatOff", "fanOff", "fanOn", "humidityOff", "humidityOn", "lightOn", "lightOff", "ecLow", "phLow", "phHigh"}

type ruleValues map[string]int

func defaults() ruleValues {
	return ruleValues{"heatOn": 180, "heatOff": 200, "fanOff": 240, "fanOn": 260, "humidityOff": 650, "humidityOn": 750, "lightOn": 360, "lightOff": 1260, "ecLow": 1300, "phLow": 550, "phHigh": 620}
}
func (v ruleValues) valid() bool {
	if len(v) != len(ruleKeys) {
		return false
	}
	maxima := [...]int{500, 500, 500, 500, 1000, 1000, 1439, 1439, 10000, 1400, 1400}
	for i, k := range ruleKeys {
		n, ok := v[k]
		if !ok || n < 0 || n > maxima[i] {
			return false
		}
	}
	return v["heatOn"] < v["heatOff"] && v["fanOff"] < v["fanOn"] && v["humidityOff"] < v["humidityOn"] && v["lightOn"] != v["lightOff"] && v["ecLow"] > 0 && v["phLow"] < v["phHigh"]
}
func (v ruleValues) wire() string {
	var b strings.Builder
	for _, k := range ruleKeys {
		fmt.Fprintf(&b, "%04x", v[k])
	}
	return b.String()
}

type ruleStore struct {
	path    string
	saved   ruleValues
	applied string
	seen    time.Time
}

func (q *WiFiOutlets) OpenRules(directory string) error {
	dir := filepath.Join(directory, "controller-settings")
	if err := os.MkdirAll(dir, 0700); err != nil {
		return err
	}
	q.rules.path = filepath.Join(dir, "rules-v1.json")
	b, err := os.ReadFile(q.rules.path)
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return err
	}
	if json.Unmarshal(b, &q.rules.saved) != nil || !q.rules.saved.valid() {
		return errors.New("invalid saved controller rules")
	}
	return nil
}
func (q *WiFiOutlets) adminRules(w http.ResponseWriter, r *http.Request, now time.Time) {
	if q == nil || q.rules.path == "" {
		failure(w, 503, "unavailable", "Rule storage unavailable.")
		return
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	values := q.rules.saved
	if values == nil {
		values = defaults()
	}
	if r.Method == "POST" {
		if r.Header.Get("Origin") != "http://"+r.Host || r.Header.Get("X-Farm-Local") != "outlet-test" {
			failure(w, 403, "origin", "Use the admin dashboard.")
			return
		}
		var edit struct {
			Previous string
			Values   ruleValues
		}
		if !body(w, r, &edit) {
			return
		}
		if edit.Previous != values.wire() {
			failure(w, 409, "conflict", "Rules changed. Reload before saving.")
			return
		}
		if !edit.Values.valid() {
			failure(w, 400, "invalid", "Check threshold order, ranges and light times.")
			return
		}
		b, _ := json.Marshal(edit.Values)
		temp := q.rules.path + ".tmp"
		if os.WriteFile(temp, b, 0600) != nil || os.Rename(temp, q.rules.path) != nil {
			failure(w, 500, "storage", "Could not save rules.")
			return
		}
		values = edit.Values
		q.rules.saved = values
	} else if r.Method != "GET" {
		failure(w, 405, "method", "Use GET or POST.")
		return
	}
	respond(w, 200, map[string]any{"values": values, "version": values.wire(), "saved": q.rules.saved != nil, "controllerSeen": !q.rules.seen.IsZero(), "applied": q.rules.applied == values.wire(), "online": !q.rules.seen.IsZero() && now.Sub(q.rules.seen) < 10*time.Second})
}

func (q *WiFiOutlets) syncRules(w http.ResponseWriter, r *http.Request, nonce string, now time.Time) {
	ack := r.Header.Get("X-Farm-Rules-V1")
	if len(ack) != 44+1+64 || !outletHex(ack[:44], 44) {
		return
	}
	payload := nonce + "|" + ack[:44]
	if !hmac.Equal([]byte(nonce+"|"+ack), []byte(signedOutletMessage(q.key, "rules-ack-v1", payload))) {
		return
	}
	q.rules.applied = ack[:44]
	q.rules.seen = now
	if q.rules.saved != nil && q.rules.saved.wire() != q.rules.applied {
		w.Header().Set("X-Farm-Rules-V1", signedOutletMessage(q.key, "rules-set-v1", nonce+"|"+q.rules.saved.wire()))
	}
}
