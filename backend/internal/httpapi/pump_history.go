package httpapi

import (
	"crypto/hmac"
	"encoding/json"
	"log"
	"net/http"
	"os"
	"sort"
	"strconv"
	"strings"
	"time"
)

type pumpRun struct {
	Sequence  uint32 `json:"sequence"`
	LocalTime string `json:"localTime,omitempty"`
	Confirmed uint32 `json:"confirmedMask"`
	ML        uint32 `json:"configuredMl"`
}

// A repeated journal snapshot may carry a later confirmation for the second pump.
func (a *dosingActivity) recordPumpRun(key, nonce, header string) {
	if a == nil || header == "" {
		return
	}
	wire, _, ok := strings.Cut(header, "|")
	if !ok || len(wire) > 39 || !hmac.Equal([]byte(nonce+"|"+header), []byte(signedOutletMessage(key, "pump-run-v1", nonce+"|"+wire))) {
		return
	}
	fields := strings.Split(wire, ",")
	if len(fields) != 4 {
		return
	}
	var nums [4]uint32
	for i, f := range fields {
		n, err := strconv.ParseUint(f, 10, 32)
		if err != nil {
			return
		}
		nums[i] = uint32(n)
	}
	seq, wall, mask, ml := nums[0], nums[1], nums[2], nums[3]
	if seq == 0 || mask < 1 || mask > 4 || ml != 1 || (wall != 0 && (wall < 946684800 || wall >= 4102444800)) {
		return
	}
	event := pumpRun{Sequence: seq, Confirmed: mask, ML: ml}
	// Device clock encodes Denver wall time. Keep that meaning across DST.
	if wall != 0 {
		event.LocalTime = time.Unix(int64(wall), 0).UTC().Format("2006-01-02 15:04:05")
	}
	const limit = 2048
	i := sort.Search(len(a.runs), func(i int) bool { return a.runs[i].Sequence >= seq })
	if i == 0 && len(a.runs) >= limit && a.runs[0].Sequence > seq {
		return
	}
	next := a.runs
	if i < len(next) && next[i].Sequence == seq {
		old := next[i]
		event.Confirmed |= old.Confirmed
		if old.LocalTime != event.LocalTime || old.ML != event.ML || event.Confirmed > 4 || old == event {
			return
		}
		next = append([]pumpRun(nil), next...)
		next[i] = event
	} else {
		next = make([]pumpRun, len(a.runs)+1)
		copy(next, a.runs[:i])
		next[i] = event
		copy(next[i+1:], a.runs[i:])
		if len(next) > limit {
			next = next[1:]
		}
	}
	data, err := json.Marshal(next)
	if err == nil {
		err = os.WriteFile(a.runsPath+".tmp", data, 0600)
	}
	if err == nil {
		err = os.Rename(a.runsPath+".tmp", a.runsPath)
	}
	if err != nil {
		log.Printf("Saving pump history: %v", err)
		return
	}
	a.runs = next
}
func (q *WiFiOutlets) adminPumpHistory(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		failure(w, 405, "method", "Use GET.")
		return
	}
	if q == nil || q.activity == nil {
		failure(w, 503, "unavailable", "Pump history unavailable.")
		return
	}
	q.mu.Lock()
	runs := append([]pumpRun{}, q.activity.runs...)
	q.mu.Unlock()
	w.Header().Set("Cache-Control", "no-store")
	respond(w, 200, runs)
}
