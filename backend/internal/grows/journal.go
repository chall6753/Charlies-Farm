// Package grows stores the operator's planting journal independently of automation.
// Row 1 is at the back of the tent. Positions run left to right, starting at 1.
package grows

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
	_ "time/tzdata"
	"unicode"
	"unicode/utf8"
)

const File = "grow-tracker.json"

var mountain = func() *time.Location {
	z, err := time.LoadLocation("America/Denver")
	if err != nil {
		panic(err)
	}
	return z
}()

func day(t time.Time) string { return t.In(mountain).Format(time.DateOnly) }
func validDate(s string) bool {
	_, err := time.Parse(time.DateOnly, s)
	return err == nil && s >= "2000-01-01"
}

type Slot struct {
	Row  int `json:"row"`
	Hole int `json:"hole"`
}
type Pick struct {
	Date     string  `json:"date"`
	Quantity int     `json:"quantity"`
	Unit     string  `json:"unit"`
	Grams    float64 `json:"grams"`
}
type Plant struct {
	ID int `json:"id"`
	Slot
	Variety string `json:"variety"`
	Planted string `json:"planted"`
	Days    int    `json:"days"`
	Notes   string `json:"notes"`
	Picks   []Pick `json:"picks"`
	Ended   string `json:"ended,omitempty"`
	Reason  string `json:"reason,omitempty"`
}
type Journal struct {
	Version int     `json:"version"`
	LastID  int     `json:"lastId"`
	Rows    []int   `json:"rows"`
	Plants  []Plant `json:"plants"`
}
type Change struct {
	Version int    `json:"version"`
	Action  string `json:"action"`
	Rows    []int  `json:"rows"`
	Slots   []Slot `json:"slots"`
	ID      int    `json:"id"`
	Variety string `json:"variety"`
	Planted string `json:"planted"`
	Days    int    `json:"days"`
	Notes   string `json:"notes"`
	Pick    Pick   `json:"pick"`
	Finish  bool   `json:"finish"`
}

func read(path string) (Journal, error) {
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return Journal{Rows: []int{5, 6, 5}, Plants: []Plant{}}, nil
	}
	if err != nil {
		return Journal{}, err
	}
	var j Journal
	if json.Unmarshal(b, &j) != nil || len(j.Rows) != 3 || j.Plants == nil || j.Version < 1 {
		return Journal{}, errors.New("invalid journal")
	}
	for _, n := range j.Rows {
		if n < 1 || n > 24 {
			return Journal{}, errors.New("invalid row")
		}
	}
	// Older journals assigned consecutive IDs starting at one. Preserve those
	// links and never reuse an ID, even after deleting the last planting.
	if j.LastID == 0 {
		j.LastID = len(j.Plants)
	}
	if j.LastID < 0 {
		return Journal{}, errors.New("invalid last planting ID")
	}
	previous := 0
	for _, p := range j.Plants {
		if p.ID <= previous || p.ID > j.LastID || !validDate(p.Planted) || p.Row < 1 || p.Row > 3 || p.Hole < 1 || (p.Ended == "" && p.Hole > j.Rows[p.Row-1]) {
			return Journal{}, errors.New("invalid planting")
		}
		previous = p.ID
	}
	return j, nil
}

// Save a complete new revision before replacing the last good file.
func (j Journal) save(path string) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".grows-*")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	if err = json.NewEncoder(f).Encode(j); err == nil {
		err = f.Sync()
	}
	if closeErr := f.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return err
	}
	return os.Rename(f.Name(), path)
}

func (j *Journal) plant(id int) *Plant {
	for i := range j.Plants {
		if j.Plants[i].ID == id {
			return &j.Plants[i]
		}
	}
	return nil
}

