package main

import (
	"net/http"
	"net/http/httptest"
	"net/url"
	"testing"
)

func TestGrowCameraExposesOnlyFixedVideo(t *testing.T) {
	const origin = "https://admin.example.com"
	camera := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.RequestURI() != "/api/stream.mp4?src=grow&video=h264" ||
			r.Header.Get("Authorization") != "" || r.Header.Get("Cookie") != "" || r.Header.Get("Range") != "" {
			t.Errorf("unexpected request to camera: %s", r.URL.RequestURI())
		}
		w.Header().Set("Content-Type", `video/mp4; codecs="avc1.640029"`)
		w.Header().Set("Set-Cookie", "camera=session")
		_, _ = w.Write([]byte("video"))
	}))
	defer camera.Close()
	target, err := url.Parse(camera.URL)
	if err != nil {
		t.Fatal(err)
	}
	handler := growCamera(target, origin)
	for _, tc := range []struct {
		method, query, origin, site string
		want                        int
	}{
		{http.MethodPost, "", origin, "", 405},
		{http.MethodGet, "?src=other", origin, "", 404},
		{http.MethodGet, "", "https://visitor.example.com", "", 403},
		{http.MethodGet, "", "", "cross-site", 403},
		{http.MethodGet, "", origin, "same-origin", 200},
	} {
		r := httptest.NewRequest(tc.method, origin+cameraVideoPath+tc.query, nil)
		r.Header.Set("Origin", tc.origin)
		r.Header.Set("Sec-Fetch-Site", tc.site)
		r.Header.Set("Range", "bytes=0-")
		r.Header.Set("Authorization", "operator")
		r.Header.Set("Cookie", "admin=private")
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		if w.Code != tc.want {
			t.Fatalf("camera status %d, want %d", w.Code, tc.want)
		}
		if tc.want == 200 && (w.Body.String() != "video" || w.Header().Get("Set-Cookie") != "") {
			t.Fatal("unexpected proxied video response")
		}
	}
}
