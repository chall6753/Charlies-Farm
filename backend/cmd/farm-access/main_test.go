package main

import (
	"crypto/tls"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"net/url"
	"strings"
	"sync/atomic"
	"testing"
)

func TestPrivateOperatorBoundary(t *testing.T) {
	const host = "192.168.4.34:8443"
	const password = "fixture-only"
	var calls atomic.Int32
	upstream := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		calls.Add(1)
		if r.Header.Get("Authorization") != "" {
			t.Error("operator credentials forwarded to loopback service")
		}
		if r.Method == http.MethodPost && r.Header.Get("Origin") != "http://"+r.Host {
			t.Errorf("unexpected upstream POST origin %q", r.Header.Get("Origin"))
		}
		w.WriteHeader(http.StatusOK)
	}))
	defer upstream.Close()
	target, err := url.Parse(upstream.URL)
	if err != nil {
		t.Fatal(err)
	}
	handler := privateOperator(host, netip.MustParsePrefix("192.168.4.0/22"), target, password)

	for _, tc := range []struct {
		name, method, path, peer, origin string
		auth, secure                     bool
		want                             int
	}{
		{"unauthenticated controls", "GET", "/api/v1/wifi-outlets", "192.168.4.9:1000", "", false, true, 401},
		{"off subnet", "GET", "/api/v1/telemetry", "192.168.8.2:1000", "", true, true, 403},
		{"cleartext", "GET", "/api/v1/telemetry", "192.168.4.9:1000", "", true, false, 403},
		{"cross origin", "POST", "/api/v1/wifi-outlets", "192.168.4.9:1000", "https://other.example", true, true, 403},
		{"camera unavailable", "GET", "/api/camera", "192.168.4.9:1000", "", true, true, 404},
		{"device path unavailable", "POST", "/api/v1/outlet-link", "192.168.4.9:1000", "https://" + host, true, true, 404},
		{"dosing command route unavailable", "POST", "/api/v1/commands", "192.168.4.9:1000", "https://" + host, true, true, 404},
		{"authorized telemetry", "GET", "/api/v1/telemetry", "192.168.4.9:1000", "", true, true, 200},
		{"authorized automation", "POST", "/api/v1/wifi-outlets", "192.168.4.9:1000", "https://" + host, true, true, 200},
	} {
		t.Run(tc.name, func(t *testing.T) {
			r := httptest.NewRequest(tc.method, "https://"+host+tc.path, nil)
			r.RemoteAddr = tc.peer
			r.TLS = nil
			if tc.secure {
				r.TLS = &tls.ConnectionState{}
			}
			if tc.auth {
				r.SetBasicAuth("farm", password)
			}
			r.Header.Set("Origin", tc.origin)
			r.Header.Set("X-Farm-Local", "outlet-test")
			w := httptest.NewRecorder()
			handler.ServeHTTP(w, r)
			if w.Code != tc.want {
				t.Fatalf("status %d, want %d", w.Code, tc.want)
			}
		})
	}
	if count := calls.Load(); count != 2 {
		t.Fatalf("%d requests reached the operator service, want 2", count)
	}
}

func TestHostedOperatorAcceptsOnlyAutomationCommands(t *testing.T) {
	upstream := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Header.Get("Cf-Access-Jwt-Assertion") != "" || r.Header.Get("Cookie") != "" {
			t.Error("hosted identity propagated to the local broker")
		}
		w.WriteHeader(http.StatusNoContent)
	}))
	defer upstream.Close()
	target, err := url.Parse(upstream.URL)
	if err != nil {
		t.Fatal(err)
	}
	handler := tunnelOperator("admin.example.com", func(token string) bool { return token == "verified-owner" }, target)
	for _, tc := range []struct {
		token, path, body string
		want              int
	}{
		{"", wifiPath, `{"automation":"pause"}`, 403},
		{"invalid", wifiPath, `{"automation":"pause"}`, 403},
		{"verified-owner", wifiPath, `{"outlet":1}`, 400},
		{"verified-owner", wifiPath, `{"automation":"pause","dosing":true}`, 400},
		{"verified-owner", "/api/v1/commands", `{"automation":"enable"}`, 404},
		{"verified-owner", wifiPath, `{"automation":"enable"}`, 204},
		{"verified-owner", wifiPath, `{"automation":"pause"}`, 204},
		{"verified-owner", wifiPath, `{"automation":"arm-dosing"}`, 400},
		{"verified-owner", wifiPath, `{"automation":"arm-dosing","circulationConfirmed":true}`, 204},
	} {
		r := httptest.NewRequest(http.MethodPost, "https://admin.example.com"+tc.path, strings.NewReader(tc.body))
		r.RemoteAddr = "127.0.0.1:12345"
		r.Header.Set("Origin", "https://admin.example.com")
		r.Header.Set("Content-Type", "application/json")
		r.Header.Set("X-Farm-Local", "outlet-test")
		r.Header.Set("Cf-Access-Jwt-Assertion", tc.token)
		r.Header.Set("Cookie", "CF_Authorization=fixture")
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		if w.Code != tc.want {
			t.Errorf("path %s and body %s: status %d, want %d", tc.path, tc.body, w.Code, tc.want)
		}
	}
}

const wifiPath = "/api/v1/wifi-outlets"
