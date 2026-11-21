package sim

import "time"

// DosingPreview is advisory. The simulator has no pump executor.
type DosingPreview struct {
	Ph             string `json:"ph"`
	Nutrients      bool   `json:"nutrients"`
	PhReason       string `json:"phReason"`
	NutrientReason string `json:"nutrientReason"`
}

// Mirror the ESP32 thresholds. Unit confirmation applies only to synthetic EC.
func dosingPreview(readings []Reading, now time.Time, ecUnitsConfirmed bool) DosingPreview {
	result := DosingPreview{Ph: "none", PhReason: "invalid-sensor", NutrientReason: "invalid-sensor"}
	var ec float64
	var ecValid, waterValid bool
	for _, r := range readings {
		switch r.ID {
		case "ph":
			if v, ok := freshValue(r, now, 0, 14); ok {
				switch {
				case v <= 5.5:
					result.Ph, result.PhReason = "raise-pH", "threshold-crossed"
				case v >= 6.3:
					result.Ph, result.PhReason = "lower-pH", "threshold-crossed"
				default:
					result.PhReason = "in-range"
				}
			}
		case "ec":
			ec, ecValid = freshValue(r, now, 0, 1e9)
		case "water":
			_, waterValid = freshValue(r, now, -200, 850)
		}
	}
	if ecValid && waterValid {
		switch {
		case !ecUnitsConfirmed:
			result.NutrientReason = "EC-units-unconfirmed"
		case ec < 1200:
			result.Nutrients, result.NutrientReason = true, "threshold-crossed"
		default:
			result.NutrientReason = "in-range"
		}
	}
	return result
}
