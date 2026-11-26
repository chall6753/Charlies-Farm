package sim

import (
	"fmt"
	"math"
	"regexp"
	"sync"
	"time"
)

const ackDelay = 120 * time.Millisecond
const ackTimeout = 500 * time.Millisecond
const heartbeat = 500 * time.Millisecond
const lease = 1500 * time.Millisecond
const maxReceipts = 1024

type pending struct {
	kind     string
	at       time.Time
	accepted bool
}
type saved struct {
	command Command
	receipt Receipt
}

// Engine owns one simulation session. Its mutex protects both mutation and
// snapshot creation; returned slices are copies, never a mutable shared view.
type Engine struct {
	journal                             DoseJournal
	mu                                  sync.Mutex
	instance                            string
	revision, eventID                   uint64
	now, lastSample                     time.Time
	climate                             ClimateDemand
	climateFaultAt                      time.Time
	climateRun                          bool
	climateAllowed                      int
	scenario, state                     string
	requested, acknowledged, uno        int // outlet bit masks, zero means none
	ackKnown, unoSession                bool
	ackAt, contactAt, clientEnd, unoEnd time.Time
	pending                             *pending
	readings                            []Reading
	history                             []Point
	events                              []Event
	receipts                            map[string]saved
}

// New creates a disconnected simulation with synthetic history at the supplied
// clock time. It performs no hardware access and never authorizes a run.
func New(now time.Time) *Engine {
	e := &Engine{instance: fmt.Sprint(now.UnixNano()), receipts: make(map[string]saved)}
	e.reset(now)
	return e
}

func (e *Engine) event(at time.Time, level, kind, message string) {
	e.eventID++
	e.events = append(e.events, Event{e.eventID, at, level, kind, message})
	if len(e.events) > 100 {
		e.events = append([]Event(nil), e.events[len(e.events)-100:]...)
	}
}

// reset discards simulated state but keeps deduplication receipts: replaying a
// previously accepted request ID after reset must never restart an old run.
func (e *Engine) reset(now time.Time) {
	e.now = now
	e.journal = newJournal()
	e.scenario = "normal"
	e.climate = ClimateDemand{}
	e.climateRun = false
	e.climateAllowed = 0
	e.state = "disconnected"
	e.requested = 0
	e.acknowledged = 0
	e.uno = 0
	e.ackKnown = false
	e.unoSession = false
	e.pending = nil
	e.events = []Event{}
	e.history = []Point{}
	e.readings = nil
	e.ackAt = time.Time{}
	e.contactAt = time.Time{}
	e.clientEnd = time.Time{}
	e.unoEnd = time.Time{}
	// Clearly synthetic baseline gives the first view a useful trend. It is not
	// a claim that hardware or the process collected readings before startup.
	for i := 59; i >= 0; i-- {
		e.sample(now.Add(-time.Duration(i) * 2 * time.Second))
	}
	e.event(now, "info", "simulation", "Simulation started. Dosing disabled; no hardware connected.")
	e.revision++
}

// Snapshot numeric pointers are copied too: callers cannot mutate engine history.
func copyNumber(v *float64) *float64 {
	if v == nil {
		return nil
	}
	x := *v
	return &x
}

