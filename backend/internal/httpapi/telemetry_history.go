package httpapi

import (
	"bufio"
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"sync"
	"time"
)

const telemetryHistoryWindow = 24 * time.Hour

type telemetrySample struct {
	At       time.Time           `json:"at"`
	Readings map[string]*float64 `json:"readings"`
}

type telemetryHistory struct {
	mu        sync.Mutex
	directory string
	samples   []telemetrySample
}

func NewTelemetry(historyDirectory string, now time.Time) (*Telemetry, error) {
	if historyDirectory == "" {
		return &Telemetry{}, nil
	}
	if err := os.MkdirAll(historyDirectory, 0700); err != nil {
		return nil, err
	}
	history := &telemetryHistory{directory: historyDirectory}
	now = now.UTC()
	for _, day := range []time.Time{now.Add(-telemetryHistoryWindow), now} {
		if err := history.load(day); err != nil {
			return nil, err
		}
	}
	history.prune(now)
	return &Telemetry{history: history}, nil
}

func (h *telemetryHistory) path(at time.Time) string {
	return filepath.Join(h.directory, at.UTC().Format("2006-01-02")+".jsonl")
}

func (h *telemetryHistory) load(day time.Time) error {
	file, err := os.Open(h.path(day))
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return err
	}
	defer file.Close()
	lines := bufio.NewScanner(file)
	for lines.Scan() {
		var sample telemetrySample
		// A process or power failure can leave a partial record. Each new
		// append starts on a fresh line so valid records after it survive.
		if json.Unmarshal(lines.Bytes(), &sample) == nil &&
			sample.At.UTC().Format("2006-01-02") == day.Format("2006-01-02") &&
			(DeviceReport{Source: "esp32", Readings: sample.Readings}).valid() &&
			h.nextMinute(sample.At) {
			h.samples = append(h.samples, sample)
		}
	}
	return lines.Err()
}

func (h *telemetryHistory) nextMinute(at time.Time) bool {
	return len(h.samples) == 0 || at.Truncate(time.Minute).After(h.samples[len(h.samples)-1].At.Truncate(time.Minute))
}

// Keep the query window in memory. Daily files remain as the on-disk archive.
func (h *telemetryHistory) prune(now time.Time) {
	oldest := now.Add(-telemetryHistoryWindow)
	for len(h.samples) > 0 && h.samples[0].At.Before(oldest) {
		h.samples = h.samples[1:]
	}
}

func (h *telemetryHistory) save(at time.Time, report DeviceReport) error {
	h.mu.Lock()
	defer h.mu.Unlock()
	if !h.nextMinute(at) {
		return nil
	}
	sample := telemetrySample{At: at, Readings: report.Readings}
	data, err := json.Marshal(sample)
	if err != nil {
		return err
	}
	file, err := os.OpenFile(h.path(at), os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0600)
	if err != nil {
		return err
	}
	record := append(append([]byte{'\n'}, data...), '\n')
	n, err := file.Write(record)
	if err == nil && n != len(record) {
		err = io.ErrShortWrite
	}
	if err == nil {
		err = file.Sync()
	}
	if err = errors.Join(err, file.Close()); err != nil {
		return err
	}
	h.samples = append(h.samples, sample)
	h.prune(at)
	return nil
}

func (h *telemetryHistory) view(now time.Time) []telemetrySample {
	h.mu.Lock()
	defer h.mu.Unlock()
	h.prune(now)
	return append([]telemetrySample{}, h.samples...)
}
