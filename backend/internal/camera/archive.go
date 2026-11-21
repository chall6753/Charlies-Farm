package camera

import (
	"encoding/json"
	"net/http"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

const DateFormat = "2006-01-02"

type Archive struct {
	Directory   string
	LiveEnabled bool
}

func validDate(date string) bool {
	_, err := time.Parse(DateFormat, date)
	return err == nil
}

func (a Archive) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet && r.Method != http.MethodHead {
		w.Header().Set("Allow", "GET, HEAD")
		http.Error(w, "Use GET or HEAD.", http.StatusMethodNotAllowed)
		return
	}
	w.Header().Set("Cache-Control", "no-store")
	if r.URL.Path == "/api/camera" {
		dates := []string{}
		if a.Directory != "" {
			entries, err := os.ReadDir(a.Directory)
			if err != nil && !os.IsNotExist(err) {
				http.Error(w, "Photo archive unavailable.", http.StatusServiceUnavailable)
				return
			}
			for _, entry := range entries {
				name := entry.Name()
				if entry.Type().IsRegular() && strings.HasSuffix(name, ".jpg") {
					date := strings.TrimSuffix(name, ".jpg")
					if validDate(date) {
						dates = append(dates, date)
					}
				}
			}
		}
		sort.Sort(sort.Reverse(sort.StringSlice(dates)))
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(struct {
			LiveEnabled    bool     `json:"liveEnabled"`
			ArchiveEnabled bool     `json:"archiveEnabled"`
			Dates          []string `json:"dates"`
		}{a.LiveEnabled, a.Directory != "", dates})
		return
	}

	name := strings.TrimPrefix(r.URL.Path, "/api/camera/")
	if a.Directory == "" || !strings.HasSuffix(name, ".jpg") || !validDate(strings.TrimSuffix(name, ".jpg")) {
		http.NotFound(w, r)
		return
	}
	photo := filepath.Join(a.Directory, name)
	info, err := os.Lstat(photo)
	if err != nil || !info.Mode().IsRegular() {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "image/jpeg")
	http.ServeFile(w, r, photo)
}
