package httpapi

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"io"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"time"
)

const (
	wifiOutletAdmin  = "/api/v1/wifi-outlets"
	WifiOutletDevice = "/api/v1/outlet-link"
	noOutletJob      = "0000000000000000"
	deviceFreshFor   = 2 * time.Second
	queueExpiry      = 2 * time.Second
	runExpiry        = 6 * time.Second
)

type wifiOutletReceipt struct {
	ID           string `json:"id"`
	Outlet       int    `json:"outlet"`
	Status       string `json:"status"`
	Acknowledged bool   `json:"acknowledged"`
	deadline     time.Time
}

// WiFiOutlets is an in-memory broker for one bounded pulse on one device.
// A start grant is issued once. Restarts and lost HTTP replies never requeue it.
type WiFiOutlets struct {
	mu        sync.Mutex
	key       string
	lastPoll  time.Time
	lastState byte
	job       *wifiOutletReceipt
}

func NewWiFiOutlets(key string) *WiFiOutlets { return &WiFiOutlets{key: key} }

func (q *WiFiOutlets) expire(now time.Time) {
	if q.job == nil || now.Before(q.job.deadline) {
		return
	}
	switch q.job.Status {
	case "queued":
		q.job.Status = "expired"
	case "sent", "acknowledged":
		q.job.Status = "interrupted"
	}
}

func (q *WiFiOutlets) ready(now time.Time) bool {
	if q.lastPoll.IsZero() || now.Sub(q.lastPoll) >= deviceFreshFor || q.lastState == 'w' || q.lastState == 'a' {
		return false
	}
	if q.job == nil {
		return true
	}
	switch q.job.Status {
	case "queued", "sent", "acknowledged":
		return false
	case "cancelled":
		return !now.Before(q.job.deadline)
	default:
		return true
	}
}

func (q *WiFiOutlets) admin(w http.ResponseWriter, r *http.Request, now time.Time) {
	if q == nil {
		failure(w, 404, "disabled", "Wi-Fi outlet testing is disabled.")
		return
	}
	if r.Method != http.MethodGet && r.Method != http.MethodPost {
		w.Header().Set("Allow", "GET, POST")
		failure(w, 405, "method_not_allowed", "Use GET or POST.")
		return
	}
	var request struct {
		Outlet *int `json:"outlet"`
	}
	if r.Method == http.MethodPost {
		// Browser mutations are same-origin and use a non-simple request header.
		// This handler is only mounted on the loopback operator listener.
		if r.Header.Get("X-Farm-Local") != "outlet-test" || r.Header.Get("Origin") != "http://"+r.Host {
			failure(w, 403, "operator_origin", "Use the local operator dashboard.")
			return
		}
		if !body(w, r, &request) {
			return
		}
		if request.Outlet == nil || (*request.Outlet != 0 && *request.Outlet != 1 && *request.Outlet != 3 && *request.Outlet != 4) {
			failure(w, 400, "outlet", "Choose outlet 1, 3, or 4, or use Stop.")
			return
		}
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	q.expire(now)
	if request.Outlet != nil {
		if *request.Outlet == 0 {
			if q.job != nil {
				switch q.job.Status {
				case "queued":
					q.job.deadline = now // this job never left the broker
					q.job.Status = "cancelled"
				case "sent", "acknowledged":
					q.job.Status = "cancelled"
				}
			}
		} else {
			if !q.ready(now) {
				failure(w, 409, "not_ready", "Wait for the device to be online and idle.")
				return
			}
			var id [8]byte
			rand.Read(id[:])
			q.job = &wifiOutletReceipt{ID: hex.EncodeToString(id[:]), Outlet: *request.Outlet, Status: "queued", deadline: now.Add(queueExpiry)}
		}
	}
	respond(w, 200, struct {
		Online bool               `json:"online"`
		Ready  bool               `json:"ready"`
		Job    *wifiOutletReceipt `json:"job"`
	}{!q.lastPoll.IsZero() && now.Sub(q.lastPoll) < deviceFreshFor, q.ready(now), q.job})
}

func signedOutletMessage(key, purpose, payload string) string {
	h := hmac.New(sha256.New, []byte(key))
	h.Write([]byte(purpose + ":" + payload))
	return payload + "|" + hex.EncodeToString(h.Sum(nil))
}

func outletHex(value string, length int) bool {
	return len(value) == length && strings.IndexFunc(value, func(r rune) bool {
		return !(r >= '0' && r <= '9' || r >= 'a' && r <= 'f')
	}) == -1
}

// Device polls and grants use separate MAC domains. The ESP32 verifies that
// the signed grant contains the nonce it generated for this exact request.
func (q *WiFiOutlets) Poll(w http.ResponseWriter, r *http.Request, now time.Time) {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", "POST")
		failure(w, 405, "method_not_allowed", "Use POST.")
		return
	}
	raw, err := io.ReadAll(http.MaxBytesReader(w, r.Body, 116))
	parts := strings.Split(string(raw), "|")
	if err != nil || len(parts) != 4 || !outletHex(parts[0], 32) || !outletHex(parts[1], 16) ||
		len(parts[2]) != 1 || !strings.Contains("iwadf", parts[2]) ||
		(parts[1] == noOutletJob) != (parts[2] == "i") ||
		!hmac.Equal(raw, []byte(signedOutletMessage(q.key, "poll", strings.Join(parts[:3], "|")))) {
		failure(w, 401, "device_auth", "Invalid device poll.")
		return
	}
	nonce, reportID, state := parts[0], parts[1], parts[2][0]
	q.mu.Lock()
	defer q.mu.Unlock()
	// The single device can retry transport, never an already-issued start.
	q.lastPoll, q.lastState = now, state
	q.expire(now)
	id, action := noOutletJob, "0"
	if q.job != nil {
		switch q.job.Status {
		case "queued":
			if state == 'i' || state == 'd' || state == 'f' {
				id, action = q.job.ID, strconv.Itoa(q.job.Outlet)
				q.job.Status, q.job.deadline = "sent", now.Add(runExpiry)
			}
		case "sent", "acknowledged":
			if reportID == q.job.ID {
				switch state {
				case 'w':
					id, action = reportID, "k"
				case 'a':
					id, action = reportID, "k"
					q.job.Status, q.job.Acknowledged = "acknowledged", true
				case 'd':
					q.job.Status, q.job.Acknowledged = "finished", true
				case 'f':
					q.job.Status = "interrupted"
				}
			}
		}
	}
	w.Header().Set("Content-Type", "text/plain; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("Content-Length", "116")
	_, _ = io.WriteString(w, signedOutletMessage(q.key, "grant", nonce+"|"+id+"|"+action))
}
