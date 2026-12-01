package main

import (
	"context"
	"errors"
	"net/http"
	"net/http/httputil"
	"net/url"
	"strings"
	"time"
)

// This exact path is carried by the hosted gateway's existing asset route.
// Only this video resource is exposed. The go2rtc API remains on loopback.
const cameraVideoPath = "/assets/grow-camera/live.mp4"

func growCamera(camera *url.URL, origin string) http.Handler {
	target := camera.ResolveReference(&url.URL{Path: "/api/stream.mp4", RawQuery: "src=grow&video=h264"})
	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.ResponseHeaderTimeout = 8 * time.Second
	proxy := &httputil.ReverseProxy{
		Transport:     transport,
		FlushInterval: -1,
		Rewrite: func(r *httputil.ProxyRequest) {
			*r.Out.URL = *target
			r.Out.Host = target.Host
			r.Out.Body = nil
			r.Out.ContentLength = 0
			r.Out.TransferEncoding = nil
			// Forward no cookies, authorization, Range or arbitrary headers.
			// Use the MP4 representation regardless of the browser's user agent.
			r.Out.Header = http.Header{"User-Agent": {"CharliesFarm-GrowCamera"}}
		},
		ModifyResponse: func(r *http.Response) error {
			if r.StatusCode != http.StatusOK || !strings.HasPrefix(r.Header.Get("Content-Type"), "video/mp4") {
				return errors.New("grow camera did not provide MP4")
			}
			r.Header = http.Header{"Content-Type": {r.Header.Get("Content-Type")}}
			return nil
		},
		ErrorHandler: func(w http.ResponseWriter, _ *http.Request, _ error) {
			http.Error(w, "Grow camera is unavailable.", http.StatusServiceUnavailable)
		},
	}
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodGet {
			w.Header().Set("Allow", http.MethodGet)
			http.Error(w, "Use GET.", http.StatusMethodNotAllowed)
			return
		}
		if r.URL.RawQuery != "" {
			http.NotFound(w, r)
			return
		}
		if value := r.Header.Get("Origin"); value != "" && value != origin {
			http.Error(w, "Open the camera from the admin dashboard.", http.StatusForbidden)
			return
		}
		if site := r.Header.Get("Sec-Fetch-Site"); site != "" && site != "same-origin" && site != "none" {
			http.Error(w, "Open the camera from the admin dashboard.", http.StatusForbidden)
			return
		}
		// A stream may outlive the gateway's ordinary ten-second write
		// deadline. Close it when the viewer disconnects or after one hour.
		limit := time.Now().Add(time.Hour)
		ctx, cancel := context.WithDeadline(r.Context(), limit)
		defer cancel()
		_ = http.NewResponseController(w).SetWriteDeadline(limit)
		w.Header().Set("Cross-Origin-Resource-Policy", "same-origin")
		proxy.ServeHTTP(w, r.WithContext(ctx))
	})
}
