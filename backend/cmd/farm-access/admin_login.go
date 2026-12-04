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
	"strconv"
	"strings"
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
			dest := requestedAdminPage(r.URL.Query())
			http.Redirect(w, r, "/sign-in?next="+dest.Key, http.StatusSeeOther)
		} else {
			http.Error(w, "Admin sign-in required.", http.StatusUnauthorized)
		}
		return false
	})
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
		w.Header().Set("Referrer-Policy", "same-origin")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("Content-Security-Policy", "default-src 'none'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'")
		if r.Method == http.MethodGet && r.URL.Path == "/sign-in" {
			dest := signInDestination(r.URL.Query().Get("next"))
			if validSession(r) {
				http.Redirect(w, r, dest.Path, http.StatusSeeOther)
				return
			}
			signInResponse(w, r, http.StatusOK, dest, "")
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
			signInResponse(w, r, http.StatusBadRequest, adminPages["overview"], "The form could not be read. Enter your password and code again.")
			return
		}
		dest := signInDestination(r.PostForm.Get("next"))
		const incorrect = "Sign-in didn’t work. Check your password and use a fresh six-digit code."
		entered := sha256.Sum256([]byte(r.PostForm.Get("password")))
		if subtle.ConstantTimeCompare(entered[:], password[:]) != 1 {
			signInResponse(w, r, http.StatusUnauthorized, dest, incorrect)
			return
		}
		lock.Lock()
		now := time.Now()
		if now.Before(retryAfter) {
			seconds := int((retryAfter.Sub(now) + time.Second - 1) / time.Second)
			lock.Unlock()
			w.Header().Set("Retry-After", strconv.Itoa(seconds))
			signInResponse(w, r, http.StatusTooManyRequests, dest, fmt.Sprintf("Too many attempts. Try again in %d seconds with a new code.", seconds))
			return
		}
		code := strings.ReplaceAll(strings.TrimSpace(r.PostForm.Get("code")), " ", "")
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
				lock.Unlock()
				w.Header().Set("Retry-After", "60")
				signInResponse(w, r, http.StatusTooManyRequests, dest, "Too many attempts. Try again in 60 seconds with a new code.")
				return
			}
			lock.Unlock()
			signInResponse(w, r, http.StatusUnauthorized, dest, incorrect)
			return
		}
		tokenBytes, err := adminRandom(32)
		if err != nil {
			lock.Unlock()
			signInResponse(w, r, http.StatusServiceUnavailable, dest, "Your session could not start. Try signing in again.")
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
		lock.Unlock()
		setSession(w, token, int(adminSessionLifetime.Seconds()))
		signInResponse(w, r, http.StatusOK, dest, "")
	}), nil
}
