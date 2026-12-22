package main

import (
	"net/http"
	"net/http/httptest"
	"net/url"
	"strings"
	"testing"
)

// The tracker never accepts an outlet header, an unsigned request or a write
// from another origin. The proxy removes cookies and rewrites the origin.
func TestGrowJournalGateway(t *testing.T) {
	const origin = "https://admin.example.test"
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/api/v1/grows" || r.Header.Get("Cookie") != "" ||
			r.Method == "POST" && r.Header.Get("Origin") != "http://"+r.Host {
			t.Error("incorrect forwarded request")
		}
		w.WriteHeader(http.StatusNoContent)
	}))
	defer server.Close()
	target, _ := url.Parse(server.URL)
	gateway := operatorGateway("admin.example.test", target, true, func(w http.ResponseWriter, r *http.Request) bool {
		if r.Header.Get("Cookie") == "session=fixture" {
			return true
		}
		w.WriteHeader(401)
		return false
	})
	for _, tc := range []struct {
		method, source, header, cookie string
		want                           int
	}{
		{"GET", "", "", "", 401}, {"GET", "", "", "session=fixture", 204},
		{"POST", origin, "grow-tracker", "", 401},
		{"POST", origin, "outlet-test", "session=fixture", 403},
		{"POST", "https://other.example", "grow-tracker", "session=fixture", 403},
		{"POST", origin, "grow-tracker", "session=fixture", 204},
	} {
		r := httptest.NewRequest(tc.method, origin+"/api/v1/grows", strings.NewReader("{}"))
		r.Header.Set("Origin", tc.source)
		r.Header.Set("Cookie", tc.cookie)
		r.Header.Set("X-Farm-Local", tc.header)
		w := httptest.NewRecorder()
		gateway.ServeHTTP(w, r)
		if w.Code != tc.want {
			t.Errorf("%+v got %d", tc, w.Code)
		}
	}
}
