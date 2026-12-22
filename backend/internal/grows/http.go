// The tracker is mounted only on the operator server. Never attach it to the
// device listener. A revision check protects edits from other tabs or phones.
package grows

import (
	"bufio"
	"bytes"
	"charlies-farm/simulator/internal/camera"
	"encoding/json"
	"errors"
	"io"
	"mime"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

const Path = "/api/v1/grows"

type Store struct {
	Directory, Photos string
	mu                sync.Mutex
}

func (s *Store) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("X-Content-Type-Options", "nosniff")
	if s.Directory == "" {
		http.Error(w, "Set up farm history to save plantings.", 503)
		return
	}
	if r.Method != "GET" && r.Method != "POST" {
		http.Error(w, "Use GET or POST.", 405)
		return
	}
	var c Change
	if r.Method == "POST" {
		kind, _, _ := mime.ParseMediaType(r.Header.Get("Content-Type"))
		if r.Header.Get("Origin") != "http://"+r.Host || r.Header.Get("X-Farm-Local") != "grow-tracker" || kind != "application/json" {
			http.Error(w, "Use the farm dashboard.", 403)
			return
		}
		dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 16384))
		dec.DisallowUnknownFields()
		if dec.Decode(&c) != nil || dec.Decode(new(any)) != io.EOF {
			http.Error(w, "Invalid journal entry.", 400)
			return
		}
	}
	today := day(time.Now())
	j, status, msg := s.transact(r.Method, c, today)
	if msg != "" {
		http.Error(w, msg, status)
		return
	}
	if r.Method == "GET" && r.URL.RawQuery != "" {
		id, _ := strconv.Atoi(r.URL.Query().Get("id"))
		p := j.plant(id)
		if p == nil {
			http.NotFound(w, r)
			return
		}
		end := p.Ended
		if end == "" {
			end = today
		}
		if d := r.URL.Query().Get("photo"); d != "" {
			if !validDate(d) || d < p.Planted || d > end {
				http.NotFound(w, r)
				return
			}
			// Only permit a regular date-named JPEG within this planting's lifetime.
			copy := r.Clone(r.Context())
			copy.URL.Path = "/api/camera/" + d + ".jpg"
			copy.URL.RawQuery = ""
			camera.Archive{Directory: s.Photos}.ServeHTTP(w, copy)
			return
		}
		data, err := s.timeline(r, p.Planted, end)
		if err != nil {
			http.Error(w, "Unable to read the grow archive.", 503)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(data)
		return
	}
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(struct {
		Journal
		Today string `json:"today"`
	}{j, today})
}

func (s *Store) transact(method string, c Change, today string) (Journal, int, string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	path := filepath.Join(s.Directory, File)
	j, err := read(path)
	if err != nil {
		return j, 503, "Cannot read the grow journal. No changes made."
	}
	if method == "POST" {
		if c.Version != j.Version {
			return j, 409, "This map changed on another device. Reload before saving."
		}
		if err = j.apply(c, today); err != nil {
			return j, 400, err.Error()
		}
		j.Version++
		if err = j.save(path); err != nil {
			return j, 503, "Could not save the grow journal."
		}
	}
	return j, 200, ""
}

type stat struct {
	Min float64 `json:"min"`
	Max float64 `json:"max"`
	Avg float64 `json:"avg"`
	N   int     `json:"n"`
}
type archive struct {
	Dates []string                   `json:"dates"`
	Days  map[string]map[string]stat `json:"days"`
}

// UTC telemetry files span Mountain calendar days. Aggregate only recorded
// values in the planting window, including the planting and final harvest day.
func (s *Store) timeline(r *http.Request, first, last string) (archive, error) {
	a := archive{[]string{}, map[string]map[string]stat{}}
	if s.Photos != "" {
		files, err := os.ReadDir(s.Photos)
		if err != nil && !errors.Is(err, os.ErrNotExist) {
			return a, err
		}
		for _, f := range files {
			d, ok := strings.CutSuffix(f.Name(), ".jpg")
			if ok && f.Type().IsRegular() && validDate(d) && d >= first && d <= last {
				a.Dates = append(a.Dates, d)
			}
		}
	}
	files, err := os.ReadDir(s.Directory)
	if err != nil {
		return a, err
	}
	until, _ := time.Parse(time.DateOnly, last)
	extra := until.AddDate(0, 0, 1).Format(time.DateOnly)
	for _, f := range files {
		d, ok := strings.CutSuffix(f.Name(), ".jsonl")
		if !ok || !f.Type().IsRegular() || !validDate(d) || d < first || d > extra {
			continue
		}
		if err := r.Context().Err(); err != nil {
			return a, err
		}
		file, err := os.Open(filepath.Join(s.Directory, f.Name()))
		if err != nil {
			return a, err
		}
		scan := bufio.NewScanner(file)
		for scan.Scan() {
			if len(bytes.TrimSpace(scan.Bytes())) == 0 {
				continue
			}
			var sample struct {
				At       time.Time
				Readings map[string]*float64
			}
			if json.Unmarshal(scan.Bytes(), &sample) != nil || sample.At.UTC().Format(time.DateOnly) != d {
				continue
			}
			local := day(sample.At)
			if local < first || local > last {
				continue
			}
			for _, key := range []string{"ph", "ec", "water", "air", "humidity"} {
				v := sample.Readings[key]
				if v == nil {
					continue
				}
				if a.Days[local] == nil {
					a.Days[local] = map[string]stat{}
				}
				m := a.Days[local][key]
				if m.N == 0 || *v < m.Min {
					m.Min = *v
				}
				if m.N == 0 || *v > m.Max {
					m.Max = *v
				}
				m.N++
				m.Avg += (*v - m.Avg) / float64(m.N)
				a.Days[local][key] = m
			}
		}
		file.Close()
		if err := scan.Err(); err != nil {
			return a, err
		}
	}
	return a, nil
}
