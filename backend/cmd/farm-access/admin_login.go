package main

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha1"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base32"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/netip"
	"net/url"
	"os"
	"sync"
	"time"
)

const adminCookie = "__Host-farm-admin"
const adminSessionLifetime = time.Hour

type adminCredentials struct {
	Password string
	SetupKey string
}

func adminRandom(n int) ([]byte, error) {
	value := make([]byte, n)
	_, err := rand.Read(value)
	return value, err
}

func initializeAdmin(path string) error {
	password, err := adminRandom(32)
	if err != nil {
		return err
	}
	key, err := adminRandom(20)
	if err != nil {
		return err
	}
	credentials, err := json.MarshalIndent(adminCredentials{
		Password: base64.RawURLEncoding.EncodeToString(password),
		SetupKey: base32.StdEncoding.WithPadding(base32.NoPadding).EncodeToString(key),
	}, "", "  ")
	if err != nil {
		return err
	}
	file, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return err
	}
	_, writeErr := file.Write(credentials)
	return errors.Join(writeErr, file.Close())
}

func adminCode(key []byte, counter int64) string {
	var count [8]byte
	binary.BigEndian.PutUint64(count[:], uint64(counter))
	mac := hmac.New(sha1.New, key)
	mac.Write(count[:])
	digest := mac.Sum(nil)
	offset := digest[len(digest)-1] & 15
	value := binary.BigEndian.Uint32(digest[offset:offset+4]) & 0x7fffffff
	return fmt.Sprintf("%06d", value%1_000_000)
}

func localAdmin(host, config string, target *url.URL) (http.Handler, error) {
	data, err := os.ReadFile(config)
	if err != nil {
		return nil, err
	}
	var credentials adminCredentials
	if err := json.Unmarshal(data, &credentials); err != nil || len(credentials.Password) < 32 {
		return nil, errors.New("invalid hosted admin credentials")
	}
	key, err := base32.StdEncoding.WithPadding(base32.NoPadding).DecodeString(credentials.SetupKey)
	if err != nil || len(key) != 20 {
		return nil, errors.New("invalid authenticator setup key")
	}
	password := sha256.Sum256([]byte(credentials.Password))
	var lock sync.Mutex
	sessions := make(map[string]time.Time)
	var lastCode int64
	var failedAttempts int
	var retryAfter time.Time
	currentCookie := func(r *http.Request) string {
		cookie, err := r.Cookie(adminCookie)
		if err != nil || len(cookie.Value) != 43 {
			return ""
		}
		return cookie.Value
	}
	validSession := func(r *http.Request) bool {
		lock.Lock()
		defer lock.Unlock()
		return time.Now().Before(sessions[currentCookie(r)])
	}
	setSession := func(w http.ResponseWriter, value string, ttl int) {
		http.SetCookie(w, &http.Cookie{Name: adminCookie, Value: value, Path: "/", Secure: true,
			HttpOnly: true, SameSite: http.SameSiteStrictMode, MaxAge: ttl})
	}
	gateway := operatorGateway(host, target, true, func(w http.ResponseWriter, r *http.Request) bool {
		if validSession(r) {
			return true
		}
		if r.Method == http.MethodGet && r.URL.Path == "/" {
			http.Redirect(w, r, "/sign-in", http.StatusSeeOther)
		} else {
			http.Error(w, "Admin sign-in required.", http.StatusUnauthorized)
		}
		return false
	})
	const page = `<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Admin sign-in | Charlie’s Farm</title></head><body>
<main><h1>Charlie’s Farm admin</h1><form method="post" action="/sign-in">
<p><label>Admin password <input name="password" type="password" autocomplete="current-password" required></label></p>
<p><label>Authenticator code <input name="code" inputmode="numeric" autocomplete="one-time-code" pattern="[0-9]{6}" required></label></p>
<button type="submit">Sign in</button></form></main></body></html>`
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		peer, err := netip.ParseAddrPort(r.RemoteAddr)
		if err != nil || !peer.Addr().IsLoopback() || r.Host != host {
			http.Error(w, "Use the hosted operator address.", http.StatusForbidden)
			return
		}
		if r.URL.Path != "/sign-in" && r.URL.Path != "/sign-out" {
			w.Header().Set("X-Farm-Signout", "true")
			gateway.ServeHTTP(w, r)
			return
		}
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("Content-Security-Policy", "default-src 'none'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'")
		if r.Method == http.MethodGet && r.URL.Path == "/sign-in" {
			w.Header().Set("Content-Type", "text/html; charset=utf-8")
			fmt.Fprint(w, page)
			return
		}
		if r.Method != http.MethodPost || r.Header.Get("Origin") != "https://"+host {
			http.Error(w, "Use the operator sign-in form.", http.StatusForbidden)
			return
		}
		if r.URL.Path == "/sign-out" {
			lock.Lock()
			delete(sessions, currentCookie(r))
			lock.Unlock()
			setSession(w, "", -1)
			http.Redirect(w, r, "/sign-in", http.StatusSeeOther)
			return
		}
		r.Body = http.MaxBytesReader(w, r.Body, 512)
		if r.ParseForm() != nil {
			http.Error(w, "Invalid sign-in form.", http.StatusBadRequest)
			return
		}
		entered := sha256.Sum256([]byte(r.PostForm.Get("password")))
		if subtle.ConstantTimeCompare(entered[:], password[:]) != 1 {
			http.Error(w, "Incorrect credentials. Return to sign-in to try again.", http.StatusUnauthorized)
			return
		}
		lock.Lock()
		defer lock.Unlock()
		now := time.Now()
		if now.Before(retryAfter) {
			http.Error(w, "Wait a minute before trying again.", http.StatusTooManyRequests)
			return
		}
		code := r.PostForm.Get("code")
		var matched int64
		counter := now.Unix() / 30
		for offset := int64(-1); offset <= 1; offset++ {
			if step := counter + offset; step > lastCode && hmac.Equal([]byte(code), []byte(adminCode(key, step))) {
				matched = step
			}
		}
		if matched == 0 {
			failedAttempts++
			if failedAttempts >= 5 {
				retryAfter, failedAttempts = now.Add(time.Minute), 0
			}
			http.Error(w, "Incorrect or used code. Return to sign-in and use a new code.", http.StatusUnauthorized)
			return
		}
		tokenBytes, err := adminRandom(32)
		if err != nil {
			http.Error(w, "Could not start a session.", http.StatusServiceUnavailable)
			return
		}
		lastCode, failedAttempts = matched, 0
		for token, expiry := range sessions {
			if now.After(expiry) {
				delete(sessions, token)
			}
		}
		token := base64.RawURLEncoding.EncodeToString(tokenBytes)
		sessions[token] = now.Add(adminSessionLifetime)
		setSession(w, token, int(adminSessionLifetime.Seconds()))
		http.Redirect(w, r, "/?view=wifi-outlets", http.StatusSeeOther)
	}), nil
}