// Changes are made to a disposable copy. A multi-slot request commits all or none.
func (j *Journal) apply(c Change, today string) error {
	if c.Action == "layout" {
		if len(c.Rows) != 3 {
			return errors.New("Set all three row sizes.")
		}
		for _, n := range c.Rows {
			if n < 1 || n > 24 {
				return errors.New("Rows hold 1 to 24 slots.")
			}
		}
		for _, p := range j.Plants {
			if p.Ended == "" && p.Hole > c.Rows[p.Row-1] {
				return errors.New("Move or finish the plants outside the new layout first.")
			}
		}
		j.Rows = c.Rows
		return nil
	}
	if c.Action == "delete" {
		// An archived planting can share a slot with a newer crop.
		i := slices.IndexFunc(j.Plants, func(p Plant) bool { return p.ID == c.ID })
		if i < 0 {
			return errors.New("Select an existing planting.")
		}
		j.Plants = slices.Delete(j.Plants, i, i+1)
		return nil
	}
	p := j.plant(c.ID)
	if c.Action != "plant" && (p == nil || p.Ended != "") {
		return errors.New("Select an active planting.")
	}
	switch c.Action {
	case "plant", "edit":
		name := strings.TrimSpace(c.Variety)
		if name == "" || utf8.RuneCountInString(name) > 48 || strings.IndexFunc(name, unicode.IsControl) >= 0 || utf8.RuneCountInString(c.Notes) > 500 {
			return errors.New("Enter a variety of up to 48 characters and notes of up to 500 characters.")
		}
		if !validDate(c.Planted) || c.Planted > today || c.Days < 1 || c.Days > 730 {
			return errors.New("Check planting date and days to harvest.")
		}
		if len(c.Slots) == 0 || (c.Action == "edit" && len(c.Slots) != 1) {
			return errors.New("Select the planting slots.")
		}
		if c.Action == "plant" {
			p = nil
		}
		for _, s := range c.Slots {
			if s.Row < 1 || s.Row > 3 || s.Hole < 1 || s.Hole > j.Rows[s.Row-1] {
				return errors.New("Choose a slot on the map.")
			}
			for _, other := range j.Plants {
				if s == other.Slot && (p == nil || p.ID != other.ID) && (other.Ended == "" || other.Ended > c.Planted) {
					return fmt.Errorf("Row %d slot %d was occupied for those dates.", s.Row, s.Hole)
				}
			}
			entry := Plant{Slot: s, Variety: name, Planted: c.Planted, Days: c.Days, Notes: strings.TrimSpace(c.Notes), Picks: []Pick{}}
			if p == nil {
				j.LastID++
				entry.ID = j.LastID
				j.Plants = append(j.Plants, entry)
			} else {
				if len(p.Picks) > 0 && p.Picks[0].Date < c.Planted {
					return errors.New("Planting must precede the first harvest.")
				}
				entry.ID = p.ID
				entry.Picks = p.Picks
				*p = entry
			}
		}
	case "harvest", "remove":
		h := c.Pick
		if !validDate(h.Date) || h.Date < p.Planted || h.Date > today || (len(p.Picks) > 0 && h.Date < p.Picks[len(p.Picks)-1].Date) {
			return errors.New("Check the date against planting, previous harvests and today.")
		}
		if c.Action == "harvest" {
			if h.Quantity < 1 || h.Quantity > 10000 || (h.Unit != "heads" && h.Unit != "leaves" && h.Unit != "bunches") || h.Grams < 0 || h.Grams > 100000 {
				return errors.New("Enter a quantity, unit and optional weight in grams.")
			}
			p.Picks = append(p.Picks, h)
		}
		if c.Finish || c.Action == "remove" {
			p.Ended = h.Date
			p.Reason = c.Action
		}
	default:
		return errors.New("Unknown journal action.")
	}
	return nil
}

// PublicPlant is the full visitor allowlist. Never serialize a journal entry.
type PublicPlant struct {
	Variety string `json:"variety"`
	Planted string `json:"planted"`
	AgeDays int    `json:"ageDays"`
	Harvest string `json:"harvest"`
}

// PublicMap preserves empty slots as null. Compute calendar days in the farm's
// time zone, using date-only arithmetic to avoid DST and visitor clock drift.
func PublicMap(dir string, now time.Time) [][]*PublicPlant {
	if dir == "" {
		return nil
	}
	j, err := read(filepath.Join(dir, File))
	if err != nil || j.Version == 0 {
		return nil
	}
	today, _ := time.Parse(time.DateOnly, day(now))
	rows := make([][]*PublicPlant, len(j.Rows))
	for i, size := range j.Rows {
		rows[i] = make([]*PublicPlant, size)
	}
	for _, p := range j.Plants {
		if p.Ended == "" {
			planted, err := time.Parse(time.DateOnly, p.Planted)
			if err != nil || planted.After(today) || p.Days < 1 || p.Days > 730 {
				return nil
			}
			rows[p.Row-1][p.Hole-1] = &PublicPlant{
				Variety: p.Variety,
				Planted: p.Planted,
				AgeDays: int(today.Sub(planted) / (24 * time.Hour)),
				Harvest: planted.AddDate(0, 0, p.Days).Format(time.DateOnly),
			}
		}
	}
	return rows
}