func rounded(v float64) *float64 { x := math.Round(v*100) / 100; return &x }
func (e *Engine) sample(at time.Time) {
	phase := float64(at.UnixMilli()%120000) / 120000 * math.Pi * 2
	values := []*float64{rounded(6.02 + .13*math.Sin(phase)), rounded(1420 + 55*math.Sin(phase+.8)), rounded(21.6 + .35*math.Sin(phase+1.1)), rounded(24.1 + .6*math.Sin(phase+.4)), rounded(62 + 2.5*math.Sin(phase+2))}
	switch e.scenario {
	case "dosing_low":
		values[0], values[1] = rounded(5.3), rounded(1050)
	case "dosing_high_ph":
		values[0] = rounded(6.5)
	case "dosing_unknown_units":
		values[1] = rounded(1050)
	case "climate_cold", "climate_stale_humidity":
		values[2], values[4] = rounded(17), rounded(50)
	case "climate_both":
		values[2], values[3], values[4] = rounded(17), rounded(28), rounded(50)
	case "climate_missing_water":
		values[2], values[3] = nil, rounded(28)
	case "climate_stale_water", "climate_hot":
		values[3], values[4] = rounded(28), rounded(50)
	case "climate_missing_air":
		values[3], values[4] = nil, rounded(80)
	}
	ids := []string{"ph", "ec", "water", "air", "humidity"}
	names := []string{"pH", "Conductivity", "Water temperature", "Air temperature", "Humidity"}
	units := []string{"pH", "µS/cm", "°C", "°C", "%"}
	e.readings = make([]Reading, 5)
	for i := range values {
		stamp := at
		e.readings[i] = Reading{ID: ids[i], Name: names[i], Value: values[i], Unit: units[i], Quality: "valid", SampledAt: &stamp}
	}
	if e.scenario == "sensor_missing" {
		e.readings[0].Value = nil
		e.readings[0].SampledAt = nil
		e.readings[0].Quality = "missing"
		values[0] = nil
	}
	for _, i := range []int{2, 3} {
		if values[i] == nil {
			e.readings[i].Quality, e.readings[i].SampledAt = "missing", nil
		}
	}
	if e.scenario == "climate_stale_water" {
		stamp := e.climateFaultAt
		e.readings[2].Value, e.readings[2].SampledAt = rounded(17), &stamp
		values[2] = nil
	}
	if e.scenario == "climate_stale_humidity" {
		// Inject an old reading on entry, then keep its timestamp fixed.
		stamp := e.climateFaultAt
		e.readings[4].Value, e.readings[4].SampledAt = rounded(80), &stamp
		values[4] = nil // No fresh humidity sample for the chart.
	}
	e.history = append(e.history, Point{at, values[0], values[1], values[2], values[3], values[4]})
	if len(e.history) > 60 {
		e.history = append([]Point(nil), e.history[len(e.history)-60:]...)
	}
	e.lastSample = at
}

// stop clears sender intent immediately. In link_loss the stop frame is also
// lost; simulated Uno state remains ON until its independent lease expires.
func (e *Engine) stop(at time.Time, state, reason string) {
	e.climateRun = false
	e.climateAllowed = 0
	e.requested = 0
	e.acknowledged = 0
	e.ackKnown = false
	e.pending = nil
	e.state = state
	if e.scenario != "link_loss" {
		e.uno = 0
		e.unoSession = false
	}
	e.event(at, "warn", "stop", reason)
}

func (e *Engine) queue(kind string, at time.Time) {
	accepted := e.scenario != "link_loss"
	if kind != "connect" && !e.unoSession {
		accepted = false
	}
	if accepted {
		e.unoSession = true
		e.contactAt = at
		if kind == "connect" {
			e.uno = 0
		} else if kind == "run" || kind == "climate reduction" {
			e.uno = e.requested
			e.unoEnd = e.clientEnd
		}
	}
	e.pending = &pending{kind: kind, at: at, accepted: accepted}
}

// advance coalesces skipped sensor periods. Expiry is checked BEFORE any new
// heartbeat: a stalled process must not retroactively renew a receiver lease.
func (e *Engine) advance(now time.Time) {
	if now.Before(e.now) {
		now = e.now
	}
	e.now = now
	e.revision++
	if e.scenario != "sensor_stale" && now.Sub(e.lastSample) >= 2*time.Second {
		e.sample(now)
	}
	e.updateClimate(now)
	if e.unoSession && now.Sub(e.contactAt) >= lease {
		e.uno = 0
		e.unoSession = false
		e.event(now, "warn", "watchdog", "Uno lease expired; all simulated outputs commanded OFF.")
	}
	if e.uno != 0 && !now.Before(e.unoEnd) {
		e.uno = 0
		e.event(now, "info", "deadline", "Uno run deadline reached.")
	}
	if e.state == "running" && !now.Before(e.clientEnd) {
		e.stop(now, "disconnected", "Run completed. Reconnect before a new run.")
		return
	}
	if e.pending != nil {
		p := e.pending
		if now.Sub(p.at) >= ackTimeout {
			e.stop(now, "fault", "Acknowledgment timed out. No automatic retry.")
			return
		}
		if now.Sub(p.at) >= ackDelay && e.scenario != "lost_ack" && e.scenario != "link_loss" {
			if !p.accepted || !e.unoSession || e.uno != e.requested {
				e.stop(now, "fault", "Controller session or commanded state did not match. Reconnect required.")
				return
			}
			e.ackKnown = true
			e.acknowledged = e.uno
			e.ackAt = now
			e.pending = nil
			if p.kind == "connect" {
				e.state = "ready"
			}
			if p.kind != "heartbeat" {
				e.event(now, "info", "ack", "Simulated Uno acknowledged commanded state; physical state remains unverified.")
			}
		}
	}
	e.reconcileClimate(now)
	if e.pending == nil && (e.state == "ready" || e.state == "running") && now.Sub(e.ackAt) >= heartbeat {
		e.queue("heartbeat", now)
	}
}

