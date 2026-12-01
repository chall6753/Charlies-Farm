package main

import (
	"math"
	"time"
)

// This DTO is the public allowlist. Keep it independent of the operator,
// telemetry receiver, camera, and dosing types.
type publicReadings struct {
	AirTemperatureC     float64 `json:"airTemperatureC"`
	RelativeHumidityPct float64 `json:"relativeHumidityPct"`
	WaterTemperatureC   float64 `json:"waterTemperatureC"`
	PH                  float64 `json:"ph"`
	ECMicrosiemensCm    int     `json:"ecMicrosiemensCm"`
}

type publicSample struct {
	At       time.Time      `json:"at"`
	Readings publicReadings `json:"readings"`
}

type publicSnapshot struct {
	Mode      string         `json:"mode"`
	UpdatedAt time.Time      `json:"updatedAt"`
	Readings  publicReadings `json:"readings"`
	History   []publicSample `json:"history"`
}

func simulatedSnapshot(now time.Time) publicSnapshot {
	latest := now.UTC().Truncate(15 * time.Minute)
	history := make([]publicSample, 25)
	for i := range history {
		at := latest.Add(time.Duration(i-len(history)+1) * time.Hour)
		history[i] = publicSample{At: at, Readings: demoReadings(at)}
	}
	return publicSnapshot{Mode: "simulation", UpdatedAt: latest, Readings: history[len(history)-1].Readings, History: history}
}

func demoReadings(at time.Time) publicReadings {
	// Deterministic daily curves make refreshes and trend selection repeatable.
	cycle := 2 * math.Pi * float64(at.Hour()*60+at.Minute()) / (24 * 60)
	round := func(value, places float64) float64 { return math.Round(value*places) / places }
	return publicReadings{
		AirTemperatureC:     round(23.6+2.1*math.Sin(cycle-0.8)+0.28*math.Cos(3*cycle), 10),
		RelativeHumidityPct: round(61-5.4*math.Sin(cycle-0.7)+0.8*math.Cos(2*cycle), 10),
		WaterTemperatureC:   round(21.3+0.75*math.Sin(cycle-1.4), 10),
		PH:                  round(5.86+0.15*math.Sin(cycle+0.25), 100),
		ECMicrosiemensCm:    int(math.Round(1280 + 89*math.Cos(cycle-0.4))),
	}
}
