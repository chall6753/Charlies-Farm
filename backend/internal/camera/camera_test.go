package camera

import (
	"bytes"
	"context"
	"image"
	"image/jpeg"
	"io"
	"net/http"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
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
		at := captureAt.Add(step.offset)
		saved, err := config.save(context.Background(), at, false, config.reolinkSnapshot(client, at))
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

func TestTapoManualCaptureUsesDailyArchive(t *testing.T) {
	var picture bytes.Buffer
	if err := jpeg.Encode(&picture, image.NewRGBA(image.Rect(0, 0, 4, 4)), nil); err != nil {
		t.Fatal(err)
	}
	config := Capture{
		Source: "tapo", CameraURL: "rtsp://camera.test:554/stream1", Username: "grow@cam", Password: "a&b+#",
		FFmpegPath: "local-ffmpeg", Directory: t.TempDir(), TimeZone: "America/Denver",
		WindowStart: "10:00", WindowEnd: "11:00",
	}
	calls := 0
	source := func(_ context.Context, endpoint *url.URL, binary string) ([]byte, error) {
		calls++
		if got := endpoint.String(); got != "rtsp://grow%40cam:a&b+%23@camera.test:554/stream1" || binary != config.FFmpegPath {
			t.Fatalf("wrong fixture endpoint or executable: %q, %q", got, binary)
		}
		if calls == 1 {
			return []byte("invalid JPEG"), nil
		}
		return picture.Bytes(), nil
	}
	at := time.Date(2026, 11, 27, 3, 0, 0, 0, time.UTC) // Nov 26 in Denver, outside the window.
	for _, tc := range []struct {
		manual, saved, failed bool
	}{
		{false, false, false}, {true, false, true}, {true, true, false}, {true, false, false},
	} {
		saved, err := config.save(context.Background(), at, tc.manual, source)
		if saved != tc.saved || (err != nil) != tc.failed {
			t.Fatalf("manual=%v saved=%v error=%v", tc.manual, saved, err)
		}
	}
	data, err := os.ReadFile(filepath.Join(config.Directory, "2026-11-26.jpg"))
	if err != nil || !bytes.Equal(data, picture.Bytes()) || calls != 2 {
		t.Fatalf("archive did not preserve the captured frame: %v, calls=%d", err, calls)
	}
	config.CameraURL = "rtsp://embedded:password@camera.test/stream1"
	if _, err := config.endpoint(); err == nil {
		t.Fatal("expected rejection of credentials in the configured URL")
	}
}

type snapshotTransport func(*http.Request) (*http.Response, error)

func (fn snapshotTransport) RoundTrip(r *http.Request) (*http.Response, error) {
	return fn(r)
}
