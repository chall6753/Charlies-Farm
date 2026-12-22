// Command farm-access serves the live operator pages on an authenticated LAN HTTPS listener.
package main

import (
	"bytes"
	"charlies-farm/simulator/internal/grows"
	"charlies-farm/simulator/internal/httpapi"
	"crypto/sha256"
	"crypto/subtle"
	"crypto/tls"
	"encoding/json"
	"flag"
	"io"
	"log"
	"mime"
	"net/http"
	"net/http/httputil"
	"net/netip"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"time"
)

func main() {
	listen := flag.String("listen", "", "Farm PC private IPv4 address and HTTPS port")
	subnet := flag.String("subnet", "", "Local IPv4 Wi-Fi subnet in CIDR notation")
	operator := flag.String("operator", "127.0.0.1:8083", "Existing loopback operator address")
	config := flag.String("config", "", "Private directory for the password and TLS files")
	setup := flag.Bool("init", false, "Create credentials and certificate then exit")
	accessHost := flag.String("access-host", "", "Admin HTTPS hostname behind a JWT-validating Cloudflare Tunnel")
	accessOwner := flag.String("access-owner", "", "Owner email allowed by Cloudflare Access")
	accessTeam := flag.String("access-team", "", "Cloudflare Access team name")
	accessAudience := flag.String("access-audience", "", "Application audience from Cloudflare Access")
	adminConfig := flag.String("admin-config", "", "Private password and authenticator setup for the hosted admin")
	initAdmin := flag.Bool("init-admin", false, "Generate hosted admin credentials, then exit")
	flag.Parse()

	addr, err := netip.ParseAddrPort(*listen)
	if *initAdmin {
		if *adminConfig == "" {
			log.Fatal("Supply -admin-config for the new credentials.")
		}
		if err := initializeAdmin(*adminConfig); err != nil {
			log.Fatal(err)
		}
		log.Print("Created the hosted admin password and authenticator setup key.")
		return
	}
	if *accessHost != "" {
		host, hostErr := url.Parse("https://" + *accessHost)
		target, targetErr := netip.ParseAddrPort(*operator)
		if err != nil || !addr.Addr().IsLoopback() || addr.Port() < 1024 || *setup || *config != "" ||
			hostErr != nil || host.Host != *accessHost || host.Path != "" || host.User != nil ||
			host.Fragment != "" || host.RawQuery != "" || host.Port() != "" || !strings.Contains(host.Host, ".") ||
			targetErr != nil || !target.Addr().IsLoopback() {
			log.Fatal("Hosted admin requires a loopback listener and admin hostname.")
		}
		upstream := &url.URL{Scheme: "http", Host: target.String()}
		var handler http.Handler
		if *adminConfig != "" {
			handler, err = localAdmin(*accessHost, *adminConfig, upstream)
		} else {
			var verifier *accessVerifier
			if !strings.Contains(*accessOwner, "@") {
				log.Fatal("Supply a Cloudflare Access owner or the hosted admin credentials.")
			}
			verifier, err = newAccessVerifier(*accessTeam, *accessAudience, *accessOwner)
			if err == nil {
				handler = tunnelOperator(*accessHost, verifier.valid, upstream)
			}
		}
		if err != nil {
			log.Fatal(err)
		}
		server := &http.Server{
			Addr: addr.String(), Handler: handler,
			ReadHeaderTimeout: 3 * time.Second, ReadTimeout: 5 * time.Second,
			WriteTimeout: 10 * time.Second, IdleTimeout: 30 * time.Second,
		}
		log.Printf("Admin tunnel origin ready on %s", addr)
		log.Fatal(server.ListenAndServe())
	}
	if err != nil || !addr.Addr().Is4() || !addr.Addr().IsPrivate() || addr.Port() < 1024 || *config == "" {
		log.Fatal("Use -listen with a private IPv4 address and port, and supply -config.")
	}
	if *setup {
		if err := initialize(*config, addr.Addr()); err != nil {
			log.Fatal(err)
		}
		log.Print("Created the operator password and LAN trust certificate.")
		return
	}
	lan, err := netip.ParsePrefix(*subnet)
	if err != nil || !lan.Contains(addr.Addr()) || lan.Bits() < 16 {
		log.Fatal("Supply the Wi-Fi subnet containing the listener address.")
	}
	target, err := netip.ParseAddrPort(*operator)
	if err != nil || !target.Addr().IsLoopback() {
		log.Fatal("The operator service must be on loopback.")
	}
	secret, err := os.ReadFile(filepath.Join(*config, "password.txt"))
	password := strings.TrimSpace(string(secret))
	if err != nil || len(password) < 32 {
		log.Fatal("The private operator password is missing. Run with -init first.")
	}
	server := &http.Server{
		Addr:              addr.String(),
		Handler:           privateOperator(addr.String(), lan, &url.URL{Scheme: "http", Host: target.String()}, password),
		TLSConfig:         &tls.Config{MinVersion: tls.VersionTLS12},
		ReadHeaderTimeout: 3 * time.Second, ReadTimeout: 5 * time.Second,
		WriteTimeout: 10 * time.Second, IdleTimeout: 30 * time.Second,
	}
	log.Printf("Private operator dashboard at https://%s/?view=wifi-outlets", server.Addr)
	log.Fatal(server.ListenAndServeTLS(filepath.Join(*config, "server.pem"), filepath.Join(*config, "server-key.pem")))
}

