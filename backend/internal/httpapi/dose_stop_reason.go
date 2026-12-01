package httpapi

import (
	"crypto/hmac"
	"strings"
)

// Accept only an enumerated reason bound to this exact authenticated status poll.
var doseStopLabels = map[string]string{
	"manual-stop":         "Operator stopped dosing over USB",
	"dashboard-pause":     "Operator paused automation from the dashboard",
	"startup":             "Controller started with dosing disarmed",
	"operating-condition": "A required operating condition was lost",
	"uno-link":            "Uno outlet link or acknowledgment lost",
	"automation-paused":   "Outlet automation stopped",
	"sensor-bus":          "Sensor bus unavailable",
	"flow-switch":         "Circulation switch reported unsafe",
	"level-switch":        "Reservoir level switch reported unsafe",
	"ph-response":         "pH fell by less than 0.02 after the mixing interval",
	"pump-preflight":      "Pump readiness check failed",
	"delivery-timeout":    "Pump delivery exceeded 15 seconds",
	"water-reading":       "A required water reading became unavailable during delivery",
	"pump-reply":          "Pump command or status reply failed",
	"pump-status":         "Pump delivery status could not be confirmed",
	"pump-write":          "Pump command write failed",
	"partial-pair":        "EC became unavailable before the second nutrient pump started",
	"journal":             "Dose journal unavailable or write failed",
}

func verifiedDoseStop(key, poll, header string) string {
	code, _, ok := strings.Cut(header, "|")
	label, known := doseStopLabels[code]
	if !ok || !known {
		return ""
	}
	expected := signedOutletMessage(key, "dose-stop-v1", poll+"|"+code)
	if !hmac.Equal([]byte(poll+"|"+header), []byte(expected)) {
		return ""
	}
	return label
}