// Tick advances model deadlines under the mutex; it never waits for real time.
func (e *Engine) Tick(now time.Time) { e.mu.Lock(); defer e.mu.Unlock(); e.advance(now) }

// View advances time and returns an owned snapshot, including nullable ACK state.
// Callers can read or modify the returned values without sharing engine storage.
func (e *Engine) View(now time.Time) Snapshot {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.advance(now)
	now = e.now
	s := Snapshot{Climate: e.climate, Mode: "simulation", HardwareConnected: false, InstanceID: e.instance, Revision: e.revision, ServerNow: now,
		Dosing:   Dosing{Journal: e.journal.snapshot(now), Enabled: false, Reason: "Pumps disabled. Recommendations are for simulation.", Preview: dosingPreview(e.readings, now, e.scenario != "dosing_unknown_units")},
		Link:     Link{State: e.state, AwaitingAck: e.pending != nil, AckKnown: e.ackKnown, AckTimeoutMs: 500, WatchdogMs: 1500},
		Scenario: e.scenario, Scenarios: append([]Scenario(nil), scenarios...), Readings: append([]Reading(nil), e.readings...),
		History: append([]Point(nil), e.history...), Outlets: append([]Outlet(nil), outletMap...), Events: make([]Event, len(e.events))}
	if !e.ackAt.IsZero() {
		stamp := e.ackAt
		s.Link.LastAckAt = &stamp
	}
	for i := range s.Readings {
		reading := &s.Readings[i]
		reading.Value = copyNumber(reading.Value)
		if reading.SampledAt != nil {
			stamp := *reading.SampledAt
			reading.SampledAt = &stamp
			age := now.Sub(stamp).Milliseconds()
			reading.AgeMs = &age
			if age > 10000 {
				reading.Quality = "stale"
			}
		}
	}
	for i := range s.History {
		p := &s.History[i]
		p.PH = copyNumber(p.PH)
		p.EC = copyNumber(p.EC)
		p.Water = copyNumber(p.Water)
		p.Air = copyNumber(p.Air)
		p.Humidity = copyNumber(p.Humidity)
	}
	for i := range s.Outlets {
		o := &s.Outlets[i]
		o.Requested = e.requested&outletBit(o.ID) != 0
		o.ControllerCommanded = e.uno&outletBit(o.ID) != 0
		o.PhysicalState = "unverified"
		if e.ackKnown {
			value := e.acknowledged&outletBit(o.ID) != 0
			o.Acknowledged = &value
		}
		if o.ControllerCommanded {
			o.RemainingMs = max(int64(0), e.unoEnd.Sub(now).Milliseconds())
		}
	}
	for i := range e.events {
		s.Events[i] = e.events[len(e.events)-1-i]
	}
	return s
}

var requestIDPattern = regexp.MustCompile(`^[A-Za-z0-9_-]{8,64}$`)

