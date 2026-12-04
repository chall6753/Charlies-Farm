package main

import (
	"encoding/base32"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestAuthenticatorCode(t *testing.T) {
	if got := adminCode([]byte("12345678901234567890"), 59/30); got != "287082" {
		t.Fatalf("got %s for the RFC 6238 SHA-1 vector", got)
	}
}

func TestHostedAdminPasswordAuthenticatorAndLogout(t *testing.T) {
	const host = "admin.example.com"
	path := filepath.Join(t.TempDir(), "credentials.json")
	if err := initializeAdmin(path); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var credentials adminCredentials
	if err := json.Unmarshal(data, &credentials); err != nil {
		t.Fatal(err)
	}
	key, err := base32.StdEncoding.WithPadding(base32.NoPadding).DecodeString(credentials.SetupKey)
	if err != nil {
		t.Fatal(err)
	}
	upstream := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Header.Get("Cookie") != "" {
			t.Error("admin session cookie leaked to the local broker")
		}
		w.WriteHeader(http.StatusOK)
	}))
	defer upstream.Close()
	target, err := url.Parse(upstream.URL)
	if err != nil {
		t.Fatal(err)
	}
	handler, err := localAdmin(host, path, target)
	if err != nil {
		t.Fatal(err)
	}
	request := func(method, path, origin, body string, cookie *http.Cookie) *httptest.ResponseRecorder {
		r := httptest.NewRequest(method, "https://"+host+path, strings.NewReader(body))
		r.RemoteAddr = "127.0.0.1:1000"
		r.Header.Set("Origin", origin)
		r.Header.Set("Content-Type", "application/x-www-form-urlencoded")
		if cookie != nil {
			r.AddCookie(cookie)
		}
		w := httptest.NewRecorder()
		handler.ServeHTTP(w, r)
		return w
	}
	origin := "https://" + host
	form := url.Values{"password": {credentials.Password}, "code": {adminCode(key, time.Now().Unix()/30)}}.Encode()
	if got := request(http.MethodGet, "/?view=telemetry&tab=rules", "", "", nil).Header().Get("Location"); got != "/sign-in?next=rules" {
		t.Fatalf("rules sign-in destination: %s", got)
	}
	page := request(http.MethodGet, "/sign-in?next=rules", "", "", nil)
	if page.Code != 200 || !strings.Contains(page.Body.String(), "System rules") || !strings.Contains(page.Body.String(), `autocomplete="one-time-code"`) {
		t.Fatal("sign-in form did not render its destination and code input")
	}
	if got := signInDestination("unknown"); got.Path != "/?view=telemetry" {
		t.Fatalf("unexpected default destination %q", got.Path)
	}
	if got := request(http.MethodGet, cameraVideoPath, "", "", nil).Code; got != 401 {
		t.Fatalf("anonymous camera returned %d", got)
	}
	if got := request(http.MethodGet, wifiPath, "", "", nil).Code; got != 401 {
		t.Fatalf("anonymous API returned %d", got)
	}
	if got := request(http.MethodPost, "/sign-in", "https://other.example", form, nil).Code; got != 403 {
		t.Fatalf("cross-origin login returned %d", got)
	}
	login := request(http.MethodPost, "/sign-in", origin, form+"&next=rules", nil)
	cookies := login.Result().Cookies()
	if login.Code != 303 || login.Header().Get("Location") != "/?view=telemetry&tab=rules" || len(cookies) != 1 || !cookies[0].Secure || !cookies[0].HttpOnly ||
		cookies[0].SameSite != http.SameSiteStrictMode {
		t.Fatalf("unexpected login response %d", login.Code)
	}
	if got := request(http.MethodPost, "/sign-in", origin, form, nil).Code; got != 401 {
		t.Fatalf("authenticator code was accepted twice: %d", got)
	}
	if got := request(http.MethodGet, wifiPath, "", "", cookies[0]).Code; got != 200 {
		t.Fatalf("signed-in API returned %d", got)
	}
	if got := request(http.MethodGet, "/?view=camera", "", "", cookies[0]).Code; got != 200 {
		t.Fatalf("signed-in camera page returned %d", got)
	}
	if got := request(http.MethodGet, "/sign-in?next=camera", "", "", cookies[0]).Header().Get("Location"); got != "/?view=camera" {
		t.Fatalf("valid session did not resume at camera: %q", got)
	}
	request(http.MethodPost, "/sign-out", origin, "", cookies[0])
	if got := request(http.MethodGet, wifiPath, "", "", cookies[0]).Code; got != 401 {
		t.Fatalf("revoked cookie returned %d", got)
	}
	// The earlier rejected code counted as the first failed authenticator attempt.
	for i := 0; i < 3; i++ {
		if got := request(http.MethodPost, "/sign-in", origin, form, nil).Code; got != 401 {
			t.Fatalf("retry returned %d", got)
		}
	}
	wait := request(http.MethodPost, "/sign-in", origin, form, nil)
	if wait.Code != http.StatusTooManyRequests || wait.Header().Get("Retry-After") != "60" || !strings.Contains(wait.Body.String(), "60 seconds") {
		t.Fatal("sign-in form did not explain the retry delay")
	}
}
