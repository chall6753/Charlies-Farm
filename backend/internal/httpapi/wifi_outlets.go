package httpapi

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"net/http"
	"strconv"
	"strings"
	"sync"
	"time"
	_ "time/tzdata"
)

const (
	wifiOutletAdmin  = "/api/v1/wifi-outlets"
	WifiOutletDevice = "/api/v1/outlet-link"
	noOutletJob      = "0000000000000000"
	deviceFreshFor   = 2 * time.Second
	queueExpiry      = 2 * time.Second
	runExpiry        = 6 * time.Second
	enableAutomation = 5
	pauseAutomation  = 6
	armDosing        = 7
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
	alerts    *phoneAlerts
	activity  *dosingActivity
	rules     ruleStore
	mu        sync.Mutex
	key       string
	lastPoll  time.Time
	lastState byte
	job       *wifiOutletReceipt
}

func NewWiFiOutlets(key string) *WiFiOutlets { return &WiFiOutlets{key: key} }

type AutomationRequest struct {
	Automation           string `json:"automation"`
	CirculationConfirmed bool   `json:"circulationConfirmed,omitempty"`
}

func (r AutomationRequest) action() int {
	switch {
	case r.Automation == "enable" && !r.CirculationConfirmed:
		return enableAutomation
	case r.Automation == "pause" && !r.CirculationConfirmed:
		return pauseAutomation
	case r.Automation == "arm-dosing" && r.CirculationConfirmed:
		return armDosing
	default:
		return 0
	}
}

func (r AutomationRequest) Valid() bool { return r.action() != 0 }

func automationReport(state byte) bool {
	_, _, running := decodeOutletMask(state)
	return running || state == 's' || state == 'p' || state == 'c' || state == 'r'
}

// Indexed by outlet mask, matching the ESP32 report. Outlet 2 must be off.
const waitingForEcStates = "gh  jk  lm  no"

func dosingWaitingForEC(state byte) bool {
	return state != ' ' && strings.IndexByte(waitingForEcStates, state) >= 0
}

func decodeOutletMask(state byte) (mask int, dosingArmed, valid bool) {
	switch {
	case state >= 'A' && state <= 'N':
		mask = int(state - 'A')
	case state >= '0' && state <= '0'+13:
		mask, dosingArmed = int(state-'0'), true
	case dosingWaitingForEC(state):
		mask, dosingArmed = strings.IndexByte(waitingForEcStates, state), true
	case state >= 'P' && state <= 'P'+13:
		mask = int(state - 'P')
	case state >= '!' && state <= '!'+13:
		mask = int(state - '!')
	default:
		return 0, false, false
	}
	return mask, dosingArmed, mask&2 == 0
}

func dosingReady(state byte) bool {
	return state >= 'P' && state <= 'P'+13 && (state-'P')&2 == 0
}

func dosingNeedsReview(state byte) bool {
	return state == 'r' || state >= '!' && state <= '!'+13 && (state-'!')&2 == 0
}

