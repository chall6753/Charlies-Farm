package sim

import "time"

// ClimateDemand mirrors the ESP32 host-tested example policy. Demand is independent of the simulated link acknowledgment.
type ClimateDemand struct {
	HeaterOutlet      int  `json:"heaterOutlet"`
	FanOutlet         int  `json:"fanOutlet"`
	Heater            bool `json:"heater"`
	Fan               bool `json:"fan"`
	FanForTemperature bool `json:"fanForTemperature"`
	FanForHumidity    bool `json:"fanForHumidity"`
}

func (c ClimateDemand) mask() int {
	mask := 0
	if c.Heater {
		mask |= outletBit(c.HeaterOutlet)
	}
	if c.Fan {
		mask |= outletBit(c.FanOutlet)
	}
	return mask
}

func outletBit(id int) int { return 1 << (id - 1) }

func freshValue(r Reading, now time.Time, min, max float64) (float64, bool) {
	if r.Quality != "valid" || r.Value == nil || r.SampledAt == nil {
		return 0, false
	}
	age := now.Sub(*r.SampledAt)
	v := *r.Value
	return v, age >= 0 && age <= 10*time.Second && v >= min && v <= max
}

func (e *Engine) updateClimate(now time.Time) {
	previous := e.climate
	// Virtual appliance assignments for the lab only; physical loads are unassigned.
	next := ClimateDemand{HeaterOutlet: 1, FanOutlet: 4}
	for _, r := range e.readings {
		switch r.ID {
		case "water":
			if v, valid := freshValue(r, now, -40, 125); valid {
				next.Heater = v <= 18 || previous.Heater && v < 20
			}
		case "air":
			if v, valid := freshValue(r, now, -40, 125); valid {
				next.FanForTemperature = v >= 26 || previous.FanForTemperature && v > 24
			}
		case "humidity":
			if v, valid := freshValue(r, now, 0, 100); valid {
				next.FanForHumidity = v >= 75 || previous.FanForHumidity && v > 65
			}
		}
	}
	next.Fan = next.FanForTemperature || next.FanForHumidity
	e.climate = next
	e.climateAllowed &= next.mask()
}

// A test can lose loads as their demand clears. Its original deadline stays
// in force, and restored demand requires another explicit test.
func (e *Engine) reconcileClimate(now time.Time) {
	if !e.climateRun {
		return
	}
	remaining := e.climateAllowed
	if remaining == e.requested {
		return
	}
	if remaining == 0 {
		e.stop(now, "disconnected", "Climate demand cleared. Simulated run stopped; reconnect for another test.")
	} else if e.pending == nil {
		e.requested = remaining
		e.queue("climate reduction", now)
		e.event(now, "info", "climate", "Climate demand cleared for one outlet. The other keeps its original deadline.")
	}
}