// Command validates and applies one explicit simulation request. A receipt means
// API acceptance, not controller acknowledgment. Duplicate IDs never renew a run;
// validation/state conflicts return a structured error without starting one.
func (e *Engine) Command(c Command, now time.Time) (Receipt, *Error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.advance(now)
	now = e.now
	bad := func(code, message string, status int) (Receipt, *Error) {
		return Receipt{}, &Error{code, message, status}
	}
	if !requestIDPattern.MatchString(c.RequestID) {
		return bad("invalid_request_id", "requestId must contain 8–64 letters, digits, underscores or hyphens.", 400)
	}
	if prior, ok := e.receipts[c.RequestID]; ok {
		if prior.command != c {
			return bad("id_conflict", "That requestId was already used for a different command.", 409)
		}
		return prior.receipt, nil
	}
	doseCommand := c.Action == "dose_ph" || c.Action == "dose_pair" || c.Action == "dose_pair_fail" || c.Action == "dose_confirm" || c.Action == "dose_restart" || c.Action == "dose_review"
	if !doseCommand && c.Action != "connect" && c.Action != "test" && c.Action != "on" && c.Action != "stop" && c.Action != "climate_test" && c.Action != "restart_uno" {
		return bad("invalid_action", "Unknown simulation command.", 400)
	}
	run := c.Action == "test" || c.Action == "on" || c.Action == "climate_test"
	bothClimate := c.Action == "climate_test" && c.OutletID == 0
	if (run && !bothClimate && (c.OutletID < 1 || c.OutletID > 4)) || (!run && c.OutletID != 0) {
		return bad("invalid_outlet", "Manual runs require an outletId from 1 to 4. Omit it on a climate test to request both.", 400)
	}
	// Never evict a deduplication record and permit an old ON to execute again.
	if len(e.receipts) >= maxReceipts && c.Action != "stop" {
		return bad("session_full", "Request history is full. Restart the simulator; STOP remains available.", 409)
	}
	duration := 0
	switch c.Action {
	case "dose_ph", "dose_pair", "dose_pair_fail", "dose_confirm", "dose_restart", "dose_review":
		if reason := e.doseAction(c.Action, now); reason != "" {
			return bad("dose_blocked", reason, 409)
		}
	case "connect":
		if e.state == "running" || e.pending != nil {
			return bad("busy", "Stop the current run or wait for its acknowledgment.", 409)
		}
		e.requested = 0
		e.acknowledged = 0
		e.ackKnown = false
		e.state = "connecting"
		e.queue("connect", now)
	case "restart_uno":
		e.restartUno(now)
	case "test", "on", "climate_test":
		if e.state != "ready" || e.pending != nil {
			return bad("not_ready", "Connect and wait for acknowledgment. Only one test can run at a time.", 409)
		}
		mask := 0
		if bothClimate {
			mask = outletBit(e.climate.HeaterOutlet) | outletBit(e.climate.FanOutlet)
		} else {
			mask = outletBit(c.OutletID)
		}
		if c.Action == "climate_test" && mask&e.climate.mask() != mask {
			return bad("no_demand", "This outlet has no active climate request.", 409)
		}
		e.climateRun = c.Action == "climate_test"
		if e.climateRun {
			e.climateAllowed = mask
		}
		duration = 3000
		if c.Action == "on" || e.climateRun {
			duration = 30000
		}
		e.requested = mask
		e.clientEnd = now.Add(time.Duration(duration) * time.Millisecond)
		e.state = "running"
		e.queue("run", now)
	case "stop":
		e.stop(now, "disconnected", "STOP requested. No queued run will be restored.")
	}
	e.event(now, "info", "command", fmt.Sprintf("Accepted %s request%s.", c.Action, func() string {
		if bothClimate {
			return " for heater and fan"
		}
		if run {
			return fmt.Sprintf(" for outlet %d", c.OutletID)
		}
		return ""
	}()))
	receipt := Receipt{c.RequestID, "accepted", c.Action, c.OutletID, duration, now}
	if len(e.receipts) < maxReceipts {
		e.receipts[c.RequestID] = saved{c, receipt}
	}
	return receipt, nil
}

// Scenario injects a named failure or restores normal transport/readings.
// Restoring normal never reconnects or replays a command; unknown IDs fail.
func (e *Engine) Scenario(id string, now time.Time) *Error {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.advance(now)
	now = e.now
	known := false
	for _, s := range scenarios {
		if s.ID == id {
			known = true
		}
	}
	if !known {
		return &Error{"invalid_scenario", "Unknown simulation scenario.", 400}
	}
	e.scenario = id
	e.climateFaultAt = now.Add(-15 * time.Second)
	if id == "sensor_stale" {
		stamp := now.Add(-15 * time.Second)
		for i := range e.readings {
			if e.readings[i].Value != nil {
				e.readings[i].SampledAt = &stamp
			}
		}
	} else {
		e.sample(now)
	}
	e.updateClimate(now)
	if id == "controller_reset" {
		e.restartUno(now)
	} else {
		e.reconcileClimate(now)
	}
	e.event(now, "warn", "scenario", "Scenario changed: "+id+". No hardware affected.")
	return nil
}

// Restart only the modeled receiver. Sensor conditions survive independently.
func (e *Engine) restartUno(now time.Time) {
	e.uno = 0
	e.unoSession = false
	e.stop(now, "fault", "Simulated Uno reset. A new connection and explicit run are required.")
}

// Reset restores disconnected model state and synthetic history. Request receipts
// deliberately survive reset to prevent re-execution of previously accepted ONs.
func (e *Engine) Reset(now time.Time) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if now.Before(e.now) {
		now = e.now
	}
	e.reset(now)
}
