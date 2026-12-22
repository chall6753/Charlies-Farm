package main

import (
	"bytes"
	"charlies-farm/simulator/internal/camera"
	"charlies-farm/simulator/internal/grows"
	"context"
	"encoding/json"
	"fmt"
	"image"
	"image/jpeg"
	"io"
	"log"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
)

func publish(ctx context.Context, live *liveTelemetry, remote, archive, growArchive, token string) error {
	host, err := url.Parse(remote)
	if err != nil || host.Scheme != "https" || host.Hostname() == "" || host.User != nil ||
		(host.Path != "" && host.Path != "/") || host.RawQuery != "" || host.Fragment != "" {
		return fmt.Errorf("the public host must be an HTTPS origin")
	}
	client := &http.Client{
		Timeout:       8 * time.Second,
		CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
	}
	send := func(path, contentType, date string, data []byte) error {
		req, err := http.NewRequestWithContext(ctx, http.MethodPut, host.JoinPath(path).String(), bytes.NewReader(data))
		if err != nil {
			return err
		}
		req.Header.Set("Authorization", "Bearer "+token)
		req.Header.Set("Content-Type", contentType)
		if date != "" {
			req.Header.Set("X-Photo-Date", date)
		}
		resp, err := client.Do(req)
		if err != nil {
			return err
		}
		resp.Body.Close()
		if resp.StatusCode != http.StatusNoContent {
			return fmt.Errorf("public host returned HTTP %d", resp.StatusCode)
		}
		return nil
	}
	var lastReport time.Time
	var frames []string
	published := map[string]string{}
	nextPhotoCheck := time.Time{}
	// Allow a missed upload and a retry inside the Worker's 90-second window.
	ticker := time.NewTicker(30 * time.Second)
	defer ticker.Stop()
	for {
		snapshot := live.snapshot(ctx)
		now := time.Now()
		tent := grows.PublicMap(growArchive, now)
		first, today := activeWindow(tent)
		if len(frames) > 0 && (first == "" || frames[0] < first) {
			frames = nil
		}
		if snapshot.Status == "current" && snapshot.UpdatedAt.After(lastReport) {
			body, err := json.Marshal(struct {
				liveSnapshot
				Tent   [][]*grows.PublicPlant `json:"tent,omitempty"`
				Frames []string               `json:"frames,omitempty"`
			}{snapshot, tent, frames})
			if err == nil {
				err = send("publish/telemetry", "application/json", "", body)
			}
			if err != nil {
				log.Printf("Public readings update failed: %v", err)
			} else {
				lastReport = *snapshot.UpdatedAt
			}
		}
		if archive != "" && time.Now().After(nextPhotoCheck) {
			nextPhotoCheck = time.Now().Add(time.Minute)
			dates, err := archiveDates(archive)
			if err != nil {
				log.Printf("Public grow photo archive unavailable: %v", err)
			} else {
				latest, earlier := comparisonDates(dates)
				for _, photo := range []struct{ path, date string }{
					{"publish/photo", latest}, {"publish/photo/earlier", earlier},
				} {
					if photo.date == "" || photo.date <= published[photo.path] {
						continue
					}
					body, err := encodePublicPhoto(archive, photo.date)
					if err == nil {
						err = send(photo.path, "image/jpeg", photo.date, body)
					}
					if err != nil {
						log.Printf("Public grow photo update failed for %s: %v", photo.date, err)
						continue
					}
					published[photo.path] = photo.date
					log.Printf("Published grow photo for %s", photo.date)
				}
				next := frameDates(dates, first, today)
				if !slices.Equal(next, frames) {
					if len(next) == 0 {
						frames = nil
					} else {
						sheet, err := frameSheet(archive, next)
						if err == nil {
							err = send("publish/timelapse", "image/jpeg", strings.Join(next, ","), sheet)
						}
						if err != nil {
							log.Printf("Time-lapse update failed: %v", err)
						} else {
							frames = next
						}
					}
				}
			}
		}
		select {
		case <-ctx.Done():
			return nil
		case <-ticker.C:
		}
	}
}

func archiveDates(archive string) ([]string, error) {
	entries, err := os.ReadDir(archive)
	if err != nil {
		return nil, err
	}
	var dates []string
	for _, entry := range entries {
		date, jpg := strings.CutSuffix(entry.Name(), ".jpg")
		if !jpg || !entry.Type().IsRegular() {
			continue
		}
		if _, err := time.Parse(camera.DateFormat, date); err == nil {
			dates = append(dates, date)
		}
	}
	slices.Sort(dates)
	return dates, nil
}

// Prefer a weekly comparison, falling back to the oldest available capture.
func comparisonDates(dates []string) (latest, earlier string) {
	if len(dates) == 0 {
		return "", ""
	}
	latest = dates[len(dates)-1]
	if len(dates) == 1 {
		return latest, ""
	}
	newest, _ := time.Parse(camera.DateFormat, latest)
	cutoff := newest.AddDate(0, 0, -7).Format(camera.DateFormat)
	for i := len(dates) - 2; i >= 0; i-- {
		if dates[i] <= cutoff {
			return latest, dates[i]
		}
	}
	return latest, dates[0]
}

func decodePhoto(archive, date string) (image.Image, error) {
	source, err := os.Open(filepath.Join(archive, date+".jpg"))
	if err != nil {
		return nil, err
	}
	data, readErr := io.ReadAll(io.LimitReader(source, 8*1024*1024+1))
	source.Close()
	if readErr != nil {
		return nil, readErr
	}
	size, err := jpeg.DecodeConfig(bytes.NewReader(data))
	if err != nil || len(data) > 8*1024*1024 || int64(size.Width)*int64(size.Height) > 12_000_000 {
		return nil, fmt.Errorf("invalid or oversized grow photo for %s", date)
	}
	return jpeg.Decode(bytes.NewReader(data))
}

func encodePublicPhoto(archive, date string) ([]byte, error) {
	decoded, err := decodePhoto(archive, date)
	if err != nil {
		return nil, err
	}
	var photo bytes.Buffer
	// Re-encoding removes metadata and camera-specific application segments.
	if err := jpeg.Encode(&photo, decoded, &jpeg.Options{Quality: 85}); err != nil {
		return nil, err
	}
	return photo.Bytes(), nil
}
