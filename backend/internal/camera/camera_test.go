package camera

import (
	"bytes"
	"context"
	"image"
	"image/jpeg"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func TestDailyCaptureAndArchive(t *testing.T) {
	var picture bytes.Buffer
	if err := jpeg.Encode(&picture, image.NewRGBA(image.Rect(0, 0, 4, 4)), nil); err != nil {
		t.Fatal(err)
	}
	requests := 0
	client := &http.Client{Transport: snapshotTransport(func(r *http.Request) (*http.Response, error) {
		requests++
		query := r.URL.Query()
		if r.URL.Path != "/cgi-bin/api.cgi" || query.Get("cmd") != "Snap" || query.Get("channel") != "0" ||
			query.Get("user") != "grow" || query.Get("password") != "a&b+#" || query.Get("rs") == "" {
			t.Error("unexpected snapshot request")
		}
		var body io.Reader = bytes.NewReader(picture.Bytes())
		if requests == 1 {
			body = strings.NewReader("camera starting up")
		}
		return &http.Response{StatusCode: http.StatusOK, Body: io.NopCloser(body)}, nil
	})}

	config := Capture{
		CameraURL: "http://camera.test", Username: "grow", Password: "a&b+#",
		Directory: t.TempDir(), TimeZone: "America/Denver", WindowStart: "10:00", WindowEnd: "11:00",
	}
	captureAt := time.Date(2026, 11, 21, 17, 0, 0, 0, time.UTC)
	for _, step := range []struct {
		offset time.Duration
		saved  bool
		failed bool
	}{
		{-time.Minute, false, false},
		{time.Hour, false, false},
		{0, false, true},
		{5 * time.Minute, true, false},
		{10 * time.Minute, false, false},
		{24 * time.Hour, true, false},
	} {
		saved, err := config.saveDaily(context.Background(), captureAt.Add(step.offset), client)
		if saved != step.saved || (err != nil) != step.failed {
			t.Fatalf("capture at offset %s: saved=%v, error=%v", step.offset, saved, err)
		}
	}
	if requests != 3 {
		t.Fatalf("expected only two captures and one failed attempt, got %d requests", requests)
	}

	archive := Archive{Directory: config.Directory}
	list := httptest.NewRecorder()
	archive.ServeHTTP(list, httptest.NewRequest(http.MethodGet, "/api/camera", nil))
	if list.Code != http.StatusOK || list.Body.String() != "{\"liveEnabled\":false,\"archiveEnabled\":true,\"dates\":[\"2026-11-22\",\"2026-11-21\"]}\n" {
		t.Fatalf("unexpected archive response: %d %s", list.Code, list.Body)
	}
	download := httptest.NewRecorder()
	archive.ServeHTTP(download, httptest.NewRequest(http.MethodGet, "/api/camera/2026-11-21.jpg", nil))
	if download.Code != http.StatusOK || !bytes.Equal(download.Body.Bytes(), picture.Bytes()) {
		t.Fatal("the archive did not serve the original JPEG")
	}
}

type snapshotTransport func(*http.Request) (*http.Response, error)

func (fn snapshotTransport) RoundTrip(r *http.Request) (*http.Response, error) {
	return fn(r)
}
