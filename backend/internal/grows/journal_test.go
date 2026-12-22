package grows

import (
	"bytes"
	"encoding/json"
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestJournal(t *testing.T) {
	dir := t.TempDir()
	store := &Store{Directory: dir, Photos: t.TempDir()}
	call := func(method, path string, c Change, want int, local bool) []byte {
		t.Helper()
		b, _ := json.Marshal(c)
		r := httptest.NewRequest(method, "http://localhost"+Path+path, bytes.NewReader(b))
		if local {
			r.Header.Set("Origin", "http://localhost")
			r.Header.Set("Content-Type", "application/json")
			r.Header.Set("X-Farm-Local", "grow-tracker")
		}
		w := httptest.NewRecorder()
		store.ServeHTTP(w, r)
		if w.Code != want {
			t.Fatalf("want %d got %d %s", want, w.Code, w.Body)
		}
		return w.Body.Bytes()
	}
	raw := call("GET", "", Change{}, 200, false)
	if !bytes.Contains(raw, []byte(`"rows":[5,6,5]`)) {
		t.Fatal(string(raw))
	}
	c := Change{Action: "plant", Slots: []Slot{{1, 1}, {2, 6}, {3, 4}}, Variety: "Butter lettuce", Planted: "2025-03-09", Days: 40, Notes: "private"}
	call("POST", "", c, 403, false)
	call("POST", "", c, 200, true)
	call("POST", "", c, 409, true)
	c.Version = 1
	c.Slots = []Slot{{1, 3}, {2, 6}}
	call("POST", "", c, 400, true)
	call("POST", "", Change{Action: "layout", Version: 1, Rows: []int{5, 5, 5}}, 400, true)
	// Just before midnight in Denver on the spring-forward day.
	now := time.Date(2025, 3, 10, 5, 59, 0, 0, time.UTC)
	rows := PublicMap(dir, now)
	if len(rows) != 3 || len(rows[0]) != 5 || len(rows[1]) != 6 || len(rows[2]) != 5 ||
		rows[0][0].Variety != c.Variety || rows[0][1] != nil || rows[1][5].Variety != c.Variety {
		t.Fatalf("projection: %v", rows)
	}
	out, _ := json.Marshal(rows[2][3])
	if string(out) != `{"variety":"Butter lettuce","planted":"2025-03-09","ageDays":0,"harvest":"2025-04-18"}` {
		t.Fatalf("unexpected public fields: %s", out)
	}
	now = now.Add(time.Minute)
	if PublicMap(dir, now)[2][3].AgeDays != 1 {
		t.Fatal("age did not advance at farm midnight")
	}
	h := Change{Action: "harvest", Version: 1, ID: 1, Pick: Pick{"2025-03-09", 4, "leaves", 31.5}}
	call("POST", "", h, 200, true)
	if PublicMap(dir, now)[0][0] == nil {
		t.Fatal("partial harvest cleared slot")
	}
	h.Version++
	h.Finish = true
	h.Pick.Date = "2025-03-10"
	call("POST", "", h, 200, true)
	if PublicMap(dir, now)[0][0] != nil {
		t.Fatal("final harvest still public")
	}
	c.Version = 3
	c.Slots = []Slot{{1, 1}}
	call("POST", "", c, 400, true)
	c.Planted = "2025-03-10"
	call("POST", "", c, 200, true)
	store = &Store{Directory: dir, Photos: store.Photos}
	j, err := read(filepath.Join(dir, File))
	if err != nil || len(j.Plants) != 4 || len(j.Plants[0].Picks) != 2 || j.Plants[0].Picks[0].Grams != 31.5 {
		t.Fatal("journal not preserved")
	}
	// The first UTC timestamp belongs to the previous Mountain day.
	lines := `{"at":"2025-03-09T06:59:00Z","readings":{"ph":2}}
{"at":"2025-03-09T07:00:00Z","readings":{"ph":6,"water":null}}
{"at":"2025-03-09T12:00:00Z","readings":{"ph":7,"water":20}}
{"truncated"`
	if err := os.WriteFile(filepath.Join(dir, "2025-03-09.jsonl"), []byte(lines), 0600); err != nil {
		t.Fatal(err)
	}
	for _, d := range []string{"2025-03-08", "2025-03-09", "2025-03-11"} {
		if err := os.WriteFile(filepath.Join(store.Photos, d+".jpg"), []byte("fixture"), 0600); err != nil {
			t.Fatal(err)
		}
	}
	var a archive
	b := call("GET", "?id=1", Change{}, 200, false)
	if json.Unmarshal(b, &a) != nil || len(a.Dates) != 1 || len(a.Days) != 1 || a.Days["2025-03-09"]["ph"].Avg != 6.5 || a.Days["2025-03-09"]["water"].N != 1 {
		t.Fatal(string(b))
	}
	call("GET", "?id=1&photo=2025-03-09", Change{}, 200, false)
	call("GET", "?id=1&photo=2025-03-11", Change{}, 404, false)
	call("GET", "?id=1&photo=../file", Change{}, 404, false)

	// Deleting an archived record leaves the new occupant and shared files intact.
	del := Change{Action: "delete", ID: 1, Version: 3}
	call("POST", "", del, 409, true)
	del.Version++
	call("POST", "", del, 403, false)
	call("POST", "", del, 200, true)
	call("GET", "?id=1", Change{}, 404, false)
	call("GET", "?id=1&photo=2025-03-09", Change{}, 404, false)
	call("GET", "?id=2&photo=2025-03-09", Change{}, 200, false)
	call("GET", "?id=4", Change{}, 200, false)
	if PublicMap(dir, now)[0][0] == nil {
		t.Fatal("lost replacement plant")
	}
	del.Version++
	call("POST", "", del, 400, true)
	del.ID = 4
	call("POST", "", del, 200, true)
	if PublicMap(dir, now)[0][0] != nil {
		t.Fatal("deleted plant still public")
	}
	c.Version = 6
	call("POST", "", c, 200, true)
	call("GET", "?id=4", Change{}, 404, false)
	call("GET", "?id=5", Change{}, 200, false)
}

func TestDeleteLastLegacyPlant(t *testing.T) {
	// Old backups have no lastId. A deleted timeline must stay unavailable
	// even after the journal is emptied, reloaded and replanted.
	dir := t.TempDir()
	path := filepath.Join(dir, File)
	legacy := `{"version":7,"rows":[5,6,5],"plants":[{"id":1,"row":1,"hole":1,"planted":"2025-04-01","variety":"Bibb","days":45,"picks":[]}]}`
	if err := os.WriteFile(path, []byte(legacy), 0600); err != nil {
		t.Fatal(err)
	}
	store := &Store{Directory: dir}
	const today = "2025-04-02"
	j, status, msg := store.transact("POST", Change{Action: "delete", ID: 1, Version: 7}, today)
	if status != 200 || len(j.Plants) != 0 || j.Plants == nil {
		t.Fatalf("delete: %+v %s", j, msg)
	}
	c := Change{Action: "plant", Version: 8, Slots: []Slot{{1, 1}}, Planted: today, Variety: "Bibb", Days: 45}
	j, status, msg = store.transact("POST", c, today)
	if status != 200 || j.plant(1) != nil || j.plant(2) == nil {
		t.Fatalf("replant: %+v %s", j, msg)
	}
}
