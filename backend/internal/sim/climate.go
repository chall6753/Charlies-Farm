package sim

import "time"

// ClimateDemand mirrors the ESP32 host-tested example policy. It never controls outlets.
type ClimateDemand struct {
	Heater            bool `json:"heater"`
	Fan               bool `json:"fan"`
	FanForTemperature bool `json:"fanForTemperature"`
	FanForHumidity    bool `json:"fanForHumidity"`
}

func climateValue(r Reading, now time.Time, min, max float64) (float64, bool) {
	if r.Quality != "valid" || r.Value == nil || r.SampledAt == nil {
		return 0, false
	}
	age := now.Sub(*r.SampledAt)
	v := *r.Value
	return v, age >= 0 && age <= 10*time.Second && v >= min && v <= max
}

func (e *Engine) updateClimate(now time.Time) {
	previous := e.climate
	next := ClimateDemand{}
	for _, r := range e.readings {
		switch r.ID {
		case "water":
			if v, valid := climateValue(r, now, -40, 125); valid {
				next.Heater = v <= 18 || previous.Heater && v < 20
			}
		case "air":
			if v, valid := climateValue(r, now, -40, 125); valid {
				next.FanForTemperature = v >= 26 || previous.FanForTemperature && v > 24
			}
		case "humidity":
			if v, valid := climateValue(r, now, 0, 100); valid {
				next.FanForHumidity = v >= 75 || previous.FanForHumidity && v > 65
			}
		}
	}
	next.Fan = next.FanForTemperature || next.FanForHumidity
	e.climate = next
}