func privateOperator(host string, subnet netip.Prefix, target *url.URL, password string) http.Handler {
	want := sha256.Sum256([]byte(password))
	return operatorGateway(host, target, false, func(w http.ResponseWriter, r *http.Request) bool {
		peer, err := netip.ParseAddrPort(r.RemoteAddr)
		if err != nil || !subnet.Contains(peer.Addr().Unmap()) || r.TLS == nil {
			http.Error(w, "Connect from the farm Wi-Fi using the dashboard HTTPS address.", http.StatusForbidden)
			return false
		}
		user, entered, ok := r.BasicAuth()
		got := sha256.Sum256([]byte(entered))
		if !ok || user != "farm" || subtle.ConstantTimeCompare(got[:], want[:]) != 1 {
			w.Header().Set("WWW-Authenticate", `Basic realm="Charlie's Farm", charset="UTF-8"`)
			http.Error(w, "Operator sign-in required.", http.StatusUnauthorized)
			return false
		}
		return true
	})
}

func tunnelOperator(host string, ownerSession func(string) bool, target *url.URL) http.Handler {
	return operatorGateway(host, target, true, func(w http.ResponseWriter, r *http.Request) bool {
		// Only the loopback connector may supply a signed Access session.
		peer, err := netip.ParseAddrPort(r.RemoteAddr)
		if err != nil || !peer.Addr().IsLoopback() ||
			!ownerSession(r.Header.Get("Cf-Access-Jwt-Assertion")) {
			http.Error(w, "Owner sign-in required.", http.StatusForbidden)
			return false
		}
		return true
	})
}

func operatorGateway(host string, target *url.URL, hosted bool, authorize func(http.ResponseWriter, *http.Request) bool) http.Handler {
	origin := "https://" + host
	moveCamera := cameraMovement(origin, moveTapo)
	camera := growCamera(&url.URL{Scheme: "http", Host: "127.0.0.1:1984"}, origin)
	proxy := &httputil.ReverseProxy{
		Rewrite: func(r *httputil.ProxyRequest) {
			r.SetURL(target)
			r.Out.Header.Del("Authorization")
			r.Out.Header.Del("Cookie")
			r.Out.Header.Del("Cf-Access-Jwt-Assertion")
			r.Out.Header.Del("Cf-Access-Authenticated-User-Email")
			if r.In.Method == http.MethodPost {
				r.Out.Header.Set("Origin", "http://"+target.Host)
			}
		},
	}
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("X-Frame-Options", "DENY")
		if r.Host != host {
			http.Error(w, "Use the configured operator address.", http.StatusForbidden)
			return
		}
		if !authorize(w, r) {
			return
		}
		path := r.URL.Path
		if path == grows.Path {
			if r.Method == http.MethodPost {
				if r.Header.Get("Origin") != origin || r.Header.Get("X-Farm-Local") != "grow-tracker" {
					http.Error(w, "Use the grow tracker.", http.StatusForbidden)
					return
				}
			} else if r.Method != http.MethodGet && r.Method != http.MethodHead {
				http.Error(w, "Unsupported method.", http.StatusMethodNotAllowed)
				return
			}
			proxy.ServeHTTP(w, r)
			return
		}
		if path == "/api/v1/camera/move" {
			moveCamera.ServeHTTP(w, r)
			return
		}
		if path == cameraVideoPath {
			camera.ServeHTTP(w, r)
			return
		}
		if hosted && path == "/api/v1/wifi-outlets" {
			w.Header().Set("X-Farm-Automation-Only", "true")
		}
		switch r.Method {
		case http.MethodGet, http.MethodHead:
			switch {
			case path == "/":
				if view := r.URL.Query().Get("view"); view != "wifi-outlets" && view != "telemetry" && view != "camera" && view != "grows" {
					http.Redirect(w, r, "/?view=wifi-outlets", http.StatusSeeOther)
					return
				}
			case path == "/api/v1/telemetry", path == "/api/v1/wifi-outlets", path == "/sprout.svg", strings.HasPrefix(path, "/assets/"):
			default:
				http.NotFound(w, r)
				return
			}
		case http.MethodPost:
			if path != "/api/v1/wifi-outlets" {
				http.NotFound(w, r)
				return
			}
			if r.Header.Get("Origin") != origin || r.Header.Get("X-Farm-Local") != "outlet-test" {
				http.Error(w, "Use the private dashboard to send controls.", http.StatusForbidden)
				return
			}
			if hosted && r.URL.Query().Get("settings") != "rules" {
				kind, _, err := mime.ParseMediaType(r.Header.Get("Content-Type"))
				var command httpapi.AutomationRequest
				decoder := json.NewDecoder(http.MaxBytesReader(w, r.Body, 256))
				decoder.DisallowUnknownFields()
				if err != nil || kind != "application/json" || decoder.Decode(&command) != nil ||
					decoder.Decode(new(any)) != io.EOF || !command.Valid() {
					http.Error(w, "Choose Enable, Pause, or Arm dosing with circulation confirmed.", http.StatusBadRequest)
					return
				}
				payload, _ := json.Marshal(command)
				r.Body = io.NopCloser(bytes.NewReader(payload))
				r.ContentLength = int64(len(payload))
			}
		default:
			http.Error(w, "Method unavailable.", http.StatusMethodNotAllowed)
			return
		}
		proxy.ServeHTTP(w, r)
	})
}
