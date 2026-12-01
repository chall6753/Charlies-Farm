// Package sim is an in-memory farm simulator. It has no serial, GPIO, outbound
// network, dosing executor, or live-controller implementation. Times supplied by
// callers let tests exercise failures without sleeping or connecting hardware.
package sim

import "time"

type Reading struct {
	ID        string     `json:"id"`
	Name      string     `json:"name"`
	Value     *float64   `json:"value"` // nil is missing, never a fabricated zero
	Unit      string     `json:"unit"`
	Quality   string     `json:"quality"`
	SampledAt *time.Time `json:"sampledAt"`
	AgeMs     *int64     `json:"ageMs"`
}
type Point struct {
	At       time.Time `json:"at"`
	PH       *float64  `json:"ph"`
	EC       *float64  `json:"ec"`
	Water    *float64  `json:"water"`
	Air      *float64  `json:"air"`
	Humidity *float64  `json:"humidity"`
}
type Outlet struct {
	ID                  int    `json:"id"`
	Pin                 int    `json:"pin"`
	Board               string `json:"board"`
	Contact             string `json:"contact"`
	OnLevel             string `json:"onLevel"`
	Requested           bool   `json:"requested"`
	Acknowledged        *bool  `json:"acknowledged"`
	ControllerCommanded bool   `json:"controllerCommanded"`
	PhysicalState       string `json:"physicalState"` // always unverified; not relay feedback
	RemainingMs         int64  `json:"remainingMs"`
}
type Link struct {
	State        string     `json:"state"`
	AwaitingAck  bool       `json:"awaitingAck"`
	AckKnown     bool       `json:"ackKnown"`
	LastAckAt    *time.Time `json:"lastAckAt"`
	AckTimeoutMs int        `json:"ackTimeoutMs"`
	WatchdogMs   int        `json:"watchdogMs"`
}
type Dosing struct {
	Journal DoseJournal   `json:"journal"`
	Preview DosingPreview `json:"preview"`
	Enabled bool          `json:"enabled"`
	Reason  string        `json:"reason"`
}
type Event struct {
	ID      uint64    `json:"id"`
	At      time.Time `json:"at"`
	Level   string    `json:"level"`
	Kind    string    `json:"kind"`
	Message string    `json:"message"`
}
type Scenario struct {
	ID          string `json:"id"`
	Name        string `json:"name"`
	Description string `json:"description"`
}
type Snapshot struct {
	Climate           ClimateDemand `json:"climate"`
	Mode              string        `json:"mode"`
	HardwareConnected bool          `json:"hardwareConnected"`
	InstanceID        string        `json:"instanceId"`
	Revision          uint64        `json:"revision"`
	ServerNow         time.Time     `json:"serverNow"`
	Dosing            Dosing        `json:"dosing"`
	Link              Link          `json:"link"`
	Scenario          string        `json:"scenario"`
	Scenarios         []Scenario    `json:"scenarios"`
	Readings          []Reading     `json:"readings"`
	History           []Point       `json:"history"`
	Outlets           []Outlet      `json:"outlets"`
	Events            []Event       `json:"events"`
}
type Command struct {
	RequestID string `json:"requestId"`
	Action    string `json:"action"`
	OutletID  int    `json:"outletId,omitempty"`
}
type Receipt struct {
	RequestID  string    `json:"requestId"`
	Status     string    `json:"status"` // accepted means API acceptance, not Uno acknowledgment
	Action     string    `json:"action"`
	OutletID   int       `json:"outletId"`
	DurationMs int       `json:"durationMs"`
	AcceptedAt time.Time `json:"acceptedAt"`
}
type Error struct {
	Code, Message string
	Status        int
}

func (e *Error) Error() string { return e.Message }

var scenarios = []Scenario{
	{"dosing_low", "Low pH and EC", "Fresh pH 5.3 calls for attention. Synthetic EC 1050 recommends nutrients."},
	{"dosing_high_ph", "High pH", "Fresh pH 6.5 recommends pH Down on pump 3."},
	{"dosing_unknown_units", "Low EC, units unconfirmed", "Nutrient advice is withheld even though the simulated EC number is low."},

	{"climate_missing_water", "Missing water temperature", "Heat demand clears. Fresh hot air still requests the fan."},
	{"climate_stale_water", "Stale water temperature", "An old 17 °C water reading cannot request heat. Fresh hot air still requests the fan."},
	{"climate_cold", "Cold water", "Fresh 17 °C water requests heat."},
	{"climate_both", "Cold water and hot air", "Both appliances request power. Choose one to test on the simulated link."},
	{"climate_hot", "Hot air", "Fresh 28 °C air requests the fan."},
	{"climate_missing_air", "Missing air temperature", "Air temperature demand clears. Fresh 80% humidity still requests the fan."},
	{"climate_stale_humidity", "Stale humidity", "An old 80% reading cannot request the fan. Fresh 17 °C water can request heat."},

	{"normal", "Healthy readings", "Synthetic sensor readings and a responsive simulated controller."},
	{"sensor_missing", "Disconnect pH sensor", "The latest pH attempt is missing; no previous value is substituted."},
	{"sensor_stale", "Freeze sensor readings", "All readings are older than ten seconds. Their ages keep increasing."},
	{"lost_ack", "Drop acknowledgments", "The Uno accepts requests, but replies are lost. The sender faults and requests OFF."},
	{"link_loss", "Break the command link", "Commands and replies stop. The Uno independently expires its 1.5-second lease."},
	{"controller_reset", "Reset the Uno", "Clear controller intent and its session. Reconnect explicitly; no ON is restored."},
}

// Independently verified against the C++ shared map by a Go acceptance test.
var outletMap = []Outlet{
	{ID: 1, Pin: 11, Board: "SSR · CH2", Contact: "Solid state", OnLevel: "LOW"},
	{ID: 2, Pin: 8, Board: "Mechanical · IN1", Contact: "COM–NC", OnLevel: "HIGH"},
	{ID: 3, Pin: 10, Board: "SSR · CH1", Contact: "Solid state", OnLevel: "LOW"},
	{ID: 4, Pin: 9, Board: "Mechanical · IN2", Contact: "COM–NO", OnLevel: "LOW"},
}