func automationPaused(state byte) bool { return state == 's' || state == 'r' }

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
		AutomationRequest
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
		if request.Automation == "arm-dosing" && !request.CirculationConfirmed {
			failure(w, 400, "circulation_required", "Confirm circulation and submerged probes before arming dosing.")
			return
		}
		if command := request.action(); request.Outlet == nil && command != 0 {
			request.Outlet = &command
		} else if request.Automation != "" || request.CirculationConfirmed || request.Outlet == nil || (*request.Outlet != 0 && *request.Outlet != 1 && *request.Outlet != 3 && *request.Outlet != 4) {
			failure(w, 400, "outlet", "Choose outlet 1, 3, or 4, or use Stop.")
			return
		}
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	q.expire(now)
	online := !q.lastPoll.IsZero() && now.Sub(q.lastPoll) < deviceFreshFor
	automation := automationReport(q.lastState)
	if request.Outlet != nil {
		if *request.Outlet >= enableAutomation {
			if *request.Outlet == armDosing && (!dosingReady(q.lastState) || !q.ready(now)) {
				failure(w, 409, "dosing_not_ready", "Enable automation and wait for the ESP32 to report ready for dosing.")
				return
			}
			if !online || !automation || (*request.Outlet == enableAutomation && (!automationPaused(q.lastState) || !q.ready(now))) {
				failure(w, 409, "not_ready", "Wait for the automation controller to be online and paused.")
				return
			}
			var id [8]byte
			rand.Read(id[:])
			q.job = &wifiOutletReceipt{ID: hex.EncodeToString(id[:]), Outlet: *request.Outlet, Status: "queued", deadline: now.Add(queueExpiry)}
		} else if automation {
			failure(w, 409, "automation_controller", "Use the automation controls for this ESP32 build.")
			return
		} else if *request.Outlet == 0 {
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
	var mode string
	var mask *int
	var dosingArmed *bool
	if automation {
		mode = "offline"
		if online {
			dosing := false
			dosingArmed = &dosing
			switch q.lastState {
			case 's', 'r':
				mode = "paused"
			case 'p':
				mode = "starting"
			case 'c':
				mode = "clock-invalid"
			default:
				mode = "running"
				commanded, armed, _ := decodeOutletMask(q.lastState)
				dosing = armed
				mask = &commanded
			}
		}
	}
	respond(w, 200, struct {
		Online             bool               `json:"online"`
		Ready              bool               `json:"ready"`
		Job                *wifiOutletReceipt `json:"job"`
		Mode               string             `json:"automationMode,omitempty"`
		Mask               *int               `json:"commandedMask,omitempty"`
		Dosing             *bool              `json:"dosingArmed,omitempty"`
		DosingReady        bool               `json:"dosingReady,omitempty"`
		DosingReview       bool               `json:"dosingReview,omitempty"`
		DosingWaitingForEC bool               `json:"dosingWaitingForEc,omitempty"`
	}{online, q.ready(now), q.job, mode, mask, dosingArmed, online && dosingReady(q.lastState), online && dosingNeedsReview(q.lastState), online && dosingWaitingForEC(q.lastState)})
}

func signedOutletMessage(key, purpose, payload string) string {
	h := hmac.New(sha256.New, []byte(key))
	h.Write([]byte(purpose + ":" + payload))
	return payload + "|" + hex.EncodeToString(h.Sum(nil))
}

var mountainTime, _ = time.LoadLocation("America/Denver")

// The DS3231 stores wall time, so encode the Mountain calendar as a UTC
// timestamp for RTClib. This value is not a timestamp for external systems.
func signedOutletClock(key, nonce string, now time.Time) string {
	if mountainTime == nil || now.Year() < 2000 || now.Year() > 2099 {
		return ""
	}
	local := now.In(mountainTime)
	wall := time.Date(local.Year(), local.Month(), local.Day(), local.Hour(), local.Minute(), local.Second(), 0, time.UTC)
	if wall.Year() < 2000 || wall.Year() > 2099 {
		return ""
	}
	return signedOutletMessage(key, "clock", fmt.Sprintf("%s|%010d", nonce, wall.Unix()))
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
		len(parts[2]) != 1 ||
		(!automationReport(parts[2][0]) && (!strings.Contains("iwadf", parts[2]) ||
			(parts[1] == noOutletJob) != (parts[2] == "i"))) ||
		!hmac.Equal(raw, []byte(signedOutletMessage(q.key, "poll", strings.Join(parts[:3], "|")))) {
		failure(w, 401, "device_auth", "Invalid device poll.")
		return
	}
	nonce, reportID, state := parts[0], parts[1], parts[2][0]
	q.mu.Lock()
	defer q.mu.Unlock()
	// The single device can retry transport, never an already-issued start.
	reason := verifiedDoseStop(q.key, strings.Join(parts[:3], "|"), r.Header.Get("X-Farm-Dose-Stop"))
	if reason == "" && q.job != nil && q.job.Outlet == pauseAutomation && q.job.Status == "sent" && q.job.ID == reportID && (automationPaused(state) || state == 'c') && now.Before(q.job.deadline) {
		reason = doseStopLabels["dashboard-pause"]
	}
	q.activity.observe(state, now, reason)
	q.alerts.observe(state, reason, verifiedECHealth(q.key, nonce, r.Header.Get("X-Farm-EC-Health")), now)
	q.activity.recordPumpRun(q.key, nonce, r.Header.Get("X-Farm-Pump-Run"))
	q.lastPoll, q.lastState = now, state
	q.expire(now)
	id, action := noOutletJob, "0"
	if automationReport(state) && q.job != nil && q.job.Outlet >= enableAutomation {
		if q.job.Status == "queued" {
			if q.job.Outlet == armDosing && !dosingReady(state) {
				q.job.Status = "interrupted"
			} else {
				id, action = q.job.ID, strconv.Itoa(q.job.Outlet)
				q.job.Status, q.job.deadline = "sent", now.Add(runExpiry)
			}
		} else if q.job.Status == "sent" {
			_, armed, running := decodeOutletMask(state)
			if reportID == q.job.ID && ((q.job.Outlet == pauseAutomation && (automationPaused(state) || state == 'c')) ||
				(q.job.Outlet == enableAutomation && running) ||
				(q.job.Outlet == armDosing && running && armed)) {
				q.job.Status, q.job.Acknowledged = "finished", true
			} else if q.job.Outlet == pauseAutomation {
				id, action = q.job.ID, "6"
			}
		}
	} else if !automationReport(state) && q.job != nil && q.job.Outlet < enableAutomation {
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
	if automationReport(state) {
		q.syncRules(w, r, nonce, now)
		w.Header().Set("X-Farm-Clock", signedOutletClock(q.key, nonce, now))
	}
	_, _ = io.WriteString(w, signedOutletMessage(q.key, "grant", nonce+"|"+id+"|"+action))
}
