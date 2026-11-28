package main

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"time"
)

// Keep the live allowlist independent from the private report schema. Null
// identifies a missing reading. EC keeps the circuit's reported units.
type liveReadings struct {
	AirTemperatureC     *float64 `json:"airTemperatureC"`
	RelativeHumidityPct *float64 `json:"relativeHumidityPct"`
	WaterTemperatureC   *float64 `json:"waterTemperatureC"`
	PH                  *float64 `json:"ph"`
	ECCircuitUnits      *float64 `json:"ecCircuitUnits"`
}

type liveSnapshot struct {
	Mode      string        `json:"mode"`
	Status    string        `json:"status"`
	UpdatedAt *time.Time    `json:"updatedAt"`
	Readings  *liveReadings `json:"readings"`
}

type liveTelemetry struct {
	url    string
	client *http.Client
}

func newLiveTelemetry(port int) *liveTelemetry {
	return &liveTelemetry{
		url: fmt.Sprintf("http://127.0.0.1:%d/api/v1/telemetry", port),
		client: &http.Client{
			Transport: &http.Transport{IdleConnTimeout: 30 * time.Second},
			Timeout:   2 * time.Second,
			CheckRedirect: func(*http.Request, []*http.Request) error {
				return http.ErrUseLastResponse
			},
		},
	}
}

func (source *liveTelemetry) snapshot(ctx context.Context) liveSnapshot {
	snapshot := liveSnapshot{Mode: "live", Status: "unavailable"}
	// The destination and path come from local startup configuration.
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, source.url, nil)
	if err != nil {
		return snapshot
	}
	resp, err := source.client.Do(req)
	if err != nil {
		return snapshot
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return snapshot
	}
	var view struct {
		Status     string     `json:"status"`
		ReceivedAt *time.Time `json:"receivedAt"`
		Report     *struct {
			Source   string                     `json:"source"`
			Readings map[string]json.RawMessage `json:"readings"`
		} `json:"report"`
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 4096)).Decode(&view); err != nil {
		return snapshot
	}
	if view.Status == "waiting" {
		snapshot.Status = "waiting"
		return snapshot
	}
	// The receiver owns the freshness threshold. Fixtures never appear on the live page.
	if view.Report == nil || view.Report.Source != "esp32" || view.ReceivedAt == nil || view.ReceivedAt.IsZero() {
		return snapshot
	}
	if view.Status == "stale" {
		snapshot.Status = "stale"
		snapshot.UpdatedAt = view.ReceivedAt
		return snapshot
	}
	if view.Status != "current" {
		return snapshot
	}
	readings := &liveReadings{}
	for key, field := range map[string]**float64{
		"air": &readings.AirTemperatureC, "humidity": &readings.RelativeHumidityPct,
		"water": &readings.WaterTemperatureC, "ph": &readings.PH, "ec": &readings.ECCircuitUnits,
	} {
		if err := json.Unmarshal(view.Report.Readings[key], field); err != nil {
			return snapshot
		}
	}
	return liveSnapshot{Mode: "live", Status: "current", UpdatedAt: view.ReceivedAt, Readings: readings}
}
